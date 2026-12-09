#include "AMEMeleeComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMECombatControls.h"
#include "AMECombatSettings.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/RootMotionSource.h"
#include "TimerManager.h"

const FName UAMEMeleeComponent::ReactionHoldName(TEXT("AMEHitReactionHold"));

namespace
{
    constexpr float ImpactTurnSeconds = .15f;
    constexpr double BulkKnockbackFraction = .9;

    bool IsInBulkKnockbackTravel(const ACharacter& Character)
    {
        const auto Source = Character.GetCharacterMovement()->GetRootMotionSource(UAMEMeleeComponent::KnockbackSourceName);
        if (!Source || Source->GetScriptStruct() != FRootMotionSource_MoveToDynamicForce::StaticStruct()
            || Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished)
            || Source->Status.HasFlag(ERootMotionSourceStatusFlags::MarkedForRemoval))
            return false;

        // CMC's MoveToDynamicForce maps curve values along the post-cap StartLocation-to-TargetLocation path.
        const auto& Travel = static_cast<const FRootMotionSource_MoveToDynamicForce&>(*Source);
        float Peak = 1.f;
        if (Travel.TimeMappingCurve)
        {
            float Minimum;
            Travel.TimeMappingCurve->GetValueRange(Minimum, Peak);
        }
        const FVector Path = Travel.TargetLocation - Travel.StartLocation;
        const FVector Moved = Character.GetActorLocation() - Travel.StartLocation;
        return Moved.X * Path.X + Moved.Y * Path.Y < BulkKnockbackFraction * Peak * Path.SizeSquared2D();
    }
}

const TCHAR* AMEMelee::GetClipError(
    const UAnimSequenceBase* Clip, const USkeletalMeshComponent* Mesh, EAMEClipUse Use)
{
    const auto* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
    if (!Asset) return TEXT("the skeletal mesh is missing");
    if (!IsValid(Clip)) return TEXT("the clip is missing");
    if (Clip->GetSkeleton() != Asset->GetSkeleton()) return TEXT("the clip is for another skeleton");
    if (!(Clip->GetPlayLength() > 0.f) || !FMath::IsFinite(Clip->RateScale) || Clip->RateScale <= 0.f)
        return TEXT("the clip needs a positive length and rate");
    const auto* Montage = Cast<UAnimMontage>(Clip);
    if (!Montage) return nullptr;

    if (Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("DefaultSlot"))
        return TEXT("the montage must have exactly one DefaultSlot track");
    if (Use == EAMEClipUse::Swing)
    {
        if (!FMath::IsNearlyEqual(Montage->RateScale, 1.f)) return TEXT("a swing montage's rate must be 1");
        const auto* Anim = Mesh->GetAnimInstance();
        if (Montage->HasRootMotion() && (!Anim || Anim->RootMotionMode != ERootMotionMode::RootMotionFromMontagesOnly))
            return TEXT("a root-motion swing requires Root Motion From Montages Only on the mesh");
    }
    else if (Montage->HasRootMotion() || Montage->GetNumSections() != 1)
        return TEXT("the montage must be one section in place");
    if (Use == EAMEClipUse::Pose) return nullptr;

    if (!Montage->bEnableAutoBlendOut) return TEXT("the montage must blend out on completion");
    for (const FCompositeSection& Section : Montage->CompositeSections)
    {
        if (!Section.NextSectionName.IsNone()) return TEXT("the montage's sections must not link or loop");
    }
    return nullptr;
}

bool FAMEAttackChain::CanJoin(const FAMEMeleeMove& Move, const FAMEMeleeMove& Next)
{
    return Move.Clip && Next.Clip && Move.JoinTime > 0.f && Move.JoinTime < Move.Clip->GetPlayLength();
}

