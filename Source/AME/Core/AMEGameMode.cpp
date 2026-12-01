#include "AMEGameMode.h"
#include "ACMCollisionsMasterComponent.h"
#include "AMEHUD.h"

AAMEGameMode::AAMEGameMode()
{
    HUDClass = AAMEHUD::StaticClass();
    CollisionMaster = CreateDefaultSubobject<UACMCollisionsMasterComponent>(TEXT("CollisionMaster"));
}
