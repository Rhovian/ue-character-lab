#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AMEKeyboardGaitPawn.generated.h"

UINTERFACE(BlueprintType, Blueprintable)
class UAMEKeyboardGaitPawn : public UInterface
{
    GENERATED_BODY()
};

class AME_API IAMEKeyboardGaitPawn
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintImplementableEvent, Category="AME|Input")
    void ApplyKeyboardGait(bool bWalk, bool bSprint, bool bStrafe);

    UFUNCTION(BlueprintImplementableEvent, Category="AME|Input")
    void ReleaseKeyboardGait();
};
