#pragma once

#include <cmath>

// ACF 4.6 ACMActivateDamageAbilityTask starts immediately and uses wall-clock timers.
// Montage-time startup/active gating is project glue; sweeps/dedup remain in ACMCollisionManagerComponent.
namespace AMECombat
{
inline bool ValidWindow(float Startup, float Active, float Recovery, float Length)
{
    return std::isfinite(Startup) && std::isfinite(Active) && std::isfinite(Recovery)
        && std::isfinite(Length) && Startup >= 0.f && Active > 0.f && Recovery >= 0.f
        && Length >= Startup + Active + Recovery;
}

inline bool IsActive(float Position, float Startup, float Active)
{
    return std::isfinite(Position) && Position >= Startup && Position < Startup + Active;
}
}
