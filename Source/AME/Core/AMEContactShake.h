#pragma once

#include "Camera/CameraShakeBase.h"
#include "AMEContactShake.generated.h"

UCLASS()
class UAMEContactShakePattern : public UCameraShakePattern
{
    GENERATED_BODY()

public:
    // Degrees the field of view closes by at the start, at a shake scale of one.
    float Punch = 0.f;

private:
    FCameraShakeState State;

    void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override;
    void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override { State.Start(this, Params); }
    void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params,
        FCameraShakePatternUpdateResult& OutResult) override;
    bool IsFinishedImpl() const override { return !State.IsPlaying(); }
    void StopShakePatternImpl(const FCameraShakePatternStopParams& Params) override { State.Stop(Params.bImmediately); }
};

UCLASS()
class UAMEContactShake : public UCameraShakeBase
{
    GENERATED_BODY()

public:
    UAMEContactShake(const FObjectInitializer& ObjectInitializer);
};
