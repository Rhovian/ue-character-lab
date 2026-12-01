#pragma once

#include "StateTreeTaskBase.h"
#include "DroneFlightTask.generated.h"

class ADroneCharacter;

USTRUCT()
struct FDroneFlightTaskData
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, Category="Context")
    TObjectPtr<ADroneCharacter> Drone;
};

// Component-schema StateTree: bind Drone to its actor context; one persistent running state.
USTRUCT(meta=(DisplayName="AME Drone Flight"))
struct AME_API FDroneFlightTask : public FStateTreeTaskCommonBase
{
    GENERATED_BODY()
    using FInstanceDataType = FDroneFlightTaskData;
    virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
    virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};
