#include "AMEBladeTraceComponent.h"

#include "AMEGuardOpeningEffect.h"
#include "AMEWeaponStanceComponent.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEGameplayLibrary.h"
#include "../Core/AMEGameplayTags.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"

namespace
{
    bool IsLiveEnemy(const UAMEAbilitySystemComponent& Defender, const UAMEAbilitySystemComponent* Attacker)
    {
        const AActor* Avatar = IsValid(Attacker) ? Attacker->GetAvatarActor() : nullptr;
        return IsValid(Avatar) && Avatar->HasAuthority() && Attacker->TeamId != Defender.TeamId
            && Attacker->GetVitals() && !Attacker->IsDefeated();
    }

    bool IsGuardMontage(const UAnimMontage* Montage, const USkeleton* Skeleton)
    {
        return Montage && Skeleton && Montage->GetSkeleton() == Skeleton && Montage->GetPlayLength() > 0.f
            && Montage->RateScale > 0.f && !Montage->HasRootMotion()
            && Montage->SlotAnimTracks.Num() == 1 && Montage->SlotAnimTracks[0].SlotName == TEXT("DefaultSlot")
            && Montage->GetNumSections() == 1;
    }
}

UAMEGuardOpeningEffect::UAMEGuardOpeningEffect()
{
    DurationPolicy = EGameplayEffectDurationType::HasDuration;
    DurationMagnitude = FScalableFloat(1.f);
}

void UAMEBladeTraceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMEBladeTraceComponent, GuardPresentation);
    DOREPLIFETIME(UAMEBladeTraceComponent, HitReaction);
}

void UAMEBladeTraceComponent::BindGuard(ACharacter& Character)
{
    if (Character.HasAuthority())
    {
        Character.ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::GuardControllerChanged);
        if (auto* ASC = UAMEAbilitySystemComponent::Find(&Character))
            ASC->OnDefeated.AddDynamic(this, &ThisClass::GuardOwnerDefeated);
    }
    OnRep_GuardPresentation();
}

void UAMEBladeTraceComponent::UnbindGuard()
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority()) return;
    Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::GuardControllerChanged);
    if (auto* ASC = UAMEAbilitySystemComponent::Find(Character))
        ASC->OnDefeated.RemoveDynamic(this, &ThisClass::GuardOwnerDefeated);
    CancelGuard();
    ClearOpening();
}

void UAMEBladeTraceComponent::GuardControllerChanged(
    APawn* Pawn, AController* OldController, AController* NewController)
{
    if (OldController != NewController) GuardOwnerDefeated(Pawn);
}

void UAMEBladeTraceComponent::GuardOwnerDefeated(AActor* Avatar)
{
    EndHitReaction();
    CancelGuard();
    ClearOpening();
}

bool UAMEBladeTraceComponent::CanHoldGuard() const
{
    const auto* Character = Cast<ACharacter>(GetOwner());
    if (!Moveset || !Character || !Character->GetController() || SwingAbility || HitReaction.StartedAt >= 0.
        || !Character->GetCharacterMovement()->IsMovingOnGround()
        || !UAMEGameplayLibrary::CanAttack(UAMEAbilitySystemComponent::Find(Character)))
        return false;

    const auto* Weapon = Character->FindComponentByClass<UAMEWeaponStanceComponent>();
    const UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
    return Weapon && Weapon->Stance && Weapon->State.bArmed && Weapon->State.TransitionStart < 0.
        && Anim && !HasStanceBlockingMontage(*Anim);
}

void UAMEBladeTraceComponent::SetGuardHeld(bool bHeld)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority()) return;
    if (!bHeld)
    {
        BufferedGuardPressedAt = -1.;
        if (bGuardHeld) CancelGuard(CanHoldGuard());
        return;
    }

    FinishLightHitReactionIfDue();
    if (bGuardHeld || BufferedGuardPressedAt >= 0.) return;
    const double PressedAt = GetWorld()->GetTimeSeconds();
    if (HitReaction.StartedAt >= 0. && !HitReaction.bHeavy)
        BufferedGuardPressedAt = PressedAt;
    else
        TryRaiseGuard(PressedAt);
}

