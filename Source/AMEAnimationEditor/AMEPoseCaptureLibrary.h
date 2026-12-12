#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEPoseCaptureLibrary.generated.h"

class AActor;
class USkeletalMeshComponent;

// Editor measurement of the evaluated pose entering a mesh's post-process graph.
UCLASS()
class UAMEPoseCaptureLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Review")
    static TMap<FName, FTransform> GetPostProcessInputBones(USkeletalMeshComponent* Mesh, const TArray<FName>& Bones);

    // What an actor's melee component is doing this frame, for a combat capture. GuardPhase is EAMEGuardPhase
    // as a number, GuardRaised, Reacting and Committed are 1 or 0, and GuardClipPosition is -1 with no clip.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Review")
    static TMap<FName, float> GetMeleeState(const AActor* Actor);
};
