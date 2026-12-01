#pragma once

#include "GameFramework/GameModeBase.h"
#include "AMEGameMode.generated.h"

class UACMCollisionsMasterComponent;

UCLASS()
class AME_API AAMEGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AAMEGameMode();
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="AME")
    TObjectPtr<UACMCollisionsMasterComponent> CollisionMaster;
};
