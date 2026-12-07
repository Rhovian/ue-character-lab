#pragma once

#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "AMEImpactHitstopComponent.generated.h"

class ACharacter;
class USkeletalMeshComponent;

// Local animation lease shared by all dagger impacts on this participant.
UCLASS()
class UAMEImpactHitstopComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    static void Pause(ACharacter& Character, float Seconds);

protected:
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend class UAMEBladeTraceComponent;
    static UAMEImpactHitstopComponent& GetOrCreate(ACharacter& Character);
    TWeakObjectPtr<USkeletalMeshComponent> PausedMesh;
    FTimerHandle ResumeTimer;
    FTimerHandle KnockbackTimer;
    float PreviousRate = 1.f;

    void Resume();
};
