#pragma once

#include "CoreMinimal.h"
#include "AMEMeleeRecoil.generated.h"

// Horizontal travel in the defender's frame at contact. A head-on hit normally recoils Backward.
UENUM(BlueprintType)
enum class EAMEMeleeRecoil : uint8
{
    Forward,
    Backward,
    Left,
    Right
};
