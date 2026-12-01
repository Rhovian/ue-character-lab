#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "AMEEngineerAttackAbility.generated.h"

class UAMEBladeTraceComponent;

// Granted to the shared replicated ASC. Human and AI call TryActivateAbilityByClass.
UCLASS(Abstract)
class AME_API UAMEEngineerAttackAbility : public UGameplayAbility
{
    GENERATED_BODY()

public:
    UAMEEngineerAttackAbility();
    virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags = nullptr,
        const FGameplayTagContainer* TargetTags = nullptr,
        FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
    virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
    bool bHeavyAttack = false;

private:
    UPROPERTY(Transient)
    TObjectPtr<UAMEBladeTraceComponent> Blade;
    UFUNCTION()
    void Completed();
    UFUNCTION()
    void Interrupted();
};

UCLASS()
class AME_API UAMEEngineerLightAttack : public UAMEEngineerAttackAbility
{
    GENERATED_BODY()
};

UCLASS()
class AME_API UAMEEngineerHeavyAttack : public UAMEEngineerAttackAbility
{
    GENERATED_BODY()
public:
    UAMEEngineerHeavyAttack() { bHeavyAttack = true; }
};
