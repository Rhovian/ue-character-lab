#pragma once

#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "InputActionValue.h"
#include "AMEPlayerControlComponent.generated.h"

class APawn;
class ACharacter;
class APlayerController;
class UAbilitySystemComponent;
class UGameplayAbility;
class UInputMappingContext;
class UInputAction;
class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;

UENUM(BlueprintType)
enum class EAMEDroneCommand : uint8 { Follow, Reposition, Direct, Return };

// Add to a PC_Sandbox child. GASP retains its existing controller/camera/locomotion path.
UCLASS(ClassGroup="AME", meta=(BlueprintSpawnableComponent))
class AME_API UAMEPlayerControlComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UAMEPlayerControlComponent();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="AME|Drone") bool RegisterDrone(APawn* Pawn);
    UFUNCTION(BlueprintCallable, Category="AME|Drone") void SubmitDroneCommand(EAMEDroneCommand Command);

    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputMappingContext> CombatContext;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputMappingContext> DroneContext;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputMappingContext> CommandContext;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> LightAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> HeavyAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> GuardAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> WeaponStanceAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> LockOnAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> RunAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> KeyboardGaitAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> KeyboardMoveAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> KeyboardWorldSpaceMoveAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> RadialAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> RadialSelectAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightMoveAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightLiftAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightLookAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TSubclassOf<UGameplayAbility> LightAbility;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TSubclassOf<UGameplayAbility> HeavyAbility;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TSubclassOf<UGameplayAbility> WeaponStanceAbility;
    UPROPERTY(BlueprintReadOnly, Category="AME|Drone") TObjectPtr<APawn> Engineer;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="AME|Drone") TObjectPtr<APawn> Drone;
    UPROPERTY(BlueprintReadOnly, Category="AME|Input") bool bRadialOpen = false;
    UPROPERTY(BlueprintReadOnly, Category="AME|Input") EAMEDroneCommand RadialSelection = EAMEDroneCommand::Follow;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
private:
    UFUNCTION(Server, Reliable) void ServerDroneCommand(EAMEDroneCommand Command);
    UFUNCTION(Server, Reliable) void ServerAttack(bool bHeavy);
    UFUNCTION(Server, Reliable) void ServerReleaseAttack();
    UFUNCTION(Server, Reliable) void ServerSetGuardHeld(bool bHeld);
    void RecoverEngineer();
    void RestoreEngineerState();
    void BeginDirect();
    APlayerController* Controller() const;
    bool PairAlive() const;
    void UpdateLocalInput();
    void ClearLocalInput();
    void Light(const FInputActionValue& Value);
    void LightReleased(const FInputActionValue& Value);
    bool bAttackHeld = false;
    void Heavy(const FInputActionValue& Value);
    void GuardStart(const FInputActionValue& Value);
    void GuardEnd(const FInputActionValue& Value);
    bool bGuardInputHeld = false;
    void RequestAttack(bool bHeavy);
    void ToggleWeaponStance(const FInputActionValue& Value);
    void ToggleLockOn(const FInputActionValue& Value);
    void Run(const FInputActionValue& Value);
    void RequestRunStow() const;
    void UpdateKeyboardGait();
    void ReleaseKeyboardGait(APawn* Pawn);
    void KeyboardGaitPressed(const FInputActionValue& Value);
    void KeyboardGaitReleased(const FInputActionValue& Value);
    void KeyboardGaitCanceled(const FInputActionValue& Value);
    UFUNCTION() void ResetKeyboardGaitOnPossession(APawn* OldPawn, APawn* NewPawn);
    double KeyboardShiftDownAt = -1.;
    double KeyboardTapReleasedAt = -1.;
    uint8 LastKeyboardGait = 0;
    bool bKeyboardRunLatched = false;
    bool bKeyboardRunHadMove = false;
    void ActivateCombatAbility(TSubclassOf<UGameplayAbility> Ability);
    void RadialStart(const FInputActionValue& Value);
    void RadialSelect(const FInputActionValue& Value);
    void RadialEnd(const FInputActionValue& Value);
    void RadialCancel(const FInputActionValue& Value);
    void Move(const FInputActionValue& Value);
    void Lift(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);

    TWeakObjectPtr<UEnhancedInputComponent> BoundInput;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
    TArray<uint32> BindingHandles;
    bool bContextsAdded = false;
    bool bLookSuppressed = false;
    bool bFlightContext = false;
    // Tracks saved engineer state/cover, not possession: defeat can clear it while the player stays in the drone.
    bool bCoverApplied = false;
    bool bRecovering = false;
    bool bWasCrouched = false;
    bool bWantedCrouch = false;
    EMovementMode SavedMovementMode = MOVE_Walking;
    uint8 SavedCustomMode = 0;
};
