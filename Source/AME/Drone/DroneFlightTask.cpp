#include "DroneFlightTask.h"
#include "DroneCharacter.h"
#include "StateTreeExecutionContext.h"

EStateTreeRunStatus FDroneFlightTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
    auto* Drone = Context.GetInstanceData(*this).Drone.Get();
    if (!IsValid(Drone) || !Drone->HasAuthority())
    {
        UE_LOG(LogAMEDrone, Error, TEXT("AME Drone Flight task: missing Drone context or non-authority execution"));
        return EStateTreeRunStatus::Failed;
    }
    Drone->AdvanceAutonomy(DeltaTime);
    return EStateTreeRunStatus::Running;
}
