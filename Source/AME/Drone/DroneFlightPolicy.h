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
// UE 5.8 PathFollowingComponent.cpp HasReachedCurrentTarget also accepts passage
// beyond the incoming segment. We cannot use that AIController-owned follower while
// sharing direct possession; keep this geometric decision in the offline gate.
inline bool AdvanceWaypoint(int Index, int Count, Point Location, Point SegmentStart, Point Corner, double Tolerance)
{
    if (Index + 1 >= Count) return false; // Final point still requires braking/arrival.
    if (Distance(Location, Corner) <= Tolerance) return true;
    const double X = Corner.X - SegmentStart.X, Y = Corner.Y - SegmentStart.Y;
    const double Z = Corner.Z - SegmentStart.Z;
    if (Index == 0) // Capture the ground-height entry leg in 3D before following ground corners.
        return X*X + Y*Y + Z*Z < 1e-8
            || (Location.X - Corner.X)*X + (Location.Y - Corner.Y)*Y + (Location.Z - Corner.Z)*Z > 0;
    if (X*X + Y*Y > 1e-8)
        return (Location.X - Corner.X)*X + (Location.Y - Corner.Y)*Y > 0;
    return std::abs(Z) < 1e-8 || (Location.Z - Corner.Z)*Z > 0;
}
enum class RouteIntent { Follow, Reposition };
inline bool IsTerminal(RouteIntent Intent)
{
    return Intent == RouteIntent::Reposition;
}
inline bool ShouldReplan(double WaitingSeconds, double Interval)
{
    return WaitingSeconds >= std::max(0.1, Interval);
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
enum class WaypointRole { Entry, Corner, Final };
inline double RouteSpeed(WaypointRole Role, double Length, double Tolerance, double Braking, double Maximum)
{
    return Role == WaypointRole::Corner ? Maximum
        : std::min(Maximum, std::sqrt(2 * Braking * std::max(0.0, Length - Tolerance)));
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