void UAMEMeleeComponent::Struck(const FAMEMeleeContact& Contact)
{
    const auto* Character = Cast<ACharacter>(GetOwner());
    if (Contact.Outcome != EAMEContactOutcome::Clean)
        SetGuardPhase(EAMEGuardPhase::Hit);
    else if (Character && Reactions)
    {
        const auto* Response = Contact.Response;
        const auto* Named = Response && !Response->Reaction.IsNone() ? Reactions->Named.Find(Response->Reaction) : nullptr;
        UAnimMontage* Clip = Named ? Named->Clips.FindRef(Contact.Recoil).Get() : nullptr;
        const bool bNamed = AMEMelee::CanPlay(Clip, Character->GetMesh(), EAMEClipUse::Reaction);
        if (!bNamed) Clip = Reactions->Directional.FindRef(Contact.Recoil).Get();
        BeginReaction(Clip, bNamed, Contact.bHeavy, Response && Response->bTurnToAttackerOnImpact, Contact.ContactYaw,
            Contact.Attacker);
    }
    OnStruck.Broadcast(Contact);
}

bool UAMEMeleeComponent::BeginReaction(UAnimMontage* Clip, bool bOwnLength, bool bHeavy, bool bTurnOnImpact,
    float FacingYaw, AActor* Attacker)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    const auto* ASC = UAMEAbilitySystemComponent::Find(Character);
    if (!Character || !Character->HasAuthority() || !Reactions || !ASC || !ASC->GetVitals() || ASC->IsDefeated())
        return false;

    const auto* Mesh = Character->GetMesh();
    if (!Mesh->GetAnimInstance()) return false;
    const TCHAR* FrontError = AMEMelee::GetClipError(Reactions->Front, Mesh, EAMEClipUse::Reaction);
    if (!AMEMelee::CanPlay(Clip, Mesh, EAMEClipUse::Reaction))
    {
        Clip = Reactions->Front;
        bOwnLength = false;
        if (FrontError)
        {
            UE_LOG(LogAMECombat, Warning, TEXT("%s: front clip of %s: %s"),
                *Character->GetName(), *Reactions->GetName(), FrontError);
            return false;
        }
    }
    const bool bFront = !FrontError;

    if (!IAMECombatControls::All(Character, [](IAMECombatControls& Part) { return Part.InterruptForReaction(); })) return false;
    if (ASC->IsDefeated()) return false;
    if (bHeavy || GuardPresentation.Phase != EAMEGuardPhase::None) CancelGuard();
    Character->FlushNetDormancy();
    // Direction changes the presentation, while the front clip still sets commitment.
    const UAnimMontage* Reference = bFront && !bOwnLength ? Reactions->Front.Get() : Clip;
    const float FullDuration = Reference->GetPlayLength() / Reference->RateScale;
    const float LightSeconds = UAMECombatSettings::GetContactRules().LightReactionSeconds;
    HitReaction.StartedAt = GetWorld()->GetTimeSeconds();
    HitReaction.Duration = bHeavy || LightSeconds <= 0.f ? FullDuration
        : FMath::Min(FullDuration, FMath::Max(.01f, LightSeconds));
    HitReaction.bHeavy = bHeavy;
    HitReaction.bTurnOnImpact = bTurnOnImpact;
    HitReaction.FacingYaw = FacingYaw;
    HitReaction.Clip = Clip;
    HitReaction.Attacker = Attacker;
    HitReaction.PlayRate = Clip->GetPlayLength() / (FullDuration * Clip->RateScale);
    OnRep_HitReaction();
    Character->ForceNetUpdate();
    return true;
}

void UAMEMeleeComponent::OnRep_HitReaction()
{
    GetWorld()->GetTimerManager().ClearTimer(HitReactionTimer);
    const bool bWasShown = StopReactionPresentation();
    if (HitReaction.StartedAt >= 0.)
    {
        StopRecoveryFacing();
        auto* Character = Cast<ACharacter>(GetOwner());
        const auto* ASC = UAMEAbilitySystemComponent::Find(Character);
        if (Character && HitReaction.Clip && !(ASC && ASC->IsDefeated()))
            PresentReaction(*Character, *HitReaction.Clip);
    }
    if (bWasShown || bReactionShown) OnPresentationChanged.Broadcast();
}

