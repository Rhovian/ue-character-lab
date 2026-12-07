#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "AMEWeaponGripAnimInstance.generated.h"

// The visible rig's post-process graph uses these weights on its left and right finger masks.
UCLASS()
class AME_API UAMEWeaponGripAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

public:
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float LeftGripWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float RightGripWeight = 0.f;

    void SetGrip(int32 Side, bool bInHand) { (Side == 0 ? LeftTarget : RightTarget) = bInHand ? 1.f : 0.f; }

protected:
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
    float LeftTarget = 0.f;
    float RightTarget = 0.f;
    float LeftProgress = 0.f;
    float RightProgress = 0.f;
};
