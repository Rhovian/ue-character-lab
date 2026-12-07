#pragma once

#include "AMEMeleeRecoil.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEGameplayLibrary.generated.h"

class UAbilitySystemComponent;
struct FGameplayEffectSpec;

UCLASS()
class AME_API UAMEGameplayLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure, Category="AME|GAS")
    static bool CanAttack(UAbilitySystemComponent* SourceASC);
    // Trusted server hit only. True means a nonzero instant GE applied; no RPC accepts targets or damage.
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="AME|GAS")
    static bool ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
        float RawDamage, bool bHeavy, float BlockChipFraction = 0.05f);
    // Returns the captured travel for a clean hit, or zero for chip/rejected hits.
    static bool ApplyMoveDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
        float RawDamage, bool bHeavy, float BlockChipFraction, const UObject* SourceMove,
        FVector& OutWorldTravel);
    static bool ApplyMeleeHit(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
        float RawDamage, bool bHeavy, bool& bDeflected, float BlockChipFraction = 0.05f);
    static bool GetMeleeRecoil(const FGameplayEffectSpec& Spec, EAMEMeleeRecoil& Out);
private:
    static bool ApplyHit(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
        float RawDamage, bool bHeavy, float BlockChipFraction, bool* OutDeflected,
        const UObject* SourceMove, bool bMelee, FVector* OutWorldTravel = nullptr);
};