void UAMEMeleeComponent::PresentReaction(ACharacter& Character, UAnimMontage& Montage)
{
    const double Now = GetPresentationTime();
    const float Elapsed = FMath::Max(0., Now - HitReaction.StartedAt);
    const float Remaining = HitReaction.Duration - Elapsed;
    RecoveryTurnDuration = HitReaction.bTurnOnImpact ? ImpactTurnSeconds
        : FMath::Clamp(UAMECombatSettings::GetContactRules().RecoveryTurnSeconds, .05f, .5f);
    RecoveryTurnStart = HitReaction.StartedAt + (HitReaction.bTurnOnImpact ? 0.f : HitReaction.bHeavy
        ? FMath::Max(HitReaction.Duration * .5f, HitReaction.Duration - RecoveryTurnDuration)
        : HitReaction.Duration * .25f);
    RecoveryAttacker = HitReaction.Attacker;
    const bool bAuthority = Character.HasAuthority();
    // A turn that starts on impact rides the shove. Any other waits for the bulk of an authored shove to land.
    bAwaitingKnockbackTravel = bAuthority && !HitReaction.bTurnOnImpact;
    RecoveryTurnAlpha = FMath::SmoothStep(0.f, 1.f, float((Now - RecoveryTurnStart) / RecoveryTurnDuration));
    RecoveryFacingYaw = !bAuthority && RecoveryTurnAlpha > 0.f
        ? Character.GetActorRotation().Yaw : HitReaction.FacingYaw;
    const bool bDriveFacing = bAuthority || Character.GetLocalRole() == ROLE_AutonomousProxy;
    if (bDriveFacing && RecoveryTurnAlpha < 1.f)
        Character.OnCharacterMovementUpdated.AddUniqueDynamic(this, &ThisClass::MaintainHitFacing);
    if (Remaining <= 0.f) return;
    // Owner and observers end from the replicated deadline even before the cleared state arrives.
    GetWorld()->GetTimerManager().SetTimer(HitReactionTimer, this, &ThisClass::FinishHitReaction, Remaining, false);
    const float Position = Elapsed * HitReaction.PlayRate * Montage.RateScale;
    auto* Anim = Character.GetMesh()->GetAnimInstance();
    if (!Anim || Position >= Montage.GetPlayLength() || Anim->Montage_Play(
        &Montage, HitReaction.PlayRate, EMontagePlayReturnType::MontageLength, Position, false) <= 0.f)
        return;
    if (const auto* Instance = Anim->GetActiveInstanceForMontage(&Montage))
        PlayedReactionID = Instance->GetInstanceID();

    bReactionShown = true;
    bPlayedLightReaction = !HitReaction.bHeavy;
    auto* Movement = Character.GetCharacterMovement();
    if (bDriveFacing && Movement->IsMovingOnGround())
    {
        // Finite CMC hold matches by name and duration on authority and owner (UE 5.8 RootMotionSource.cpp).
        // Knockback outranks it, so a struck character travels and then stays put.
        auto Hold = MakeShared<FRootMotionSource_ConstantForce>();
        Hold->InstanceName = FName(ReactionHoldName, static_cast<int32>(GetTypeHash(HitReaction.StartedAt) & 0x7fffffff));
        Hold->Duration = HitReaction.Duration;
        Hold->SetTime(Elapsed);
        Hold->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        HitReactionHoldID = Movement->ApplyRootMotionSource(Hold);
    }
}

double UAMEMeleeComponent::GetPresentationTime() const
{
    const auto* GameState = GetWorld()->GetGameState();
    return GameState && !GetOwner()->HasAuthority()
        ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void UAMEMeleeComponent::TurnToFace(AActor* Target, float Seconds)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority() || !Target || IsReacting()) return;
    RecoveryAttacker = Target;
    RecoveryTurnStart = GetPresentationTime();
    RecoveryTurnDuration = FMath::Clamp(Seconds, .05f, .5f);
    RecoveryTurnAlpha = 0.f;
    RecoveryFacingYaw = Character->GetActorRotation().Yaw;
    bAwaitingKnockbackTravel = false;
    Character->OnCharacterMovementUpdated.AddUniqueDynamic(this, &ThisClass::MaintainHitFacing);
}

