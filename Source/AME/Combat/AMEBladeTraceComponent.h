#pragma once

#include "CoreMinimal.h"
#include "ACMCollisionManagerComponent.h"
#include "AMEEngineerMoveset.h"
#include "AMEBladeTraceComponent.generated.h"

class UAMECombatDamageAdapter;
class UAbilitySystemComponent;
class UGameplayAbility;

// Owns only the blade trace session. GAS owns the ability, montage, attributes and defeat.
UCLASS(ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMEBladeTraceComponent : public UACMCollisionManagerComponent
{
    GENERATED_BODY()

public:
    UAMEBladeTraceComponent();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AME|Combat")
    TObjectPtr<UAMEEngineerMoveset> Moveset;

    bool CanBegin(UAbilitySystemComponent* ASC, bool bHeavy) const;
    bool BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy);
    void FinishSwing(UGameplayAbility* Ability);
    const FAMEAttackMove& GetMove(bool bHeavy) const;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType,
        FActorComponentTickFunction* ThisTickFunction) override;

private:
    UPROPERTY(Transient)
    TObjectPtr<UGameplayAbility> SwingAbility;
    UPROPERTY(Transient)
    TObjectPtr<UAbilitySystemComponent> SourceASC;
    UPROPERTY(Transient)
    TObjectPtr<UAMECombatDamageAdapter> DamageAdapter;
    UPROPERTY(Transient)
    FAMEAttackMove Move;
    bool bHeavySwing = false;
    bool bWindowOpened = false;
    bool bWindowClosed = false;

    bool IsInActiveWindow() const;
    void CloseWindow();
    UFUNCTION()
    void HandleBladeHit(const FHitResult& Hit);
};
