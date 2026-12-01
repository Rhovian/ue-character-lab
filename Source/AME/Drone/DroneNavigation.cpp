#include "DroneCharacter.h"

#include "DroneTuning.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "NavMesh/NavMeshPath.h"


void ADroneCharacter::FailRoute(EDroneRouteFailure Failure)
{
    const auto Intent = FlightMode == EDroneFlightMode::Follow || FlightMode == EDroneFlightMode::FollowWaiting
        ? AME::Drone::RouteIntent::Follow : AME::Drone::RouteIntent::Reposition;
    const auto Mode = AME::Drone::IsTerminal(Intent)
        ? EDroneFlightMode::Blocked : EDroneFlightMode::FollowWaiting;
    const bool Changed = FlightMode != Mode || RouteFailure != Failure;
    StopFlight(Mode);
    GroundRoute = nullptr;
    RouteFailure = Failure;
    RouteAge = 0;
    if (Changed) UE_LOG(LogAMEDrone, Warning, TEXT("AME Drone %s: route %s (%s)"), *GetName(),
        Mode == EDroneFlightMode::FollowWaiting ? TEXT("waiting") : TEXT("stopped"), *UEnum::GetValueAsString(Failure));
}

FText ADroneCharacter::GetRouteFailureText() const
{
    return RouteFailure == EDroneRouteFailure::None ? FText::GetEmpty()
        : FText::Format(FlightMode == EDroneFlightMode::FollowWaiting
            ? NSLOCTEXT("AMEDrone", "FollowWaiting", "Drone following: waiting for route ({0})")
            : NSLOCTEXT("AMEDrone", "RouteStopped", "Drone route stopped: {0}"),
            UEnum::GetDisplayValueAsText(RouteFailure));
}

bool ADroneCharacter::PlanGroundRoute(APawn* Engineer, FVector Goal)
{
    // UE 5.8 NavigationSystem.cpp FindPathToLocationSynchronously selects navdata
    // from the supplied pawn's agent properties. Path following via AIController /
    // UPathFollowingComponent would compete with this pawn's direct CMC possession.
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    const auto* Data = Nav ? Nav->GetNavDataForProps(Engineer->GetNavAgentPropertiesRef(), GetActorLocation()) : nullptr;
    if (!Data) { FailRoute(EDroneRouteFailure::NoNavigation); return false; }
    FNavLocation Start, End;
    FVector StartExtent = Settings().ProjectionExtent;
    StartExtent.Z = AME::Drone::StartProjectionDepth(StartExtent.Z, Settings().CommandRange, Settings().GroundHeight);
    const bool Projected = Nav->ProjectPointToNavigation(GetActorLocation() - FVector(0, 0, Settings().GroundHeight),
            Start, StartExtent, Data)
        && Nav->ProjectPointToNavigation(Goal, End, Settings().ProjectionExtent, Data);
    if (AME::Drone::ResolveProjection(AME::Drone::ProjectionUse::Route, Projected)
        == AME::Drone::ProjectionAction::FailRoute)
    {
        FailRoute(EDroneRouteFailure::Unreachable); return false;
    }
    const FVector ProjectedDestination = End.Location + FVector(0, 0, Settings().GroundHeight);
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(), ProjectedDestination), Settings().CommandRange))
    {
        FailRoute(EDroneRouteFailure::OutOfRange); return false;
    }
    GroundRoute = UNavigationSystemV1::FindPathToLocationSynchronously(this, Start.Location, End.Location, Engineer);
    if (!GroundRoute || !GroundRoute->IsValid() || GroundRoute->IsPartial())
    {
        FailRoute(EDroneRouteFailure::Unreachable); return false;
    }
    const auto NativePath = GroundRoute->GetPath();
    for (const auto& Point : NativePath->GetPathPoints())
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
    CommandDestination = Goal;
    NavigationDestination = ProjectedDestination;
    PlannedGoal = Goal;
    RouteStartLocation = GetActorLocation();
    RouteAge = 0;
    NextWaypoint = 0;
    RouteFailure = EDroneRouteFailure::None;
    return true;
}

int32 ADroneCharacter::GetRoutePointCount() const
{
    const auto NativePath = GroundRoute ? GroundRoute->GetPath() : FNavPathSharedPtr();
    return NativePath.IsValid() ? NativePath->GetPathPoints().Num() : 0;
}

