#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AMESoundCueAuthoring.generated.h"

class USoundCue;
class USoundWave;

UCLASS()
class UAMESoundCueAuthoring : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    // Adds one layer to a project-owned cue: each play picks one of Waves, never the same twice running, at Volume
    // and a pitch between PitchMin and PitchMax. The cue plays all its layers together. bReset empties the cue first.
    UFUNCTION(BlueprintCallable, Category = "AME|Audio Authoring")
    static bool AddCueLayer(USoundCue* Cue, const TArray<USoundWave*>& Waves, float Volume = 1.f, float PitchMin = 1.f,
        float PitchMax = 1.f, bool bReset = false);
};
