#pragma once

#include <cmath>

// ACF 4.6 ACMActivateDamageAbilityTask starts immediately and uses wall-clock timers.
// Montage-time startup/active gating is project glue; sweeps/dedup remain in ACMCollisionManagerComponent.
namespace AMECombat
{
template <typename MoveType>
inline bool ValidWindow(const MoveType& Move, float Length)
{
    return std::isfinite(Length) && Move.StartupSeconds >= 0.f && Move.ActiveSeconds > 0.f
        && Move.MinimumRecoverySeconds >= 0.f
        && Length >= Move.StartupSeconds + Move.ActiveSeconds + Move.MinimumRecoverySeconds;
}

inline bool IsActive(float Position, float Startup, float Active)
{
    return Position >= Startup && Position < Startup + Active;
}
}
