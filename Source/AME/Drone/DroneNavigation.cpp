#include "DroneCharacter.h"

#include "DroneTuning.h"
#include "Engine/Engine.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshPath.h"

namespace
{
AME::Drone::Point PointOf(FVector V) { return {V.X, V.Y, V.Z}; }
}

void ADroneCharacter::FailRoute(EDroneRouteFailure Failure)
{
    StopFlight(EDroneFlightMode::Blocked);
    GroundRoute = nullptr;
    RouteFailure = Failure;
    UE_LOG(LogTemp, Warning, TEXT("AME Drone %s: route failed (%s)"), *GetName(),
        *UEnum::GetValueAsString(Failure));
    OnRep_RouteFailure(); // Listen-server feedback as well as replicated observer state.
}

void ADroneCharacter::OnRep_RouteFailure()
{
    if (!GEngine) return;
    if (RouteFailure == EDroneRouteFailure::None) GEngine->RemoveOnScreenDebugMessage(GetUniqueID());
    else GEngine->AddOnScreenDebugMessage(GetUniqueID(), 3600, FColor::Orange,
        FString::Printf(TEXT("Drone route stopped: %s"), *UEnum::GetValueAsString(RouteFailure)));
}

void ADroneCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
    if (GEngine) GEngine->RemoveOnScreenDebugMessage(GetUniqueID());
    Super::EndPlay(Reason);
}

bool ADroneCharacter::PlanGroundRoute(APawn* Engineer, FVector Goal)
{
    // UE 5.8 NavigationSystem.cpp FindPathToLocationSynchronously selects navdata
    // from the supplied pawn's agent properties. Path following via AIController /
    // UPathFollowingComponent would compete with this pawn's direct CMC possession.
    CommandDestination = Goal;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* Data = Nav ? Nav->GetNavDataForProps(Engineer->GetNavAgentPropertiesRef(), GetActorLocation()) : nullptr;
    if (!Data) { FailRoute(EDroneRouteFailure::NoNavigation); return false; }
    FNavLocation Start, End;
    if (!Nav->ProjectPointToNavigation(GetActorLocation() - FVector(0, 0, Settings().GroundHeight),
            Start, Settings().ProjectionExtent, Data)
        || !Nav->ProjectPointToNavigation(Goal, End, Settings().ProjectionExtent, Data))
    {
        FailRoute(EDroneRouteFailure::Unreachable); return false;
    }
    NavigationDestination = End.Location + FVector(0, 0, Settings().GroundHeight);
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(), NavigationDestination), Settings().CommandRange))
    {
        FailRoute(EDroneRouteFailure::OutOfRange); return false;
    }
    GroundRoute = UNavigationSystemV1::FindPathToLocationSynchronously(this, Start.Location, End.Location, Engineer);
    if (!GroundRoute || !GroundRoute->IsValid() || GroundRoute->IsPartial() || GroundRoute->PathPoints.IsEmpty())
    {
        FailRoute(EDroneRouteFailure::Unreachable); return false;
    }
    for (const auto& Point : GroundRoute->GetPath()->GetPathPoints())
    {
        if (FNavMeshNodeFlags(Point.Flags).IsNavLink())
        {
            FailRoute(EDroneRouteFailure::Unreachable); return false; // Ground walk only, no jump/link traversal.
        }
    }
    // NavigationPath.h owns invalidation detection. Stop/report on invalidation;
    // don't silently replace path points underneath our waypoint cursor. Moving
    // offset goals require explicit repath: FindPathToActorSynchronously tracks
    // an actor origin, not a yaw-relative offset (NavigationSystem.h:537).
    GroundRoute->EnableRecalculationOnInvalidation(ENavigationOptionFlag::Disable);
    PlannedGoal = Goal;
    RouteAge = 0;
    NextWaypoint = 0;
    RouteFailure = EDroneRouteFailure::None;
    OnRep_RouteFailure();
    return true;
}

