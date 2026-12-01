#pragma once

#include <cmath>

namespace AME::Core
{
    inline float DamageAmount(bool Authority, bool SourceCanAct, bool TargetAlive,
        bool SameTeamOrSelf, float RawDamage, bool Blocking, float ChipFraction)
    {
        if (!Authority || !SourceCanAct || !TargetAlive || SameTeamOrSelf
            || !std::isfinite(RawDamage) || RawDamage <= 0
            || !std::isfinite(ChipFraction) || ChipFraction < 0 || ChipFraction > 1) return 0;
        return RawDamage * (Blocking ? ChipFraction : 1.f);
    }

    // Operator ruling: a live directly controlled drone remains playable after engineer defeat.
    inline bool KeepDroneControlAfterDefeat(bool EngineerDefeated, bool DroneCanAct, bool ControlsDrone)
    {
        return EngineerDefeated && DroneCanAct && ControlsDrone;
    }

    // GAS Health change delegates fire for every change, not only damage executions.
    // UE 5.8 AbilitySystemComponent.h GetGameplayAttributeValueChangeDelegate does not latch defeat.
    class DefeatLatch
    {
    public:
        bool Update(bool Authority, float Health)
        {
            if (!Authority || Defeated || Health > 0 || !std::isfinite(Health)) return false;
            Defeated = true;
            return true;
        }
        bool IsDefeated() const { return Defeated; }
    private:
        bool Defeated = false;
    };
}
