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
    FVector FollowOffset = FVector(-250, 100, 150);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float Tolerance = 35;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float CommandRange = 3000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="0.1"))
    float BlockedSeconds = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Flight", meta=(ClampMin="1"))
    float ProgressCentimeters = 10;
};
