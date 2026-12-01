#pragma once

#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "AMEAttributeSet.generated.h"

UCLASS()
class AME_API UAMEAttributeSet : public UAttributeSet
{
    GENERATED_BODY()
public:
    UAMEAttributeSet();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
    virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
    virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_Health, Category="AME|Vitals")
    FGameplayAttributeData Health;
    ATTRIBUTE_ACCESSORS_BASIC(UAMEAttributeSet, Health)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxHealth, Category="AME|Vitals")
    FGameplayAttributeData MaxHealth;
    ATTRIBUTE_ACCESSORS_BASIC(UAMEAttributeSet, MaxHealth)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_Energy, Category="AME|Vitals")
    FGameplayAttributeData Energy;
    ATTRIBUTE_ACCESSORS_BASIC(UAMEAttributeSet, Energy)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxEnergy, Category="AME|Vitals")
    FGameplayAttributeData MaxEnergy;
    ATTRIBUTE_ACCESSORS_BASIC(UAMEAttributeSet, MaxEnergy)

private:
    void Clamp(const FGameplayAttribute& Attribute, float& Value) const;
    UFUNCTION() void OnRep_Health(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_MaxHealth(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_Energy(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_MaxEnergy(const FGameplayAttributeData& OldValue);
};
