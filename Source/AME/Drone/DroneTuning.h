#pragma once

#include "Engine/DataAsset.h"
#include "DroneTuning.generated.h"

UCLASS(BlueprintType)
class AME_API UDroneTuning : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float Speed = 500;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float Acceleration = 800;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float Braking = 1000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight")
    FVector FollowOffset = FVector(-250, 100, 0);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float Tolerance = 35;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float CommandRange = 3000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="0.1"))
    float BlockedSeconds = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float ProgressCentimeters = 10;
    // Autonomous routes use engineer navmesh ground Z plus this height (cm).
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Navigation", meta=(ClampMin="25"))
    float GroundHeight = 150;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Navigation", meta=(ClampMin="1"))
    FVector ProjectionExtent = FVector(75, 75, 500);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Navigation", meta=(ClampMin="0.1"))
    float FollowRepathSeconds = 0.25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Navigation", meta=(ClampMin="1"))
    float FollowRepathDistance = 50;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Navigation", meta=(ClampMin="1"))
    float WaypointTolerance = 10;
};