void UAMEBladeTraceComponent::TryRaiseGuard(double PressedAt)
{
    if (!CanHoldGuard()) return;
    const auto* Character = CastChecked<ACharacter>(GetOwner());
    const auto* Mesh = Character->GetMesh()->GetSkeletalMeshAsset();
    const auto* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
    if (!IsGuardMontage(Moveset->GuardStartMontage, Skeleton)
        || !IsGuardMontage(Moveset->GuardLoopMontage, Skeleton)
        || !IsGuardMontage(Moveset->GuardEndMontage, Skeleton)
        || !IsGuardMontage(Moveset->GuardHitMontage, Skeleton))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Guard requires four in-place single-section mannequin montages"));
        return;
    }
    bGuardHeld = bDeflectAvailable = true;
    GuardRaisedAt = PressedAt;
    UAMEAbilitySystemComponent::Find(Character)->AddLooseGameplayTag(
        AMETags::Blocking, 1, EGameplayTagReplicationState::TagAndCountToAll);
    SetGuardPhase(EAMEGuardPhase::Start);
}

void UAMEBladeTraceComponent::CancelGuard(bool bPlayEnd)
{
    BufferedGuardPressedAt = -1.;
    if (bGuardHeld)
    {
        bGuardHeld = bDeflectAvailable = false;
        if (auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner()))
            ASC->RemoveLooseGameplayTag(AMETags::Blocking, 1, EGameplayTagReplicationState::TagAndCountToAll);
    }
    if (GuardPresentation.Phase != EAMEGuardPhase::None)
        SetGuardPhase(bPlayEnd ? EAMEGuardPhase::End : EAMEGuardPhase::None);
}

void UAMEBladeTraceComponent::UpdateGuard()
{
    const auto Phase = GuardPresentation.Phase;
    if (Phase == EAMEGuardPhase::None || !GetOwner()->HasAuthority()) return;
    if (!CanHoldGuard())
    {
        CancelGuard();
        return;
    }
    if (Phase == EAMEGuardPhase::Loop) return;

    const UAnimMontage* Montage = GetGuardMontage(Phase);
    if (!Montage || (GetWorld()->GetTimeSeconds() - GuardPresentation.StartedAt) * Montage->RateScale
        >= Montage->GetPlayLength())
    {
        SetGuardPhase(bGuardHeld ? EAMEGuardPhase::Loop : EAMEGuardPhase::None);
    }
}

void UAMEBladeTraceComponent::SetGuardPhase(EAMEGuardPhase Phase)
{
    GetOwner()->FlushNetDormancy();
    GuardPresentation.Phase = Phase;
    GuardPresentation.StartedAt = GetWorld()->GetTimeSeconds();
    SetComponentTickEnabled(Phase != EAMEGuardPhase::None || SwingAbility != nullptr);
    OnRep_GuardPresentation();
    GetOwner()->ForceNetUpdate();
}

UAnimMontage* UAMEBladeTraceComponent::GetGuardMontage(EAMEGuardPhase Phase) const
{
    if (!Moveset) return nullptr;
    switch (Phase)
    {
    case EAMEGuardPhase::Start: return Moveset->GuardStartMontage;
    case EAMEGuardPhase::Loop: return Moveset->GuardLoopMontage;
    case EAMEGuardPhase::Hit: return Moveset->GuardHitMontage;
    case EAMEGuardPhase::End: return Moveset->GuardEndMontage;
    default: return nullptr;
    }
}

UAnimMontage* UAMEBladeTraceComponent::GetGuardPresentation(float& Position, double& StartedAt, bool& bLoop) const
{
    UAnimMontage* Montage = GetGuardMontage(GuardPresentation.Phase);
    if (!Montage || Montage->GetPlayLength() <= 0.f) return nullptr;

    const AGameStateBase* GameState = GetWorld()->GetGameState();
    const double Now = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
    StartedAt = GuardPresentation.StartedAt;
    bLoop = GuardPresentation.Phase == EAMEGuardPhase::Loop;
    Position = FMath::Max(0., Now - StartedAt) * Montage->RateScale;
    if (bLoop) Position = FMath::Fmod(Position, Montage->GetPlayLength());
    return Position < Montage->GetPlayLength() ? Montage : nullptr;
}

void UAMEBladeTraceComponent::OnRep_GuardPresentation()
{
    auto* Weapon = GetOwner() ? GetOwner()->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    if (Weapon)
        Weapon->RefreshPresentation();
}

