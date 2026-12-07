#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEWeaponStanceData.generated.h"

class UAnimInstance;
class UAMEEngineerMoveset;
class UAnimMontage;
class UAnimSequence;
class UBlendSpace;
class UStaticMesh;

USTRUCT(BlueprintType)
struct FAMEWeaponMount
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") FName HandSocket;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") FName StowSocket = TEXT("pelvis");
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") FTransform GripTransform;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") FTransform StowTransform;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount", meta = (ClampMin = "0")) float DrawTransferTime = .26f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount", meta = (ClampMin = "0")) float StowTransferTime = .63f;
};

UCLASS(BlueprintType)
class AME_API UAMEWeaponStanceData : public UDataAsset
{
    GENERATED_BODY()

public:
    UAMEWeaponStanceData()
    {
        Left.HandSocket = TEXT("hand_l");
        Right.HandSocket = TEXT("hand_r");
        Right.DrawTransferTime = .32f;
        Right.StowTransferTime = .37f;
    }

    // Optional key into the visible character's equipped retarget profiles. None uses its default.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") FName EquippedPoseProfile;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") TObjectPtr<UStaticMesh> WeaponMesh;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") TSubclassOf<UAnimInstance> GripPostProcessClass;
    // Selected when the pawn spawns. Older stances use the combat component's configured moveset.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat") TObjectPtr<UAMEEngineerMoveset> CombatMoveset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") FAMEWeaponMount Left;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") FAMEWeaponMount Right;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") TObjectPtr<UAnimMontage> DrawMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") TObjectPtr<UAnimMontage> StowMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance",
        meta = (ToolTip = "Use the weapon pose at standing idle. Keep its upper body during movement and blend the legs back to locomotion."))
    bool bUseFullBodyArmedIdle = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance", meta = (ClampMin = "0", ClampMax = "1", UIMin = "0", UIMax = "1",
        ToolTip = "Blends the upper body, including the spine supporting the shoulders, at rest with this weapon drawn. 0 uses the base idle. 1 uses the weapon clip's upper-body pose. The optional idle leg weight is tuned separately."))
    float ArmedIdleWeight = .70f;

    // Mix the idle montage's lower body into the standing locomotion pose.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", ClampMax = "1"))
    float ArmedIdleLegWeight = 0.f;

    // Use the forward sample of LockedWalkArmBlendSpace at this normalized time while standing. -1 disables it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "-1", ClampMax = "1"))
    float IdleForwardArmPhase = -1.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance", meta = (ClampMin = "0", ClampMax = "1"))
    float ArmedWalkWeight = .55f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance", meta = (ClampMin = "0", ClampMax = "1"))
    float ArmedRunWeight = .35f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance", meta = (ClampMin = "0", Units = "s",
        ToolTip = "Game seconds to blend from the current arm weight to a settled idle target. Slowing down or editing the idle weight retargets from the current blend. After an attack, Dead Blending eases the outgoing pose into the current armed pose over this duration. 0 is immediate."))
    float ArmedIdleReturnSeconds = .50f;
    // Extra authored time after each draw contact before that arm starts blending into its moving gait.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", Units = "s"))
    float MovingDrawFollowThroughSeconds = 0.f;

    // The component loops the first section of this DefaultSlot arm montage.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance") TObjectPtr<UAnimMontage> ArmedMontage;

    // Directional in-place upper-body jog. The lower body stays on base locomotion.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion")
    TObjectPtr<UBlendSpace> ArmedJogBlendSpace;

    // Directional in-place arm cycles for target-locked walking, independent of free locomotion.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion")
    TObjectPtr<UBlendSpace> LockedWalkArmBlendSpace;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", ClampMax = "1"))
    float LockedWalkReadyArmWeight = 0.f;

    // Optional directional in-place upper-body walk. The lower body stays on base locomotion.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion")
    TObjectPtr<UBlendSpace> ArmedWalkBlendSpace;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", ClampMax = "1"))
    float ArmedWalkBlendScale = 1.f;

    // Optional in-place upper-body idle after grounded armed locomotion.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion")
    TObjectPtr<UAnimSequence> LocomotionStopIdleSequence;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", ClampMax = "1"))
    float LocomotionStopIdleUpperBodyWeight = .5f;

    // Time to leave the ready pose when movement resumes after an attack. Zero is immediate.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stance|Locomotion", meta = (ClampMin = "0", Units = "s"))
    float IdleDepartureSeconds = .24f;
};
