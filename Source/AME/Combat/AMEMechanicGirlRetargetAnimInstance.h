#pragma once

#include "Animation/AnimInstance.h"
#include "Retargeter/IKRetargetProfile.h"
#include "AMEMechanicGirlRetargetAnimInstance.generated.h"

class UIKRetargeter;

UCLASS()
class AME_API UAMEMechanicGirlRetargetAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

protected:
    virtual void NativeInitializeAnimation() override;
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Retarget")
    TObjectPtr<UIKRetargeter> CharacterRetargeter;

    UPROPERTY(EditDefaultsOnly, Category = "Retarget")
    TObjectPtr<UIKRetargeter> DefaultEquippedRetargeter;

    // Settings belong to this visible rig. Sets that share its default need no entry.
    UPROPERTY(EditDefaultsOnly, Category = "Retarget")
    TMap<FName, TObjectPtr<UIKRetargeter>> EquippedRetargeterByProfile;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Retarget")
    TObjectPtr<UIKRetargeter> EquippedRetargeter;

    UPROPERTY(EditDefaultsOnly, Category = "Retarget")
    FRetargetProfile UnarmedIdleSettings;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Retarget")
    FRetargetProfile ArmRetargetProfile;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Retarget")
    float UnarmedIdleWeight = 0.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Retarget")
    float EquippedRetargetWeight = 0.f;

private:
    FRetargetProfile BaselineSettings;
    double LastFacingYaw = 0.;
    bool bInitializedWeight = false;
};