void ADroneCharacter::AdvanceAutonomy(float DeltaSeconds)
{
    if (!HasAuthority() || (FlightMode != EDroneFlightMode::Follow && FlightMode != EDroneFlightMode::Reposition
        && FlightMode != EDroneFlightMode::FollowWaiting)) return;
    if (GetController() || !IsAuthorized(ResponsibleController)) { StopFlight(EDroneFlightMode::Hold); return; }
    RouteAge += DeltaSeconds;
    if (FlightMode == EDroneFlightMode::FollowWaiting)
    {
        // UE 5.8 NavigationSystem.cpp FindPathToLocationSynchronously does not set
        // a path on unsuccessful queries. There is no native path to auto-recalculate
        // for an off-mesh offset goal; StateTree ticks bound re-query frequency here.
        if (AME::Drone::ShouldReplan(RouteAge, Settings().FollowRepathSeconds))
        {
            if (AME::Drone::InRange(FVector::Distance(GetActorLocation(), FollowDestination(EngineerPawn)), Settings().CommandRange))
                RequestFollow(ResponsibleController);
            else FailRoute(EDroneRouteFailure::OutOfRange);
        }
        return; // Hold stationary until a route succeeds; never steer a stale path.
    }
    const bool Following = FlightMode == EDroneFlightMode::Follow;
    const FVector Goal = Following ? FollowDestination(EngineerPawn) : CommandDestination;
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(), Goal), Settings().CommandRange))
    {
        FailRoute(EDroneRouteFailure::OutOfRange); return;
    }
    if (Following && AME::Drone::ShouldReplan(RouteAge, Settings().FollowRepathSeconds)
        && FVector::Distance(PlannedGoal, Goal) >= Settings().FollowRepathDistance)
    {
        // Keep the progress window: repeated moving-target replans cannot mask a stall.
        if (!PlanGroundRoute(EngineerPawn, Goal)) return;
    }
    if (!GroundRoute || !GroundRoute->IsValid() || GroundRoute->IsPartial())
    {
        FailRoute(EDroneRouteFailure::RouteInvalidated); return;
    }
    const auto NativePath = GroundRoute->GetPath();
    const auto& Points = NativePath->GetPathPoints();
    if (!Points.IsValidIndex(NextWaypoint)) { FailRoute(EDroneRouteFailure::RouteInvalidated); return; }
    FVector Target;
    do
    {
        const auto Raised = AME::Drone::AboveGround(PointOf(Points[NextWaypoint].Location), Settings().GroundHeight);
        Target = FVector(Raised.X, Raised.Y, Raised.Z);
        const FVector SegmentStart = NextWaypoint == 0 ? RouteStartLocation
            : Points[NextWaypoint - 1].Location + FVector(0, 0, Settings().GroundHeight);
        if (!AME::Drone::AdvanceWaypoint(NextWaypoint, Points.Num(), PointOf(GetActorLocation()),
            PointOf(SegmentStart), PointOf(Target), Settings().WaypointTolerance)) break;
        UE_LOG(LogAMEDrone, Verbose, TEXT("corner-pass actor=%s index=%d location=%s corner=%s distance=%.2f"),
            *GetName(), NextWaypoint, *GetActorLocation().ToString(), *Target.ToString(),
            FVector::Distance(GetActorLocation(), Target));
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
        const bool Sampled = Data && Nav->ProjectPointToNavigation(Ahead, Surface,
            FVector(1, 1, Settings().ProjectionExtent.Z), Data);
        switch (AME::Drone::ResolveProjection(AME::Drone::ProjectionUse::HeightSample, Sampled))
        {
        case AME::Drone::ProjectionAction::UseSurface: Target.Z = Surface.Location.Z + Settings().GroundHeight; break;
        case AME::Drone::ProjectionAction::KeepCorner: break; // Optional comfort sample, not path reachability.
        case AME::Drone::ProjectionAction::FailRoute: FailRoute(EDroneRouteFailure::Unreachable); return;
        }
    }
    const bool Final = NextWaypoint == Points.Num() - 1;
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
    const auto Role = Final ? AME::Drone::WaypointRole::Final
        : NextWaypoint == 0 ? AME::Drone::WaypointRole::Entry : AME::Drone::WaypointRole::Corner;
    GetCharacterMovement()->MaxFlySpeed = AME::Drone::RouteSpeed(Role, Delta.Size(),
        Final ? Settings().Tolerance : Settings().WaypointTolerance,
        FMath::Max(1.f, Settings().Braking), FMath::Max(1.f, Settings().Speed));
    AddMovementInput(Delta.GetSafeNormal(), 1, true);
}
