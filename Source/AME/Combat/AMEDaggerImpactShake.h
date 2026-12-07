#pragma once

#include "Camera/CameraShakeBase.h"
#include "AMEDaggerImpactShake.generated.h"

UCLASS()
class UAMEDaggerImpactShakePattern : public UCameraShakePattern
{
    GENERATED_BODY()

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
class UAMEDaggerImpactShake : public UCameraShakeBase
{
    GENERATED_BODY()

public:
    UAMEDaggerImpactShake(const FObjectInitializer& ObjectInitializer);
};
