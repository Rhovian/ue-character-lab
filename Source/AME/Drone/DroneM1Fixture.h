#pragma once

#include "GameFramework/Actor.h"
#include "DroneM1Fixture.generated.h"

class ADroneCharacter;
class UAMEPlayerControlComponent;
class UBoxComponent;

// Transient PIE-only probe, invoked with ame.DroneM1 follow|blocked|direct.
UCLASS(NotBlueprintable, Transient)
class ADroneM1Fixture : public AActor
{
    GENERATED_BODY()
public:
    ADroneM1Fixture();
    bool Start(const FString& Scenario);
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UPROPERTY() TObjectPtr<ADroneCharacter> Drone;
    UPROPERTY() TObjectPtr<UAMEPlayerControlComponent> Control;
    UPROPERTY() TObjectPtr<UBoxComponent> Wall;
    FVector Destination;
    FString Case;
    float Elapsed = 0;
    int32 Stage = 0;
};
