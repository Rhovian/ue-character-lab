#include "AMEWeaponGripAnimInstance.h"

void UAMEWeaponGripAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    constexpr float GripBlendSeconds = .1f;
    LeftProgress = FMath::FInterpConstantTo(LeftProgress, LeftTarget, DeltaSeconds, 1.f / GripBlendSeconds);
    RightProgress = FMath::FInterpConstantTo(RightProgress, RightTarget, DeltaSeconds, 1.f / GripBlendSeconds);
    LeftGripWeight = FMath::SmoothStep(0.f, 1.f, LeftProgress);
    RightGripWeight = FMath::SmoothStep(0.f, 1.f, RightProgress);
}
