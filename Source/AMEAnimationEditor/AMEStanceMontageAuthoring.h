#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEStanceMontageAuthoring.generated.h"

class UAnimMontage;
class UAnimSequence;

UCLASS()
class UAMEStanceMontageAuthoring : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    // Extend a fresh, single-clip transition montage with its matching idle loop.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool AppendIdleLoop(UAnimMontage* Montage, UAnimSequence* IdleLoop);
};
