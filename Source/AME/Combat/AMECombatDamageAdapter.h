#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AMECombatDamageAdapter.generated.h"

class UAbilitySystemComponent;

// Temporary A10 seam until the lead publishes Core's shared ASC/damage/defeat API.
// Implement on a component of the engineer child; never add a second health/damage model.
UCLASS(Abstract, Blueprintable, ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMECombatDamageAdapter : public UActorComponent
{
    GENERATED_BODY()

public:
    // Must reject defeated/disabled actors using Core's authoritative GAS state.
    UFUNCTION(BlueprintNativeEvent, Category = "AME|Combat")
    bool CanAttack(UAbilitySystemComponent* Source) const;
    virtual bool CanAttack_Implementation(UAbilitySystemComponent* Source) const { return false; }

    // Called only on authority with a server-observed hit, once per target per swing.
    // Must use Core's shared damage entry, including target eligibility and exactly-once defeat.
    UFUNCTION(BlueprintNativeEvent, Category = "AME|Combat")
    bool ApplyHit(UAbilitySystemComponent* Source, const FHitResult& Hit, float Damage, bool bHeavy);
    virtual bool ApplyHit_Implementation(UAbilitySystemComponent* Source, const FHitResult& Hit,
        float Damage, bool bHeavy) { return false; }
};
