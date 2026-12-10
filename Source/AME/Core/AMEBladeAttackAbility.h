#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "AMEMeleeContact.h"
#include "AMEBladeAttackAbility.generated.h"

class UAMEBladeTraceComponent;
class UAbilityTask_PlayMontageAndWait;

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
    // Server. Starts the chain's next queued move once this one can be joined.
    void TryAdvanceChain();
    // The attack button was released: a windup becomes the light, joined where the windup has reached.
    void ReleaseWindup();
    // Server. A windup still held when its window ends becomes the heavy.
    void AdvanceWindup();
    // Server. Starts the first heavy as the one a held press became: joined at the moveset's heavy start time.
    static void StartHeavyFromHold(UAbilitySystemComponent* ASC);
    // A negative blend leaves the montage its own blend-in.
    void PlaySwing(UAnimMontage* Montage, float StartTime = 0.f, float BlendSeconds = -1.f);

    UPROPERTY(Transient)
    TObjectPtr<UAMEBladeTraceComponent> Blade;
    int32 MontageInstanceID = INDEX_NONE;
    // Set while the press is still in the moveset's windup, neither light nor heavy yet.
    UPROPERTY(Transient)
    TObjectPtr<UAbilityTask_PlayMontageAndWait> WindupTask;
    double WindupStartedAt = 0.;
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
