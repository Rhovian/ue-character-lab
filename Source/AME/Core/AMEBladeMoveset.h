#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEMeleeContact.h"
#include "AMEBladeMoveset.generated.h"

class UAnimMontage;
class USkeletalMeshComponent;

// A melee move whose contact a blade trace finds. Its clip is a montage with one blade window.
USTRUCT(BlueprintType)
struct FAMEBladeMove : public FAMEMeleeMove
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeStart = TEXT("dagger_base");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeEnd = TEXT("dagger_tip");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade", meta = (ClampMin = "0.1"))
    float TraceRadius = 4.f;

    // For forward lunges. Keep the authored forward and vertical root components on a frontal lock.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    bool bAlignLockedForwardMotion = false;

    UAnimMontage* GetMontage() const;
    const TCHAR* GetConfigurationError(USkeletalMeshComponent* Mesh) const;
};

// What one weapon stance does in melee: its attacks, its guard and its weapon's contact.
UCLASS(BlueprintType)
class AME_API UAMEBladeMoveset : public UDataAsset
{
    GENERATED_BODY()

public:
    // The light swings in order. Each step's Join Time is where the next queued swing can take over.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TArray<FAMEBladeMove> LightChain;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    FAMEBladeMove Heavy;

    // Replaces the heavy's montage when it starts from a forward jog.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TObjectPtr<UAnimMontage> MovingHeavyMontage;

    bool CanJoinLightStep(int32 Step) const;
    bool IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly = false) const;

    // This stance's guard: its clips, and its deflect window, chip, opening and arc. The shared melee
    // component runs it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    FAMEGuardClips GuardClips;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    FAMEGuardTuning Guard;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "1", ClampMax = "180"))
    float GuardRiposteRange = 130.f;

    // Arm overlay weight at walk speed and above. The remaining weight keeps the equipped gait.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
    float GuardOverlayMovingWeight = 0.68f;

    // The sound and effect of this stance's weapon. The contact's feel comes from the project's contact rules.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<UAMEWeaponContact> WeaponContact;
};
