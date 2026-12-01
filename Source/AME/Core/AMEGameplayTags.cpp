#include "AMEGameplayTags.h"

namespace AMETags
{
    UE_DEFINE_GAMEPLAY_TAG(Defeated, "State.Defeated");
    UE_DEFINE_GAMEPLAY_TAG(Disabled, "State.Disabled");
    UE_DEFINE_GAMEPLAY_TAG(Blocking, "State.Blocking");
    UE_DEFINE_GAMEPLAY_TAG(Cover, "State.Cover");
    UE_DEFINE_GAMEPLAY_TAG(HeavyPunish, "State.Combat.Opening.HeavyPunish");
    UE_DEFINE_GAMEPLAY_TAG(LightPunish, "State.Combat.Opening.LightPunish");
    UE_DEFINE_GAMEPLAY_TAG(Damage, "Data.Damage");
    UE_DEFINE_GAMEPLAY_TAG(LightDamage, "Damage.Light");
    UE_DEFINE_GAMEPLAY_TAG(HeavyDamage, "Damage.Heavy");
}
