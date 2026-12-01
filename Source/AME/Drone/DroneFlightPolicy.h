#pragma once

#include <algorithm>
#include <cmath>

// UE 5.8 CharacterMovementComponent.cpp PhysFlying/CalcVelocity supplies swept
// collision, acceleration and braking, but no bounded blocked-command policy.
namespace AME::Drone
{
enum class FlightControl { Autonomous, DirectEntry, Direct };
struct FlightEligibility
{
    bool DroneCanAct = false;
    bool EngineerCanAct = false;
    bool Allows(FlightControl Control) const
    {
        return DroneCanAct && (Control == FlightControl::Direct || EngineerCanAct);
    }
};
struct Point { double X = 0, Y = 0, Z = 0; };
inline double Distance(Point A, Point B)
{
    return std::sqrt((A.X-B.X)*(A.X-B.X) + (A.Y-B.Y)*(A.Y-B.Y) + (A.Z-B.Z)*(A.Z-B.Z));
}
inline Point FollowTarget(Point Engineer, double YawDegrees, Point Offset)
{
    const double Yaw = YawDegrees * 3.14159265358979323846 / 180;
    return {Engineer.X + Offset.X*std::cos(Yaw) - Offset.Y*std::sin(Yaw),
        Engineer.Y + Offset.X*std::sin(Yaw) + Offset.Y*std::cos(Yaw), Engineer.Z + Offset.Z};
}
inline Point AboveGround(Point Ground, double Height)
{
    return {Ground.X, Ground.Y, Ground.Z + Height};
}
// NavigationSystem supplies the path. Cursor progression is independent of engine
// types so corner retention/final arrival can be exercised by the offline gate.
inline bool AdvanceWaypoint(int Index, int Count, double Length, double Tolerance)
{
    return Index + 1 < Count && Length <= Tolerance;
}
enum class RouteIntent { Follow, Reposition };
enum class RouteRecovery { Stop, Wait, Replan };
inline RouteRecovery RecoveryFor(RouteIntent Intent, double WaitingSeconds, double Interval)
{
    if (Intent == RouteIntent::Reposition) return RouteRecovery::Stop;
    return WaitingSeconds >= Interval ? RouteRecovery::Replan : RouteRecovery::Wait;
}
enum class ProjectionUse { Route, HeightSample };
enum class ProjectionAction { UseSurface, KeepCorner, FailRoute };
inline ProjectionAction ResolveProjection(ProjectionUse Use, bool Projected)
{
    return Projected ? ProjectionAction::UseSurface
        : Use == ProjectionUse::HeightSample ? ProjectionAction::KeepCorner : ProjectionAction::FailRoute;
}
inline double StartProjectionDepth(double GoalDepth, double CommandRange, double GroundHeight)
{
    return std::max(GoalDepth, CommandRange + GroundHeight);
}
inline bool InRange(double Length, double Range)
{
    return std::isfinite(Length) && Length >= 0 && Length <= Range;
}
inline double RouteSpeed(bool Final, double Length, double Tolerance, double Braking, double Maximum)
{
    return Final ? std::min(Maximum, std::sqrt(2 * Braking * std::max(0.0, Length - Tolerance))) : Maximum;
}

enum class AutonomyAction { Steer, Wait, Hold, Blocked };
struct AutonomyPolicy
{
    Point PreviousLocation, PreviousTarget;
    double Progress = 0;
    double Stalled = 0;

    void Reset(Point Location, Point Target)
    {
        PreviousLocation = Location;
        PreviousTarget = Target;
        Progress = Stalled = 0;
    }

    AutonomyAction Step(bool ContinueAfterArrival, Point Location, Point Target, double DeltaTime,
        double Tolerance, double Range, double MinimumProgress, double Timeout)
    {
        // Measure drone motion against the previous target: engineer translation/turns
        // cannot masquerade as blocked flight. Signed progress prevents oscillation resets.
        Progress = std::max(-MinimumProgress, Progress
            + Distance(PreviousLocation, PreviousTarget) - Distance(Location, PreviousTarget));
        PreviousLocation = Location;
        PreviousTarget = Target;
        const double Length = Distance(Location, Target);
        if (!InRange(Length, Range)) return AutonomyAction::Blocked;
        if (Length <= Tolerance)
        {
            Progress = Stalled = 0;
            return ContinueAfterArrival ? AutonomyAction::Wait : AutonomyAction::Hold;
        }
        if (Progress >= MinimumProgress) Progress = Stalled = 0;
        else Stalled += DeltaTime;
        return Stalled >= Timeout ? AutonomyAction::Blocked : AutonomyAction::Steer;
    }
};
}