EAMEGuardImpact UAMEBladeTraceComponent::ResolveGuardImpact(
    UAMEAbilitySystemComponent* Attacker, bool bHeavy, float& OutChipFraction)
{
    if (!GetOwner() || !GetOwner()->HasAuthority()) return EAMEGuardImpact::None;
    FinishLightHitReactionIfDue();
    if (!bGuardHeld) return EAMEGuardImpact::None;
    if (!CanHoldGuard())
    {
        CancelGuard();
        return EAMEGuardImpact::None;
    }
    auto* Defender = UAMEAbilitySystemComponent::Find(GetOwner());
    if (!Defender || !IsLiveEnemy(*Defender, Attacker) || !UAMEGameplayLibrary::CanAttack(Attacker))
        return EAMEGuardImpact::None;

    OutChipFraction = FMath::Clamp(Moveset->GuardChipFraction, 0.f, 1.f);
    const double HeldFor = GetWorld()->GetTimeSeconds() - GuardRaisedAt;
    const bool bInDeflectWindow = bDeflectAvailable && HeldFor <= FMath::Clamp(Moveset->GuardDeflectWindow, .01f, .5f);
    bDeflectAvailable = false;
    const bool bDeflected = bInDeflectWindow && OpenAttacker(*Defender, *Attacker, bHeavy);
    SetGuardPhase(EAMEGuardPhase::Hit);
    EmitDaggerFeedback(bDeflected ? EAMEDaggerCue::Deflect : EAMEDaggerCue::Guard, GetOwner()->GetActorLocation());
    return bDeflected ? EAMEGuardImpact::Deflected : EAMEGuardImpact::Blocked;
}

bool UAMEBladeTraceComponent::OpenAttacker(
    UAMEAbilitySystemComponent& Defender, UAMEAbilitySystemComponent& Attacker, bool bHeavy)
{
    auto Spec = Defender.MakeOutgoingSpec(UAMEGuardOpeningEffect::StaticClass(), 1.f, Defender.MakeEffectContext());
    if (!Spec.IsValid()) return false;
    // UE 5.8 GameplayEffect.h supports per-spec granted tags and a locked duration.
    Spec.Data->DynamicGrantedTags.AddTag(bHeavy ? AMETags::LightPunish : AMETags::HeavyPunish);
    Spec.Data->SetDuration(FMath::Clamp(Moveset->GuardOpeningDuration, .1f, 3.f), true);
    const auto Handle = Defender.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &Attacker);
    if (!Handle.IsValid()) return false;
    ClearOpening();
    OpenedAttacker = &Attacker;
    OpeningHandle = Handle;
    bOpeningRequiresHeavy = !bHeavy;
    return true;
}

UAMEAbilitySystemComponent* UAMEBladeTraceComponent::GetMatchingOpenedAttacker(bool bHeavy) const
{
    auto* Attacker = OpenedAttacker.Get();
    const auto* Defender = UAMEAbilitySystemComponent::Find(GetOwner());
    return bOpeningRequiresHeavy == bHeavy && Defender && IsLiveEnemy(*Defender, Attacker)
        && Attacker->GetActiveGameplayEffect(OpeningHandle) ? Attacker : nullptr;
}

void UAMEBladeTraceComponent::ClearOpening()
{
    auto* Attacker = OpenedAttacker.Get();
    const auto Handle = OpeningHandle;
    OpeningHandle.Invalidate();
    OpenedAttacker.Reset();
    if (Attacker && Handle.IsValid()) Attacker->RemoveActiveGameplayEffect(Handle);
}

void UAMEBladeTraceComponent::TryConfirmedRiposte()
{
    const auto* Attacker = GetMatchingOpenedAttacker(bHeavySwing);
    if (!Attacker) return;

    AActor* Target = Attacker->GetAvatarActor();
    const FVector Origin = GetOwner()->GetActorLocation();
    const FVector End = Target->GetActorLocation();
    const FVector Offset = End - Origin;
    if (Offset.SizeSquared() > FMath::Square(FMath::Clamp(Moveset->GuardRiposteRange, 1.f, 180.f))) return;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AMEGuardRiposte), false, GetOwner());
    Query.AddIgnoredActor(Target);
    if (GetWorld()->LineTraceTestByChannel(Origin, End, ECC_Visibility, Query)) return;

    // Only the matching live window can confirm this same-attacker counter. ACF still sweeps for other targets.
    const FHitResult Hit(Target, Cast<UPrimitiveComponent>(Target->GetRootComponent()), End, -Offset.GetSafeNormal());
    ConfirmedRiposteHit = Target;
    if (ApplyDaggerHit(Hit))
        ClearOpening();
    else
        ConfirmedRiposteHit.Reset();
}
