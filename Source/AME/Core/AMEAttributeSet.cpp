#include "AMEAttributeSet.h"

#include "AMEAbilitySystemComponent.h"
#include "Net/UnrealNetwork.h"

UAMEAttributeSet::UAMEAttributeSet()
{
    InitMaxHealth(100); InitHealth(100);
    InitMaxEnergy(100); InitEnergy(100);
}

void UAMEAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
    Super::PreAttributeChange(Attribute, NewValue);
    Clamp(Attribute, NewValue);
}

void UAMEAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
    Super::PreAttributeBaseChange(Attribute, NewValue);
    Clamp(Attribute, NewValue);
}

void UAMEAttributeSet::Clamp(const FGameplayAttribute& Attribute, float& NewValue) const
{
    if (!FMath::IsFinite(NewValue)) NewValue = 0;
    if (Attribute == GetMaxHealthAttribute() || Attribute == GetMaxEnergyAttribute())
        NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetHealthAttribute())
    {
        const auto* ASC = Cast<UAMEAbilitySystemComponent>(GetOwningAbilitySystemComponent());
        const float Minimum = UAMEAbilitySystemComponent::IsDefeatOff() ? 1.f : 0.f;
        NewValue = ASC && ASC->IsDefeated() ? 0.f : FMath::Clamp(NewValue, Minimum, GetMaxHealth());
    }
    else if (Attribute == GetEnergyAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, GetMaxEnergy());
}

void UAMEAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
    Super::PostAttributeChange(Attribute, OldValue, NewValue);
    if (!GetOwningActor() || !GetOwningActor()->HasAuthority()) return;
    if (Attribute == GetMaxHealthAttribute() && GetHealth() > NewValue) SetHealth(NewValue);
    if (Attribute == GetMaxEnergyAttribute() && GetEnergy() > NewValue) SetEnergy(NewValue);
}

void UAMEAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION_NOTIFY(UAMEAttributeSet, Health, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UAMEAttributeSet, MaxHealth, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UAMEAttributeSet, Energy, COND_None, REPNOTIFY_Always);
    DOREPLIFETIME_CONDITION_NOTIFY(UAMEAttributeSet, MaxEnergy, COND_None, REPNOTIFY_Always);
}

void UAMEAttributeSet::OnRep_Health(const FGameplayAttributeData& OldValue)
{ GAMEPLAYATTRIBUTE_REPNOTIFY(UAMEAttributeSet, Health, OldValue); }
void UAMEAttributeSet::OnRep_MaxHealth(const FGameplayAttributeData& OldValue)
{ GAMEPLAYATTRIBUTE_REPNOTIFY(UAMEAttributeSet, MaxHealth, OldValue); }
void UAMEAttributeSet::OnRep_Energy(const FGameplayAttributeData& OldValue)
{ GAMEPLAYATTRIBUTE_REPNOTIFY(UAMEAttributeSet, Energy, OldValue); }
void UAMEAttributeSet::OnRep_MaxEnergy(const FGameplayAttributeData& OldValue)
{ GAMEPLAYATTRIBUTE_REPNOTIFY(UAMEAttributeSet, MaxEnergy, OldValue); }
