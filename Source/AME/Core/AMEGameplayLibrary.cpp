#include "AMEGameplayLibrary.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEDamageEffect.h"
#include "AMEGameplayTags.h"
#include "../Combat/AMEBladeTraceComponent.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(MeleeRecoilData, "Data.MeleeRecoil");

namespace
{
    EAMEMeleeRecoil ClassifyRecoil(const FVector& LocalTravel)
    {
        if (FMath::Abs(LocalTravel.Y) > FMath::Abs(LocalTravel.X))
            return LocalTravel.Y > 0. ? EAMEMeleeRecoil::Right : EAMEMeleeRecoil::Left;
        return LocalTravel.X > 0. ? EAMEMeleeRecoil::Forward : EAMEMeleeRecoil::Backward;
    }
}

bool UAMEGameplayLibrary::GetMeleeRecoil(const FGameplayEffectSpec& Spec, EAMEMeleeRecoil& Out)
{
    const float Value = Spec.GetSetByCallerMagnitude(MeleeRecoilData, false, -1.f);
    if (!(Value >= 0.f && Value <= static_cast<float>(EAMEMeleeRecoil::Right))
        || static_cast<uint8>(Value) != Value) return false;
    Out = static_cast<EAMEMeleeRecoil>(static_cast<uint8>(Value));
    return true;
}

bool UAMEGameplayLibrary::CanAttack(UAbilitySystemComponent* SourceASC)
{
    const auto* Source = Cast<UAMEAbilitySystemComponent>(SourceASC);
    return IsValid(Source) && IsValid(Source->GetAvatarActor()) && Source->CanAct()
        && !Source->HasMatchingGameplayTag(AMETags::Cover);
}

bool UAMEGameplayLibrary::ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction)
{
    return ApplyHit(SourceASC, Hit, RawDamage, bHeavy, BlockChipFraction, nullptr, nullptr, false);
}

bool UAMEGameplayLibrary::ApplyMoveDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction, const UObject* SourceMove, FVector& OutWorldTravel)
{
    OutWorldTravel = FVector::ZeroVector;
    return ApplyHit(SourceASC, Hit, RawDamage, bHeavy, BlockChipFraction, nullptr, SourceMove, true, &OutWorldTravel);
}

bool UAMEGameplayLibrary::ApplyMeleeHit(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, bool& bDeflected, float BlockChipFraction)
{
    bDeflected = false;
    return ApplyHit(SourceASC, Hit, RawDamage, bHeavy, BlockChipFraction, &bDeflected, nullptr, true);
}

bool UAMEGameplayLibrary::ApplyHit(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction, bool* OutDeflected, const UObject* SourceMove, bool bMelee,
    FVector* OutWorldTravel)
{
    auto* Source = Cast<UAMEAbilitySystemComponent>(SourceASC);
    auto* Target = UAMEAbilitySystemComponent::Find(Hit.GetActor());
    if (!IsValid(Source) || !IsValid(Target) || !IsValid(Source->GetAvatarActor())
        || !IsValid(Target->GetAvatarActor())) return false;
    const bool Authority = Source->GetAvatarActor()->HasAuthority() && Target->GetAvatarActor()->HasAuthority();
    const bool SourceCanAct = CanAttack(Source);
    const bool TargetAlive = Target->GetVitals() && !Target->IsDefeated();
    const bool SameTeamOrSelf = Source == Target || Source->TeamId == Target->TeamId;
    bool bGuardBlocked = false;
    if (OutDeflected)
    {
        if (AME::Core::DamageAmount(Authority, SourceCanAct, TargetAlive, SameTeamOrSelf,
            RawDamage, false, BlockChipFraction) <= 0.f) return false;
        if (auto* Blade = Target->GetAvatarActor()->FindComponentByClass<UAMEBladeTraceComponent>())
        {
            const auto Result = Blade->ResolveGuardImpact(Source, bHeavy, BlockChipFraction);
            if (Result == EAMEGuardImpact::Deflected)
            {
                *OutDeflected = true;
                return false;
            }
            bGuardBlocked = Result == EAMEGuardImpact::Blocked;
        }
    }
    const bool Blocking = bGuardBlocked || Target->HasMatchingGameplayTag(AMETags::Blocking);
    const float Amount = AME::Core::DamageAmount(Authority, SourceCanAct, TargetAlive,
        SameTeamOrSelf, RawDamage, Blocking, BlockChipFraction);
    if (Amount <= 0) return false;
    FGameplayEffectContextHandle Context = Source->MakeEffectContext();
    Context.AddHitResult(Hit, true);
    if (!Blocking && SourceMove)
        Context.AddSourceObject(SourceMove);
    FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(UAMEDamageEffect::StaticClass(), 1.f, Context);
    if (!Spec.IsValid()) return false;
    Spec.Data->SetSetByCallerMagnitude(AMETags::Damage, -Amount);
    Spec.Data->AddDynamicAssetTag(bHeavy ? AMETags::HeavyDamage : AMETags::LightDamage);
    const bool bCleanMelee = bMelee && !Blocking;
    auto* Attacker = Source->GetAvatarActor();
    auto* Defender = Target->GetAvatarActor();
    const FRotator ContactFacing(0., Defender->GetActorRotation().Yaw, 0.);
    EAMEMeleeRecoil Recoil = EAMEMeleeRecoil::Backward;
    FVector Travel = FVector::ZeroVector;
    if (bCleanMelee)
    {
        const FVector Offset = Defender->GetActorLocation() - Attacker->GetActorLocation();
        if (!Offset.ContainsNaN()) Travel = Offset.GetSafeNormal2D();
        if (Travel.IsNearlyZero()) Travel = FRotator(0., Attacker->GetActorRotation().Yaw, 0.).Vector();
        Recoil = ClassifyRecoil(ContactFacing.UnrotateVector(Travel));
        Spec.Data->SetSetByCallerMagnitude(MeleeRecoilData, static_cast<float>(Recoil));
    }
    // UE 5.8 ActiveGameplayEffectHandle.h: instant GE handles are invalid but WasSuccessfullyApplied is true.
    const bool bApplied = Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Target).WasSuccessfullyApplied();
    if (bApplied && OutWorldTravel) *OutWorldTravel = Travel;
    if (bApplied && bCleanMelee && IsValid(Defender) && !Target->IsDefeated())
    {
        if (auto* Blade = Defender->FindComponentByClass<UAMEBladeTraceComponent>())
            Blade->PlayHitReaction(bHeavy, Recoil, ContactFacing.Yaw, IsValid(Attacker) ? Attacker : nullptr);
    }
    return bApplied;
}
