#include "AMEBladeTraceComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"

void UAMEBladeTraceComponent::SetMoveset(UAMEBladeMoveset* InMoveset)
{
    Moveset = InMoveset;
    Melee = UAMEMeleeComponent::Find(GetOwner());
    // The moveset brings the weapon and its guard. Hit reactions belong to the body and stay on the component.
    if (Melee && Moveset)
    {
        Melee->WeaponContact = Moveset->WeaponContact;
        Melee->Guard = Moveset->Guard;
        Melee->GuardClips = Moveset->GuardClips;
    }
}

bool UAMEBladeTraceComponent::InterruptForReaction()
{
    if (SwingAbility) SwingAbility->K2_CancelAbility();
    return !SwingAbility;
}

UAMEAbilitySystemComponent* UAMEBladeTraceComponent::GetMatchingOpenedAttacker(bool bHeavy) const
{
    return Melee ? Melee->GetOpenedAttacker(bHeavy) : nullptr;
}

void UAMEBladeTraceComponent::ClearOpening()
{
    if (Melee) Melee->ClearOpening();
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
    if (ApplyBladeHit(Hit))
        ClearOpening();
    else
        ConfirmedRiposteHit.Reset();
}

bool UAMEBladeTraceComponent::ApplyBladeHit(const FHitResult& Hit)
{
    return Melee && Melee->Strike(FAMEMeleeStrike(Move, Hit, bHeavySwing));
}
