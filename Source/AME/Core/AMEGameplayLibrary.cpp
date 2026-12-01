#include "AMEGameplayLibrary.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEDamageEffect.h"
#include "AMEGameplayTags.h"

bool UAMEGameplayLibrary::CanAttack(UAbilitySystemComponent* SourceASC)
{
    const auto* Source = Cast<UAMEAbilitySystemComponent>(SourceASC);
    return IsValid(Source) && IsValid(Source->GetAvatarActor()) && Source->CanAct()
        && !Source->HasMatchingGameplayTag(AMETags::Cover);
}

bool UAMEGameplayLibrary::ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction)
{
    auto* Source = Cast<UAMEAbilitySystemComponent>(SourceASC);
    auto* Target = UAMEAbilitySystemComponent::Find(Hit.GetActor());
    if (!IsValid(Source) || !IsValid(Target) || !IsValid(Source->GetAvatarActor())
        || !IsValid(Target->GetAvatarActor())) return false;
    const float Amount = AME::Core::DamageAmount(Source->GetAvatarActor()->HasAuthority()
        && Target->GetAvatarActor()->HasAuthority(), CanAttack(Source), !Target->IsDefeated(),
        Source == Target || Source->TeamId == Target->TeamId, RawDamage,
        Target->HasMatchingGameplayTag(AMETags::Blocking), BlockChipFraction);
    if (Amount <= 0) return false;
    FGameplayEffectContextHandle Context = Source->MakeEffectContext();
    Context.AddHitResult(Hit, true);
    FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(UAMEDamageEffect::StaticClass(), 1.f, Context);
    if (!Spec.IsValid()) return false;
    Spec.Data->SetSetByCallerMagnitude(AMETags::Damage, -Amount);
    Spec.Data->AddDynamicAssetTag(bHeavy ? AMETags::HeavyDamage : AMETags::LightDamage);
    // UE 5.8 ActiveGameplayEffectHandle.h: instant GE handles are invalid but WasSuccessfullyApplied is true.
    return Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Target).WasSuccessfullyApplied();
}
