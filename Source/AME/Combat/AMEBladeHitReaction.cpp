#include "AMEBladeTraceComponent.h"

#include "AMEWeaponStanceComponent.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEGameplayTags.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/RootMotionSource.h"
#include "TimerManager.h"

void UAMEBladeTraceComponent::PlayHitReaction(bool bHeavy, EAMEMeleeRecoil Recoil, float ContactYaw, AActor* Attacker)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority() || !Moveset) return;

    const auto* ASC = UAMEAbilitySystemComponent::Find(Character);
    if (!ASC || !ASC->GetVitals() || ASC->IsDefeated() || ASC->HasMatchingGameplayTag(AMETags::Blocking)) return;

    const auto* Mesh = Character->GetMesh()->GetSkeletalMeshAsset();
    if (!Mesh || !Character->GetMesh()->GetAnimInstance()) return;
    const auto IsPlayable = [Mesh](const UAnimMontage* Montage)
    {
        return Montage && Montage->GetSkeleton() == Mesh->GetSkeleton()
            && FMath::IsFinite(Montage->RateScale) && Montage->RateScale > 0.f
            && Montage->GetPlayLength() > 0.f && !Montage->HasRootMotion()
            && Montage->SlotAnimTracks.Num() == 1 && Montage->SlotAnimTracks[0].SlotName == TEXT("DefaultSlot")
            && Montage->GetNumSections() == 1 && Montage->CompositeSections[0].NextSectionName.IsNone()
            && Montage->bEnableAutoBlendOut;
    };
    UAnimMontage* Front = Moveset->FrontHitReactionMontage;
    UAnimMontage* Montage = Moveset->DirectionalHitReactionMontages.FindRef(Recoil).Get();
    if (!IsPlayable(Montage)) Montage = Front;
    if (!IsPlayable(Montage))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Hit reaction requires a single-section in-place DefaultSlot montage"));
        return;
    }

    if (SwingAbility) SwingAbility->K2_CancelAbility();
    if (SwingAbility || ASC->IsDefeated()) return;
    if (bHeavy || GuardPresentation.Phase != EAMEGuardPhase::None) CancelGuard();
    Character->FlushNetDormancy();
    // Direction changes the presentation, while the accepted front clip still sets commitment.
    const UAnimMontage* Reference = IsPlayable(Front) ? Front : Montage;
    const float FullDuration = Reference->GetPlayLength() / Reference->RateScale;
    HitReaction.StartedAt = GetWorld()->GetTimeSeconds();
    HitReaction.Duration = bHeavy ? FullDuration
        : FMath::Min(FullDuration, FMath::Max(.01f, Moveset->LightHitRecoverySeconds));
    HitReaction.bHeavy = bHeavy;
    HitReaction.FacingYaw = ContactYaw;
    HitReaction.Montage = Montage;
    HitReaction.Attacker = Attacker;
    HitReaction.PlayRate = Montage->GetPlayLength() / (FullDuration * Montage->RateScale);
    OnRep_HitReaction();
    Character->ForceNetUpdate();
}

void UAMEBladeTraceComponent::OnRep_HitReaction()
{
    auto& Timers = GetWorld()->GetTimerManager();
    Timers.ClearTimer(HitReactionTimer);
    StopHitReactionPresentation();
    if (HitReaction.StartedAt < 0.) return;
    StopHitRecoveryFacing();
    if (!Moveset || !HitReaction.Montage) return;

    auto* Character = Cast<ACharacter>(GetOwner());
    const auto* ASC = UAMEAbilitySystemComponent::Find(Character);
    if (!Character || (ASC && ASC->IsDefeated())) return;
    auto* Montage = HitReaction.Montage.Get();
    const double Now = HitReactionTime();
    const float Elapsed = FMath::Max(0., Now - HitReaction.StartedAt);
    const float Remaining = HitReaction.Duration - Elapsed;
    RecoveryTurnDuration = FMath::Clamp(Moveset->HitRecoveryTurnSeconds, .05f, .5f);
    RecoveryTurnStart = HitReaction.StartedAt + (HitReaction.bHeavy
        ? FMath::Max(HitReaction.Duration * .5f, HitReaction.Duration - RecoveryTurnDuration)
        : HitReaction.Duration * .25f);
    RecoveryAttacker = HitReaction.Attacker;
    const bool bAuthority = Character->HasAuthority();
    RecoveryTurnAlpha = FMath::SmoothStep(0.f, 1.f, float((Now - RecoveryTurnStart) / RecoveryTurnDuration));
    RecoveryFacingYaw = !bAuthority && RecoveryTurnAlpha > 0.f
        ? Character->GetActorRotation().Yaw : HitReaction.FacingYaw;
    const bool bDriveFacing = bAuthority || Character->GetLocalRole() == ROLE_AutonomousProxy;
    if (bDriveFacing && RecoveryTurnAlpha < 1.f)
        Character->OnCharacterMovementUpdated.AddUniqueDynamic(this, &ThisClass::MaintainHitFacing);
    if (Remaining <= 0.f) return;
    // Owner and observers end from the replicated deadline even before the cleared state arrives.
    Timers.SetTimer(HitReactionTimer, this, &ThisClass::FinishHitReaction, Remaining, false);
    auto* Anim = Character->GetMesh()->GetAnimInstance();
    const float Position = Elapsed * HitReaction.PlayRate * Montage->RateScale;
    if (!Anim || Position >= Montage->GetPlayLength()
        || Anim->Montage_Play(Montage, HitReaction.PlayRate, EMontagePlayReturnType::MontageLength, Position, false) <= 0.f)
        return;

    if (const auto* Instance = Anim->GetActiveInstanceForMontage(Montage))
        PlayedHitReactionID = Instance->GetInstanceID();
    bPlayedLightReaction = !HitReaction.bHeavy;
    auto* Movement = Character->GetCharacterMovement();
    if (bDriveFacing && Movement->IsMovingOnGround())
    {
        // Finite CMC hold matches by name and duration on authority and owner (UE 5.8 RootMotionSource.cpp).
        auto Hold = MakeShared<FRootMotionSource_ConstantForce>();
        static const FName HoldName(TEXT("AMEFrontHitReaction"));
        Hold->InstanceName = FName(HoldName, static_cast<int32>(GetTypeHash(HitReaction.StartedAt) & 0x7fffffff));
        Hold->Duration = HitReaction.Duration;
        Hold->SetTime(Elapsed);
        Hold->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        HitReactionHoldID = Movement->ApplyRootMotionSource(Hold);
    }
}

