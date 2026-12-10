#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "Animation/AnimInstance.h"
#include "AMEWeaponArmsAnimInstance.generated.h"

class UAMEWeaponStanceData;
class UAnimSequence;
class UBlendSpace;

// Parent of the project-owned post-process graph. Its arm slot is driven only by stance montages.
UCLASS()
class AME_API UAMEWeaponArmsAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

public:
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmLayerWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float TorsoLayerWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float IdlePoseBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float FullBodyIdleBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float StowHeadBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float MovingTransferBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float WalkLowerBodyGaitBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float StowBodyBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float StowLegBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmDestinationGaitBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") bool bLeftArmAtDestination = false;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") bool bRightArmAtDestination = false;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmReachBlendSeconds = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float LeftArmReturnSeconds = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float RightArmReturnSeconds = 0.f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stance")
    TObjectPtr<UBlendSpace> DefaultArmedJogBlendSpace;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") TObjectPtr<UBlendSpace> ArmedJogBlendSpace;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmedJogBlendWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmedJogDirection = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ForwardJogPhaseError = -1.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") TObjectPtr<UBlendSpace> ArmedWalkBlendSpace;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") TObjectPtr<UBlendSpace> LockedWalkArmBlendSpace;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float LockedWalkReadyArmBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmedIdleLegBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float IdleForwardArmBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float IdleForwardArmPhase = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmedWalkDirection = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float ArmedWalkBlendWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") TObjectPtr<UAnimSequence> LocomotionStopIdleSequence;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float LocomotionStopIdleBlend = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Stance") float LocomotionIdleContextBlend = 0.f;

    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") TObjectPtr<UAnimSequence> GuardOverlaySequence;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") float GuardOverlayStartTime = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") float GuardOverlayPlayRate = 1.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") bool bGuardOverlayLoop = false;
    // Select MaxAnimationDeltaTime = 0 for this update and -1 at other times.
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") bool bGuardOverlayRestart = false;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") float GuardOverlayWeight = 0.f;
    // How much of the guard clip's torso and head lean shows over the gait.
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") float GuardTorsoWeight = 0.f;
    // How much of the guard clip poses the whole body, standing: its crouch, and its dip and step on a blocked hit.
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Guard") float GuardBodyWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Hit Reaction") float HitFacingWeight = 0.f;
    UPROPERTY(Transient, BlueprintReadOnly, Category = "Hit Reaction") FRotator HitRootRotation = FRotator::ZeroRotator;

    UFUNCTION(BlueprintPure, Category = "Stance", meta = (BlueprintThreadSafe))
    float GetFullBodyHeadWeight() const { return bFullBodyStance ? ArmLayerWeight : 0.f; }

    void ArmLayerPlaying(bool bUseFullBody, bool bRecoveringAttack, bool bStartFromEmpty)
    {
        bFullBodyStance = bUseFullBody;
        if (bUseFullBody && !ArmedGait && bStartFromEmpty) SelectorStart = IdlePoseBlend = 1.f;
        if (bRecoveringAttack || (bUseFullBody && !ArmedGait)) UpdateArmedWeight(0.f, bRecoveringAttack);
    }
    void SetArmedGait(UAMEWeaponStanceData* Data)
    {
        ArmedGait = Data;
        IncomingMontage.Reset();
    }

protected:
    virtual void NativeInitializeAnimation() override;
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;
    virtual void NativePostEvaluateAnimation() override;

private:
    UPROPERTY(Transient) TObjectPtr<UAMEWeaponStanceData> ArmedGait;
    TWeakObjectPtr<UAMEWeaponStanceData> StandingPoseStance;
    float StandingPoseBlend = 0.f;
    float LockFacingPoseWeight = 0.f;
    bool bHeldLockFacingPose = false;
    bool bSeedGaspFacing = false;
    void UpdateStandingPose(float DeltaSeconds, float Target, UAMEWeaponStanceData* Stance);
    TWeakObjectPtr<APawn> PawnOwner;
    void UpdateArmedWeight(float DeltaSeconds, bool bImmediate);
    void UpdateArmedWalk(float DeltaSeconds);
    void UpdateArmedJog(float DeltaSeconds);
    void UpdateTransferPose(float DeltaSeconds);
    void UpdateRootFacing(float DeltaSeconds);
    void UpdateGuardOverlay(float DeltaSeconds);
    void SyncForwardJog(float DeltaSeconds, float JogWeight);
    TWeakObjectPtr<UAnimMontage> IncomingMontage;
    bool bFullBodyStance = false;
    double GuardOverlayPhaseStartedAt = -1.;
    float SelectorStart = 0.f;
    float TransferArmStart = 0.f;
    FAlphaBlend IdleReturn;
    float PreviousSpeed = 0.f;
    float JogProgress = 0.f;
    float WalkProgress = 0.f;
    float LocomotionIdleContextProgress = 0.f;
    float StowHeadProgress = 0.f;
    UFUNCTION() void ArmMontageStarted(UAnimMontage* Montage);
    UFUNCTION() void ArmMontagesEnded()
    {
        SetArmedGait(nullptr);
        bFullBodyStance = false;
        FullBodyIdleBlend = IdlePoseBlend = ArmLayerWeight = TorsoLayerWeight = 0.f;
    }
};