void UAMEMeleeComponent::MaintainHitFacing(float, FVector, FVector)
{
    auto* Character = CastChecked<ACharacter>(GetOwner());
    const auto* Movement = Character->GetCharacterMovement();
    const auto* Attacker = RecoveryAttacker.Get();
    const auto* AttackerASC = UAMEAbilitySystemComponent::Find(Attacker);
    const bool bLiveAttacker = Attacker && (!AttackerASC || !AttackerASC->IsDefeated());
    const bool bCommitted = bReactionShown;
    if (Character->IsPlayingRootMotion()
        || (!bCommitted && (!bLiveAttacker || !Movement->IsMovingOnGround()
            || !Movement->GetCurrentAcceleration().IsNearlyZero()
            || !Character->GetLastMovementInputVector().IsNearlyZero())))
    {
        StopRecoveryFacing();
        return;
    }

    const double Now = GetPresentationTime();
    float Alpha = FMath::SmoothStep(0.f, 1.f, float((Now - RecoveryTurnStart) / RecoveryTurnDuration));
    if (bAwaitingKnockbackTravel && Alpha > 0.f)
    {
        bAwaitingKnockbackTravel = IsInBulkKnockbackTravel(*Character);
        if (bAwaitingKnockbackTravel)
        {
            RecoveryTurnStart = Now;
            Alpha = 0.f;
        }
    }
    if (bLiveAttacker && Alpha > RecoveryTurnAlpha)
    {
        const FVector Direction = (Attacker->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
        if (!Direction.IsNearlyZero())
        {
            // Spend a bounded angular budget in world time, including on CMC prediction replays.
            RecoveryFacingYaw = FMath::FixedTurn(
                RecoveryFacingYaw, static_cast<float>(Direction.Rotation().Yaw), 210.f * (Alpha - RecoveryTurnAlpha));
        }
    }
    RecoveryTurnAlpha = FMath::Max(RecoveryTurnAlpha, Alpha);
    Character->SetActorRotation(FRotator(0., RecoveryFacingYaw, 0.));
    if (!bCommitted && Alpha >= 1.f) StopRecoveryFacing();
}

void UAMEMeleeComponent::StopRecoveryFacing()
{
    if (auto* Character = Cast<ACharacter>(GetOwner()))
        Character->OnCharacterMovementUpdated.RemoveDynamic(this, &ThisClass::MaintainHitFacing);
    RecoveryAttacker.Reset();
}

bool UAMEMeleeComponent::StopReactionPresentation()
{
    const bool bWasShown = bReactionShown;
    bReactionShown = false;
    auto* Character = Cast<ACharacter>(GetOwner());
    if (Character && HitReactionHoldID)
        Character->GetCharacterMovement()->RemoveRootMotionSourceByID(HitReactionHoldID);
    HitReactionHoldID = 0;
    auto* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(PlayedReactionID) : nullptr;
    PlayedReactionID = INDEX_NONE;
    if (!Instance || !Instance->Montage) return bWasShown;

    if (bPlayedLightReaction) ReleasedLightReactionID = Instance->GetInstanceID();
    if (!Instance->IsStopped())
    {
        const float BlendOut = Instance->Montage->GetDefaultBlendOutTime();
        Anim->Montage_Stop(bPlayedLightReaction ? FMath::Min(.05f, BlendOut) : BlendOut, Instance->Montage);
    }
    return bWasShown;
}

void UAMEMeleeComponent::EndHitReaction(bool bKeepFacing)
{
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(HitReactionTimer);
    BufferedGuardPressedAt = -1.;
    const bool bWasShown = StopReactionPresentation();
    if (!bKeepFacing) StopRecoveryFacing();
    if (HitReaction.StartedAt >= 0. && GetOwner() && GetOwner()->HasAuthority())
    {
        HitReaction = {};
        GetOwner()->ForceNetUpdate();
    }
    if (bWasShown) OnPresentationChanged.Broadcast();
}

void UAMEMeleeComponent::FinishHitReaction()
{
    const double PressedAt = BufferedGuardPressedAt;
    EndHitReaction(true);
    if (PressedAt >= 0. && GetOwner() && GetOwner()->HasAuthority()) TryRaiseGuard(PressedAt);
}

void UAMEMeleeComponent::FinishLightReactionIfDue()
{
    if (!HitReaction.bHeavy && HitReaction.StartedAt >= 0.
        && GetWorld()->GetTimeSeconds() >= HitReaction.StartedAt + HitReaction.Duration)
        FinishHitReaction();
}

bool UAMEMeleeComponent::IsReleasedLightReaction(const FAnimMontageInstance& Instance) const
{
    return Instance.GetInstanceID() == ReleasedLightReactionID && Instance.IsStopped();
}
