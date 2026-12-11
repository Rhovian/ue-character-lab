#pragma once

#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "AMEImpactHitstopComponent.generated.h"

class ACharacter;
class USkeletalMeshComponent;

// Local animation lease shared by every melee contact on this participant.
UCLASS()
class UAMEImpactHitstopComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    // Freezes the character's animation for Seconds. SlowDelay after that, it plays at SlowRate for SlowSeconds.
    static void Pause(ACharacter& Character, float Seconds, float SlowDelay = 0.f, float SlowSeconds = 0.f,
        float SlowRate = 1.f);
    // The animation time the freeze and the slow stretch took between two world times. A pose that runs on its own
    // clock subtracts it to stay with the body.
    double GetStalled(double Since, double Now) const;

protected:
    void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend class UAMEMeleeComponent;
    static UAMEImpactHitstopComponent& GetOrCreate(ACharacter& Character);
    TWeakObjectPtr<USkeletalMeshComponent> PausedMesh;
    FTimerHandle ResumeTimer;
    FTimerHandle KnockbackTimer;
    float PreviousRate = 1.f;
    // The rate this lease has set on the mesh, and the world times of its freeze and slow stretch.
    float Rate = 1.f;
    float SlowRate = 1.f;
    double FreezeStart = 0.;
    double FreezeEnd = 0.;
    double SlowStart = 0.;
    double SlowEnd = 0.;

    void Advance();
};
