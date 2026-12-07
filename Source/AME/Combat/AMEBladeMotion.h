#pragma once

#include "Animation/AnimMetaData.h"
#include "AMEBladeMotion.generated.h"

// Marks a single-sequence attack montage with weapon tracks authored in mesh space.
UCLASS()
class AME_API UAMEBladeMotion : public UAnimMetaData
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, Category = "Blade Trace")
    FName BladeStart = TEXT("dagger_motion_base");

    UPROPERTY(EditAnywhere, Category = "Blade Trace")
    FName BladeEnd = TEXT("dagger_motion_tip");

    UPROPERTY(EditAnywhere, Category = "Weapon Motion")
    FName LeftWeaponTrack = TEXT("weapon_l");

    UPROPERTY(EditAnywhere, Category = "Weapon Motion")
    FName RightWeaponTrack = TEXT("weapon_r");
};
