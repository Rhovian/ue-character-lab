#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "AMEToggleWeaponStance.generated.h"

class UAMEWeaponStanceComponent;

UCLASS()
class AME_API UAMEToggleWeaponStance : public UGameplayAbility
{
    GENERATED_BODY()

public:
    UAMEToggleWeaponStance();

protected:
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
    TWeakObjectPtr<UAMEWeaponStanceComponent> ActiveStance;
};
