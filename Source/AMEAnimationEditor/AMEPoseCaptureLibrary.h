#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEPoseCaptureLibrary.generated.h"

class USkeletalMeshComponent;

// Editor measurement of the evaluated pose entering a mesh's post-process graph.
UCLASS()
class UAMEPoseCaptureLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Review")
    static TMap<FName, FTransform> GetPostProcessInputBones(USkeletalMeshComponent* Mesh, const TArray<FName>& Bones);
};
