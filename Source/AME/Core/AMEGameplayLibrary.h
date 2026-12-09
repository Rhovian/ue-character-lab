#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEGameplayLibrary.generated.h"

class UAbilitySystemComponent;
class UAMEAbilitySystemComponent;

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
    // Zero when the hit is ineligible: authority, a live acting source, a live opposing target and valid tuning.
    static float GetDamageAmount(const UAMEAbilitySystemComponent* Source, const UAMEAbilitySystemComponent* Target,
        float RawDamage, bool bBlocked, float BlockChipFraction);
    // Applies a hit whose guard outcome the caller has resolved.
    static bool ApplyResolvedHit(UAMEAbilitySystemComponent* Source, UAMEAbilitySystemComponent* Target,
        const FHitResult& Hit, float RawDamage, bool bHeavy, bool bBlocked, float BlockChipFraction);
};
