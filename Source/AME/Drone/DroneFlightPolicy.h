#pragma once

#include <algorithm>
#include <cmath>

// UE 5.8 CharacterMovementComponent.cpp PhysFlying/CalcVelocity supplies swept
// collision, acceleration and braking, but no bounded blocked-command policy.
namespace AME::Drone
{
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
inline bool InRange(double Length, double Range)
{
    return std::isfinite(Length) && Length >= 0 && Length <= Range;
}
inline double ApproachSpeed(double Length, double Tolerance, double Braking, double Maximum)
{
    return std::min(Maximum, std::sqrt(2 * Braking * std::max(0.0, Length - Tolerance)));
}

enum class AutonomyAction { Steer, Wait, Hold, Blocked };
struct AutonomyDecision { AutonomyAction Action; Point Target; };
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

    AutonomyDecision Step(bool Following, Point Location, Point Follow, Point Destination, double DeltaTime,
        double Tolerance, double Range, double MinimumProgress, double Timeout)
    {
        const Point Target = Following ? Follow : Destination;
        // Measure drone motion against the previous target: engineer translation/turns
        // cannot masquerade as blocked flight. Signed progress prevents oscillation resets.
        Progress += Distance(PreviousLocation, PreviousTarget) - Distance(Location, PreviousTarget);
        PreviousLocation = Location;
        PreviousTarget = Target;
        const double Length = Distance(Location, Target);
        if (!InRange(Length, Range)) return {AutonomyAction::Blocked, Target};
        if (Length <= Tolerance)
        {
            Progress = Stalled = 0;
            return {Following ? AutonomyAction::Wait : AutonomyAction::Hold, Target};
        }
        if (Progress >= MinimumProgress) Progress = Stalled = 0;
        else Stalled += DeltaTime;
        return {Stalled >= Timeout ? AutonomyAction::Blocked : AutonomyAction::Steer, Target};
    }
};
}
