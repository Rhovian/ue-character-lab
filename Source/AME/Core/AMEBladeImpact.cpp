#include "AMEBladeTraceComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"

void UAMEBladeTraceComponent::SetMoveset(UAMEBladeMoveset* InMoveset)
{
    Moveset = InMoveset ? InMoveset->Resolve(this) : nullptr;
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

bool UAMEBladeTraceComponent::ApplyBladeHit(const FHitResult& Hit)
{
    FAMEMeleeStrike Strike(Move, Hit, bHeavySwing);
    Strike.Weapon = StrikeContact;
    return Melee && Melee->Strike(Strike);
}
