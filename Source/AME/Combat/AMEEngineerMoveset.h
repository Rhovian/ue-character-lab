#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEEngineerMoveset.generated.h"

class UAnimMontage;

USTRUCT(BlueprintType)
struct FAMEAttackMove
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    TObjectPtr<UAnimMontage> Montage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
    float Damage = 20.f;

    // Server-authored outgoing chip fraction; Core applies it only to blocking targets.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0", ClampMax = "1"))
    float BlockChipFraction = 0.05f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
    float StartupSeconds = 0.15f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0.001"))
    float ActiveSeconds = 0.12f;

    // Montage remainder is recovery; this minimum rejects a montage trimmed too short.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
    float MinimumRecoverySeconds = 0.3f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeStart = TEXT("dagger_base");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeEnd = TEXT("dagger_tip");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade", meta = (ClampMin = "0.1"))
    float TraceRadius = 4.f;

    const TCHAR* GetConfigurationError(class USkeletalMeshComponent* Mesh) const;
};

UCLASS(BlueprintType)
class AME_API UAMEEngineerMoveset : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "M1")
    FAMEAttackMove Light;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "M1")
    FAMEAttackMove Heavy;
};
