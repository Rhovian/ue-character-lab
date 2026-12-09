#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "AMEDroneControl.generated.h"

class AController;
class APawn;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UAMEDroneControl : public UInterface
{
    GENERATED_BODY()
};

class AME_API IAMEDroneControl
{
    GENERATED_BODY()
public:
    virtual bool InitializeFlight(AController* Responsible, APawn* Engineer) = 0;
    virtual bool RequestFollow(AController* Requester) = 0;
    // The drone owns the tuning; Core uses this same drone-centered range for server aim projection.
    virtual float GetCommandRange() const = 0;
    // Local presentation of the drone's replicated route failure. Empty text means no current failure.
    virtual FText GetRouteFailureText() const = 0;
    virtual bool RequestReposition(AController* Requester, FVector Destination) = 0;
    virtual void FlightInput(FVector WorldInput) = 0;
};
