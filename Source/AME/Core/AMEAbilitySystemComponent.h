#pragma once

#include "AbilitySystemComponent.h"
#include "AMEVitalsPolicy.h"
#include "AMEAbilitySystemComponent.generated.h"

class UAMEAttributeSet;
class APawn;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FAMEDefeated, AActor*, Avatar);

UCLASS(ClassGroup="AME", meta=(BlueprintSpawnableComponent))
class AME_API UAMEAbilitySystemComponent : public UAbilitySystemComponent
{
    GENERATED_BODY()
public:
    UAMEAbilitySystemComponent();
    virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;
    static UAMEAbilitySystemComponent* Find(const AActor* Actor);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UFUNCTION(BlueprintPure, Category="AME|GAS") bool CanAct() const;
    UFUNCTION(BlueprintPure, Category="AME|GAS") bool IsDefeated() const;
    // The one definition of a live enemy: another team's component with vitals that is not defeated.
    bool IsLiveEnemy(const UAMEAbilitySystemComponent* Other) const;
    UFUNCTION(BlueprintPure, Category="AME|GAS") UAMEAttributeSet* GetVitals() const;
    UPROPERTY(BlueprintAssignable, Category="AME|GAS") FAMEDefeated OnDefeated;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Replicated, Category="AME|GAS") int32 TeamId = 0;
    // While combat is being tuned nobody's health drops below 1, so a fight lasts as long as it is wanted.
    // ame.Combat.NoDefeat sets it, and the \ key or AME.Combat.ToggleNoDefeat switches it during play.
    static bool IsDefeatOff();
    UPROPERTY(EditDefaultsOnly, Category="AME|GAS", meta=(ClampMin="1")) float InitialMaxHealth = 100;
    UPROPERTY(EditDefaultsOnly, Category="AME|GAS", meta=(ClampMin="1")) float InitialMaxEnergy = 100;
    UPROPERTY(EditDefaultsOnly, Category="AME|GAS") TArray<TSubclassOf<UGameplayAbility>> StartupAbilities;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    AME::Core::DefeatLatch Defeat;
    void HealthChanged(const FOnAttributeChangeData& Data);
    UFUNCTION() void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
};