double UAMEBladeTraceComponent::HitReactionTime() const
{
    const auto* GameState = GetWorld()->GetGameState();
    return GameState && !GetOwner()->HasAuthority()
        ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

void UAMEBladeTraceComponent::MaintainHitFacing(float, FVector, FVector)
{
    auto* Character = CastChecked<ACharacter>(GetOwner());
    const auto* Movement = Character->GetCharacterMovement();
    const auto* Attacker = RecoveryAttacker.Get();
    const auto* AttackerASC = UAMEAbilitySystemComponent::Find(Attacker);
    const bool bLiveAttacker = Attacker && (!AttackerASC || !AttackerASC->IsDefeated());
    const bool bCommitted = PlayedHitReactionID != INDEX_NONE;
    if (Character->IsPlayingRootMotion()
        || (!bCommitted && (!bLiveAttacker || !Movement->IsMovingOnGround()
            || !Movement->GetCurrentAcceleration().IsNearlyZero()
            || !Character->GetLastMovementInputVector().IsNearlyZero())))
    {
        StopHitRecoveryFacing();
        return;
    }

    const float Alpha = FMath::SmoothStep(0.f, 1.f, float((HitReactionTime() - RecoveryTurnStart) / RecoveryTurnDuration));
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
    if (!bCommitted && Alpha >= 1.f) StopHitRecoveryFacing();
}

void UAMEBladeTraceComponent::StopHitRecoveryFacing()
{
    if (auto* Character = Cast<ACharacter>(GetOwner()))
        Character->OnCharacterMovementUpdated.RemoveDynamic(this, &ThisClass::MaintainHitFacing);
    RecoveryAttacker.Reset();
}

void UAMEBladeTraceComponent::StopHitReactionPresentation()
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (Character && HitReactionHoldID)
        Character->GetCharacterMovement()->RemoveRootMotionSourceByID(HitReactionHoldID);
    HitReactionHoldID = 0;
    auto* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(PlayedHitReactionID) : nullptr;
    PlayedHitReactionID = INDEX_NONE;
    if (!Instance || !Instance->Montage) return;

    if (bPlayedLightReaction) ReleasedLightReactionID = Instance->GetInstanceID();
    if (!Instance->IsStopped())
    {
        const float BlendOut = Instance->Montage->GetDefaultBlendOutTime();
        Anim->Montage_Stop(bPlayedLightReaction ? FMath::Min(.05f, BlendOut) : BlendOut, Instance->Montage);
    }
    if (bPlayedLightReaction) OnRep_GuardPresentation();
}

void UAMEBladeTraceComponent::EndHitReaction(bool bKeepFacing)
{
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(HitReactionTimer);
    BufferedGuardPressedAt = -1.;
    StopHitReactionPresentation();
    if (!bKeepFacing) StopHitRecoveryFacing();
    if (HitReaction.StartedAt >= 0. && GetOwner() && GetOwner()->HasAuthority())
    {
        HitReaction = {};
        GetOwner()->ForceNetUpdate();
    }
}

void UAMEBladeTraceComponent::FinishHitReaction()
{
    const double PressedAt = BufferedGuardPressedAt;
    EndHitReaction(true);
    if (PressedAt >= 0. && GetOwner() && GetOwner()->HasAuthority()) TryRaiseGuard(PressedAt);
}

void UAMEBladeTraceComponent::FinishLightHitReactionIfDue()
{
    if (!HitReaction.bHeavy && HitReaction.StartedAt >= 0.
        && GetWorld()->GetTimeSeconds() >= HitReaction.StartedAt + HitReaction.Duration)
        FinishHitReaction();
}

bool UAMEBladeTraceComponent::IsReleasedLightReaction(const FAnimMontageInstance& Instance) const
{
    return Instance.GetInstanceID() == ReleasedLightReactionID && Instance.IsStopped();
}

bool UAMEBladeTraceComponent::HasStanceBlockingMontage(const UAnimInstance& Anim, bool bAllowFadingAttack) const
{
    const auto* Owner = GetOwner();
    const auto* Stance = bAllowFadingAttack && Owner ? Owner->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    // UE 5.8 Terminate clears Montage before DispatchQueuedAnimEvents removes the instance.
    // A live instance can still be starting at zero weight, so use validity rather than weight.
    return Anim.MontageInstances.ContainsByPredicate([this, Stance](const FAnimMontageInstance* Instance)
    {
        return Instance && Instance->IsValid() && !IsReleasedLightReaction(*Instance)
            && !(Stance && Instance->IsStopped() && Moveset && Moveset->IsAttackMontage(Instance->Montage)
                && Stance->CanBlendThroughAttackFade(Instance->Montage));
    });
}
