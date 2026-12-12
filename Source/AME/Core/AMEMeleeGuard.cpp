#include "AMEMeleeComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMECombatControls.h"
#include "AMEGameplayLibrary.h"
#include "AMEGameplayTags.h"
#include "AMEGuardOpeningEffect.h"
#include "AMEImpactHitstopComponent.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

UAMEGuardOpeningEffect::UAMEGuardOpeningEffect()
{
    DurationPolicy = EGameplayEffectDurationType::HasDuration;
    DurationMagnitude = FScalableFloat(1.f);
}

bool UAMEMeleeComponent::CanHoldGuard() const
{
    const auto* Character = Cast<ACharacter>(GetOwner());
    return Character && !IsReacting() && Character->GetCharacterMovement()->IsMovingOnGround()
        && UAMEGameplayLibrary::CanAttack(UAMEAbilitySystemComponent::Find(Character))
        && IAMECombatControls::IsLockedOnEnemy(Character)
        && IAMECombatControls::All(Character, [](IAMECombatControls& Part) { return Part.AllowsGuard(); });
}

void UAMEMeleeComponent::SetGuardHeld(bool bHeld)
{
    if (!GetOwner()->HasAuthority()) return;
    if (!bHeld)
    {
        if (bGuardRaised) CancelGuard(CanHoldGuard());
        return;
    }

    FinishReactionIfDue();
    if (bGuardRaised) return;
    // A hit costs its defender the next swing, not the guard: the press ends the reaction and keeps the wait.
    if (IsReacting() && bGuardEndsReaction)
    {
        SwingReadyAt = HitReaction.StartedAt + HitReaction.Commit;
        EndHitReaction(true);
    }
    TryRaiseGuard(GetWorld()->GetTimeSeconds());
}

bool UAMEMeleeComponent::IsRecoveringFromHit() const
{
    return IsCommitted() || GetWorld()->GetTimeSeconds() < SwingReadyAt;
}

void UAMEMeleeComponent::TryRaiseGuard(double PressedAt)
{
    auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner());
    if (bGuardRaised || !ASC || !CanHoldGuard()) return;
    const auto* Mesh = CastChecked<ACharacter>(GetOwner())->GetMesh();
    // The loop and hit clips are required. A missing start or end leaves that phase to the rig's own blend.
    const TCHAR* Error = AMEMelee::GetClipError(GuardClips.Loop, Mesh, EAMEClipUse::Pose);
    if (!Error) Error = AMEMelee::GetClipError(GuardClips.Hit, Mesh, EAMEClipUse::Pose);
    if (!Error && GuardClips.Start) Error = AMEMelee::GetClipError(GuardClips.Start, Mesh, EAMEClipUse::Pose);
    if (!Error && GuardClips.End) Error = AMEMelee::GetClipError(GuardClips.End, Mesh, EAMEClipUse::Pose);
    if (Error)
    {
        UE_CLOG(!bReportedGuardClips, LogAMECombat, Warning, TEXT("%s guard clips: %s"), *GetOwner()->GetName(), Error);
        bReportedGuardClips = true;
        return;
    }
    bGuardRaised = true;
    bDeflectAvailable = Guard.DeflectWindow > 0.f && PressedAt >= DeflectReadyAt;
    GuardRaisedAt = PressedAt;
    // The press spends the deflect until a contact proves it right.
    if (bDeflectAvailable)
        DeflectReadyAt = PressedAt + FMath::Min(Guard.DeflectWindow, .5f) + FMath::Max(Guard.MissedDeflectLockout, 0.f);
    ASC->AddLooseGameplayTag(AMETags::Blocking, 1, EGameplayTagReplicationState::TagAndCountToAll);
    SetGuardPhase(EAMEGuardPhase::Start);
}

void UAMEMeleeComponent::LowerGuard()
{
    if (!bGuardRaised) return;
    bGuardRaised = bDeflectAvailable = false;
    if (auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner()))
        ASC->RemoveLooseGameplayTag(AMETags::Blocking, 1, EGameplayTagReplicationState::TagAndCountToAll);
}

void UAMEMeleeComponent::CancelGuard(bool bPlayEnd)
{
    if (!GetOwner()->HasAuthority()) return;
    LowerGuard();
    if (GuardPresentation.Phase != EAMEGuardPhase::None)
        SetGuardPhase(bPlayEnd ? EAMEGuardPhase::End : EAMEGuardPhase::None);
}

void UAMEMeleeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    if (!GetOwner()->HasAuthority()) return;
    // Past its hold a reaction only plays out, and gives way as soon as its owner walks off.
    const auto* Walker = Cast<ACharacter>(GetOwner());
    if (IsReacting() && !IsCommitted() && Walker
        && !Walker->GetCharacterMovement()->GetCurrentAcceleration().IsNearlyZero())
        EndHitReaction();
    const auto Phase = GuardPresentation.Phase;
    if (Phase == EAMEGuardPhase::None) return;
    if (!CanHoldGuard())
    {
        CancelGuard();
        return;
    }
    if (Phase == EAMEGuardPhase::Loop) return;

    const UAnimSequenceBase* Clip = GuardClips.Get(Phase);
    if (!Clip || GetGuardElapsed() * Clip->RateScale >= Clip->GetPlayLength())
        SetGuardPhase(bGuardRaised ? EAMEGuardPhase::Loop : EAMEGuardPhase::None);
}

void UAMEMeleeComponent::SetGuardPhase(EAMEGuardPhase Phase)
{
    GetOwner()->FlushNetDormancy();
    GuardPresentation.Phase = Phase;
    GuardPresentation.StartedAt = GetWorld()->GetTimeSeconds();
    RefreshTick();
    OnRep_GuardPresentation();
    GetOwner()->ForceNetUpdate();
}

