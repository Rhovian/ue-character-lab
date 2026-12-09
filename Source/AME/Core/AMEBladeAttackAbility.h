#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "AMEMeleeContact.h"
#include "AMEBladeAttackAbility.generated.h"

class UAMEBladeTraceComponent;

// Granted to the shared replicated ASC. Human and AI call TryActivateAbilityByClass.
UCLASS(Abstract)
class AME_API UAMEBladeAttackAbility : public UGameplayAbility
{
    GENERATED_BODY()

public:
    UAMEBladeAttackAbility();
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
    bool bMovingHeavy = false;

private:
    friend class UAMEBladeTraceComponent;
    bool BufferLightFollowup();
    void TryAdvanceLightCombo();

    UPROPERTY(Transient)
    TObjectPtr<UAMEBladeTraceComponent> Blade;
    // The light chain's step and queued presses, on the press buffer every chain shares.
    FAMEAttackChain Chain;
    int32 PendingLightStep = 0;
    int32 LightMontageInstanceID = INDEX_NONE;
    UFUNCTION()
    void AuthoredMotionEnded();
    UFUNCTION()
    void Completed();
    UFUNCTION()
    void Interrupted();
};

UCLASS()
class AME_API UAMEBladeLightAttack : public UAMEBladeAttackAbility
{
    GENERATED_BODY()

public:
    UAMEBladeLightAttack();
};

UCLASS()
class AME_API UAMEBladeHeavyAttack : public UAMEBladeAttackAbility
{
    GENERATED_BODY()
public:
    UAMEBladeHeavyAttack() { bHeavyAttack = true; }
};

UCLASS()
class AME_API UAMEBladeMovingHeavyAttack : public UAMEBladeHeavyAttack
{
    GENERATED_BODY()
public:
    UAMEBladeMovingHeavyAttack() { bMovingHeavy = true; }
};
