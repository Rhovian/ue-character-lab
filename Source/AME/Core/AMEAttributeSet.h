#pragma once

#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "AMEAttributeSet.generated.h"

#define AME_ATTRIBUTE_ACCESSORS(Name) \
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(UAMEAttributeSet, Name) \
    GAMEPLAYATTRIBUTE_VALUE_GETTER(Name) \
    GAMEPLAYATTRIBUTE_VALUE_SETTER(Name) \
    GAMEPLAYATTRIBUTE_VALUE_INITTER(Name)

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
    AME_ATTRIBUTE_ACCESSORS(Health)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxHealth, Category="AME|Vitals")
    FGameplayAttributeData MaxHealth;
    AME_ATTRIBUTE_ACCESSORS(MaxHealth)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_Energy, Category="AME|Vitals")
    FGameplayAttributeData Energy;
    AME_ATTRIBUTE_ACCESSORS(Energy)
    UPROPERTY(BlueprintReadOnly, ReplicatedUsing=OnRep_MaxEnergy, Category="AME|Vitals")
    FGameplayAttributeData MaxEnergy;
    AME_ATTRIBUTE_ACCESSORS(MaxEnergy)

private:
    void Clamp(const FGameplayAttribute& Attribute, float& Value) const;
    UFUNCTION() void OnRep_Health(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_MaxHealth(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_Energy(const FGameplayAttributeData& OldValue);
    UFUNCTION() void OnRep_MaxEnergy(const FGameplayAttributeData& OldValue);
};

#undef AME_ATTRIBUTE_ACCESSORS
