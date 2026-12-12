#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/TimerHandle.h"
#include "../Core/AMECombatControls.h"
#include "AMEWeaponStanceComponent.generated.h"

class UAMEWeaponStanceData;
class UAnimInstance;
class UAnimInstance;
class UAnimMontage;
class UChildActorComponent;
class UGameplayAbility;
class USkeletalMeshComponent;
class UStaticMeshComponent;

USTRUCT(BlueprintType)
struct FAMEWeaponStanceState
{
    GENERATED_BODY()

    // Last completed stance. During a transfer, the destination is the opposite stance.
    UPROPERTY(BlueprintReadOnly, Category = "Stance") bool bArmed = false;
    UPROPERTY(BlueprintReadOnly, Category = "Stance") double TransitionStart = -1.;
    UPROPERTY() bool bLocomotionIdleContext = false;
};

UCLASS(ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMEWeaponStanceComponent : public UActorComponent, public IAMECombatControls
{
    GENERATED_BODY()

public:
    UAMEWeaponStanceComponent();
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Stance") TObjectPtr<UAMEWeaponStanceData> Stance;
    UPROPERTY(ReplicatedUsing = RefreshPresentation, VisibleInstanceOnly, BlueprintReadOnly, Category = "Stance")
    FAMEWeaponStanceState State;

    float GetToggleDuration() const;
    float GetEquippedRetargetWeight() const;
    float GetUnarmedIdleRetargetWeight() const;
    bool HasLocomotionIdleContext() const;

    UFUNCTION(BlueprintPure, Category = "AME|Stance")
    static bool CanRunWithWeaponsStowed(const AActor* Character);
    virtual void RequestStowForRun() override;
    // Server. Taking a lock draws the weapons and the player releasing it stows them, each once the body is free:
    // a transfer, a swing or a reaction in play finishes first. A lock lost any other way leaves them drawn.
    void SeekArmed(bool bArmed);
    // A guard and a swing both need the weapon fully in hand. A guard also needs the body free of other montages.
    virtual bool AllowsGuard() const override;
    virtual bool AllowsSwing() const override { return State.bArmed && State.TransitionStart < 0.; }
    // Whether a montage on the main graph currently takes the body from the stance's layers.
    bool HasBlockingMontage(const UAnimInstance& Anim, bool bAllowFadingAttack = false) const;

    void BeginToggle(UGameplayAbility* Ability);
    void FinishToggle(UGameplayAbility* Ability, bool bCompleted);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    TWeakObjectPtr<UGameplayAbility> ToggleAbility;
    TWeakObjectPtr<UChildActorComponent> VisualSlot;
    TWeakObjectPtr<USkeletalMeshComponent> GameplayMesh;
    TWeakObjectPtr<USkeletalMeshComponent> VisualMesh;
    TWeakObjectPtr<UClass> InstalledGripClass;
    TWeakObjectPtr<UAnimInstance> MainAnim;
    TWeakObjectPtr<UAnimInstance> ArmsAnim;
    TWeakObjectPtr<UAnimMontage> ArmLayer;
    TWeakObjectPtr<UAnimMontage> NaturalMainMontageFade;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Weapons[2];
    FDelegateHandle BladePoseFinalizedHandle;
    int32 BladeMotionInstanceId = INDEX_NONE;
    FQuat PreviousBladeDeltas[2]{FQuat::Identity, FQuat::Identity};
    FTimerHandle TransferTimers[2];
    double LayerStart = -1.;
    double NextRunStowRequest = 0.;
    bool bLocalLocomotionIdleContext = false;

    UFUNCTION(Server, Reliable)
    void ServerStowForRun();
    void Toggle();
    void StepSeek();
    FTimerHandle SeekTimer;
    bool bSeekArmed = false;

    double ServerTime() const;
    float GetTransferDuration() const;
    void SetVisual(AActor* Child);
    void ReleaseVisual();
    UFUNCTION() void VisualInitialized();
    void AttachWeapon(int32 Side, bool bHand);
    void UpdateBladeMotion();
    void PlayArmLayer(UAnimMontage* Montage, float Position, bool bRecoveringAttack = false);
    void ClearLocomotionIdleContext();
    bool CanBlendThroughAttackFade(const UAnimMontage* Montage) const;
    UFUNCTION() void LocomotionUpdated(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);
    UFUNCTION() void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    UFUNCTION() void VisualEnded(AActor* Child, EEndPlayReason::Type Reason);
    UFUNCTION() void BindAnimation();
    UFUNCTION() void MainMontageStarted(UAnimMontage* Montage);
    UFUNCTION() void MainMontageFading(UAnimMontage* Montage, bool bInterrupted);
    UFUNCTION() void RefreshPresentation();
};
