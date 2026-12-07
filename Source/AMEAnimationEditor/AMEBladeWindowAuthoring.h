#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEBladeWindowAuthoring.generated.h"

class UAnimMontage;

UCLASS()
class UAMEBladeWindowAuthoring : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool ConfigureBladeWindow(UAnimMontage* Montage);
};