void UAMEMeleeComponent::RefreshTick()
{
    SetComponentTickEnabled(
        GuardPresentation.Phase != EAMEGuardPhase::None || (GetOwner()->HasAuthority() && IsReacting()));
}

void UAMEMeleeComponent::OnRep_GuardPresentation()
{
    OnPresentationChanged.Broadcast();
}

double UAMEMeleeComponent::GetGuardElapsed() const
{
    double Elapsed = FMath::Max(0., GetPresentationTime() - GuardPresentation.StartedAt);
    // The guard pose runs on this clock, not the mesh's, so a contact's freeze and slow stretch are taken out here.
    if (const auto* Hitstop = GetOwner()->FindComponentByClass<UAMEImpactHitstopComponent>())
    {
        const double Now = GetWorld()->GetTimeSeconds();
        Elapsed -= Hitstop->GetStalled(Now - Elapsed, Now);
    }
    return FMath::Max(0., Elapsed);
}

UAnimSequenceBase* UAMEMeleeComponent::GetGuardClip(float& Position, double& StartedAt, bool& bLoop) const
{
    UAnimSequenceBase* Clip = GuardClips.Get(GuardPresentation.Phase);
    if (!Clip || Clip->GetPlayLength() <= 0.f) return nullptr;

    StartedAt = GuardPresentation.StartedAt;
    bLoop = GuardPresentation.Phase == EAMEGuardPhase::Loop;
    Position = GetGuardElapsed() * Clip->RateScale;
    if (bLoop) Position = FMath::Fmod(Position, Clip->GetPlayLength());
    return Position < Clip->GetPlayLength() ? Clip : nullptr;
}

bool UAMEMeleeComponent::GuardCovers(const AActor* Attacker) const
{
    if (!bGuardRaised || !Attacker) return false;
    if (Guard.HalfAngle >= 180.f) return true;
    const FVector ToAttacker = Attacker->GetActorLocation() - GetOwner()->GetActorLocation();
    return FVector::DotProduct(GetOwner()->GetActorForwardVector(), ToAttacker.GetSafeNormal2D())
        >= FMath::Cos(FMath::DegreesToRadians(Guard.HalfAngle));
}

EAMEContactOutcome UAMEMeleeComponent::ResolveGuard(
    UAMEAbilitySystemComponent& Attacker, bool bHeavy, float& OutChipFraction)
{
    if (!bGuardRaised || !GetOwner()->HasAuthority()) return EAMEContactOutcome::Clean;
    if (!CanHoldGuard())
    {
        CancelGuard();
        return EAMEContactOutcome::Clean;
    }
    auto* Defender = UAMEAbilitySystemComponent::Find(GetOwner());
    const AActor* Avatar = Attacker.GetAvatarActor();
    if (!Defender || !IsValid(Avatar) || !Avatar->HasAuthority() || !Defender->IsLiveEnemy(&Attacker)
        || !UAMEGameplayLibrary::CanAttack(&Attacker) || !GuardCovers(Avatar))
        return EAMEContactOutcome::Clean;

    OutChipFraction = FMath::Clamp(Guard.ChipFraction, 0.f, 1.f);
    const double HeldFor = GetWorld()->GetTimeSeconds() - GuardRaisedAt;
    const bool bInDeflectWindow = bDeflectsEverything
        || (bDeflectAvailable && HeldFor <= FMath::Min(Guard.DeflectWindow, .5f));
    bDeflectAvailable = false;
    if (!bInDeflectWindow || !OpenAttacker(*Defender, Attacker, bHeavy)) return EAMEContactOutcome::Blocked;
    DeflectReadyAt = 0.;
    return EAMEContactOutcome::Deflected;
}

bool UAMEMeleeComponent::OpenAttacker(
    UAMEAbilitySystemComponent& Defender, UAMEAbilitySystemComponent& Attacker, bool bHeavy)
{
    auto Spec = Defender.MakeOutgoingSpec(UAMEGuardOpeningEffect::StaticClass(), 1.f, Defender.MakeEffectContext());
    if (!Spec.IsValid()) return false;
    // UE 5.8 GameplayEffect.h supports per-spec granted tags and a locked duration.
    Spec.Data->DynamicGrantedTags.AddTag(bHeavy ? AMETags::LightPunish : AMETags::HeavyPunish);
    Spec.Data->SetDuration(FMath::Clamp(Guard.OpeningDuration, .1f, 3.f), true);
    const auto Handle = Defender.ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), &Attacker);
    if (!Handle.IsValid()) return false;
    ClearOpening();
    OpenedAttacker = &Attacker;
    OpeningHandle = Handle;
    bOpeningRequiresHeavy = !bHeavy;
    return true;
}

UAMEAbilitySystemComponent* UAMEMeleeComponent::GetOpenedAttacker(bool bHeavy) const
{
    auto* Attacker = OpenedAttacker.Get();
    const auto* Defender = UAMEAbilitySystemComponent::Find(GetOwner());
    const AActor* Avatar = IsValid(Attacker) ? Attacker->GetAvatarActor() : nullptr;
    return bOpeningRequiresHeavy == bHeavy && Defender && IsValid(Avatar) && Avatar->HasAuthority()
        && Defender->IsLiveEnemy(Attacker) && Attacker->GetActiveGameplayEffect(OpeningHandle) ? Attacker : nullptr;
}

void UAMEMeleeComponent::ClearOpening()
{
    auto* Attacker = OpenedAttacker.Get();
    const auto Handle = OpeningHandle;
    OpeningHandle.Invalidate();
    OpenedAttacker.Reset();
    if (Attacker && Handle.IsValid()) Attacker->RemoveActiveGameplayEffect(Handle);
}
