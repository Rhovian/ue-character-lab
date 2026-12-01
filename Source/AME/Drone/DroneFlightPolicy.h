#pragma once

#include <algorithm>
#include <cmath>

// Engine-independent command policy. UE 5.8 CharacterMovementComponent supplies swept
// collision, acceleration and braking; it does not bound blocked command duration.
// See Engine/Source/Runtime/Engine/Private/Components/CharacterMovementComponent.cpp,
// PhysFlying and CalcVelocity. No second movement integrator or path-search loop here.
namespace AME::Drone
{
inline bool AcceptCommand(bool Authority, bool Authorized, bool Direct, double Distance, double Range)
{
    return Authority && Authorized && !Direct && std::isfinite(Distance) && Distance >= 0 && Distance <= Range;
}

inline double ApproachSpeed(double Distance, double Tolerance, double Braking, double Maximum)
{
    return std::min(Maximum, std::sqrt(2 * Braking * std::max(0.0, Distance - Tolerance)));
}

struct ProgressWatch
{
    double Best = 0;
    double Stalled = 0;

    void Reset(double Distance) { Best = Distance; Stalled = 0; }

    bool Update(double Distance, double DeltaTime, double MinimumProgress, double Timeout)
    {
        if (Best - Distance >= MinimumProgress)
        {
            Reset(Distance);
        }
        else
        {
            Stalled += DeltaTime;
        }
        return Stalled >= Timeout;
    }
};
}
