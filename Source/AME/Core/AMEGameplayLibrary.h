#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEGameplayLibrary.generated.h"

class UAbilitySystemComponent;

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
};