void ADroneCharacter::AdvanceAutonomy(float DeltaSeconds)
{
    if (!HasAuthority() || (FlightMode != EDroneFlightMode::Follow && FlightMode != EDroneFlightMode::Reposition)) return;
    if (GetController() || !IsAuthorized(ResponsibleController)) { StopFlight(EDroneFlightMode::Hold); return; }
    const bool Following = FlightMode == EDroneFlightMode::Follow;
    if (Following) CommandDestination = FollowDestination(EngineerPawn);
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(), CommandDestination), Settings().CommandRange))
    {
        FailRoute(EDroneRouteFailure::OutOfRange); return;
    }
    RouteAge += DeltaSeconds;
    if (Following && RouteAge >= Settings().FollowRepathSeconds
        && FVector::Distance(PlannedGoal, CommandDestination) >= Settings().FollowRepathDistance)
    {
        // Keep the progress window: repeated moving-target replans cannot mask a stall.
        if (!PlanGroundRoute(EngineerPawn, CommandDestination)) return;
    }
    if (!GroundRoute || !GroundRoute->IsValid() || GroundRoute->IsPartial()
        || !GroundRoute->PathPoints.IsValidIndex(NextWaypoint))
    {
        FailRoute(EDroneRouteFailure::RouteInvalidated); return;
    }
    FVector Target;
    do
    {
        const auto Raised = AME::Drone::AboveGround(PointOf(GroundRoute->PathPoints[NextWaypoint]), Settings().GroundHeight);
        Target = FVector(Raised.X, Raised.Y, Raised.Z);
        if (!AME::Drone::AdvanceWaypoint(NextWaypoint, GroundRoute->PathPoints.Num(),
            FVector::Distance(GetActorLocation(), Target), Settings().WaypointTolerance)) break;
        ++NextWaypoint;
    } while (true);
    // String-pulled nav paths can cross changes in ground elevation between corners.
    // Sample the nav surface just ahead so height tracks slopes, not a chord between
    // corner elevations. Keep original corner Z near arrival for precise completion.
    const FVector Horizontal = FVector(Target.X - GetActorLocation().X, Target.Y - GetActorLocation().Y, 0);
    if (Horizontal.Size() > 2 * Settings().Tolerance)
    {
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
        const auto* Data = Nav ? Nav->GetNavDataForProps(EngineerPawn->GetNavAgentPropertiesRef(), GetActorLocation()) : nullptr;
        FNavLocation Surface;
        const FVector Ahead = GetActorLocation() - FVector(0, 0, Settings().GroundHeight)
            + Horizontal.GetClampedToMaxSize(FMath::Max(Settings().WaypointTolerance, Settings().Speed * DeltaSeconds));
        if (!Data || !Nav->ProjectPointToNavigation(Ahead, Surface, FVector(1, 1, Settings().ProjectionExtent.Z), Data))
        {
            FailRoute(EDroneRouteFailure::Unreachable); return;
        }
        Target.Z = Surface.Location.Z + Settings().GroundHeight;
    }
    const bool Final = NextWaypoint == GroundRoute->PathPoints.Num() - 1;
    // Intermediate corners never complete a reposition command. Navmesh routing
    // may travel away from the final goal; progress is against the current segment.
    const auto Action = Progress.Step(Following || !Final, PointOf(GetActorLocation()), PointOf(Target),
        DeltaSeconds, Final ? Settings().Tolerance : Settings().WaypointTolerance,
        Settings().CommandRange, Settings().ProgressCentimeters, Settings().BlockedSeconds);
    if (Action == AME::Drone::AutonomyAction::Blocked)
    {
        FailRoute(EDroneRouteFailure::FlightObstructed); return;
    }
    if (Action != AME::Drone::AutonomyAction::Steer)
    {
        StopFlight(Action == AME::Drone::AutonomyAction::Hold ? EDroneFlightMode::Hold : FlightMode); return;
    }
    const FVector Delta = Target - GetActorLocation();
    GetCharacterMovement()->MaxFlySpeed = AME::Drone::ApproachSpeed(Delta.Size(),
        Final ? Settings().Tolerance : Settings().WaypointTolerance,
        FMath::Max(1.f, Settings().Braking), FMath::Max(1.f, Settings().Speed));
    AddMovementInput(Delta.GetSafeNormal(), 1, true);
}
