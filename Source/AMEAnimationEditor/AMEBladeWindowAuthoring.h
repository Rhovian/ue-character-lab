#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMEBladeWindowAuthoring.generated.h"

class UAnimMontage;
class UAnimSequence;
class USkeletalMesh;

UCLASS()
class UAMEBladeWindowAuthoring : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool ConfigureBladeWindow(UAnimMontage* Montage);

    // Points a project-owned copy of an attack montage at another clip of its skeleton. The copy keeps its slot,
    // play rate and blends, takes the new clip's whole length and loses its notifies.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool SetMontageClip(UAnimMontage* Montage, UAnimSequence* Clip);

    // Slows or speeds an attack montage's windup alone: its clip up to WindupEnd plays at WindupRate and the rest at
    // the montage's own rate, so the strike keeps its speed. Clears the notifies, whose times move.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool SetMontageWindup(UAnimMontage* Montage, float WindupEnd, float WindupRate);

    // Adds or moves a mesh-only socket on a project-owned mesh, such as a blade trace endpoint.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool SetBladeSocket(USkeletalMesh* Mesh, FName Socket, FName Bone, FVector Location);
};
