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

    // Adds or moves a mesh-only socket on a project-owned mesh, such as a blade trace endpoint.
    UFUNCTION(BlueprintCallable, Category = "AME|Animation Authoring")
    static bool SetBladeSocket(USkeletalMesh* Mesh, FName Socket, FName Bone, FVector Location);
};
