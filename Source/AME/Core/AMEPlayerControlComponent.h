#pragma once

#include "Components/ActorComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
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
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> RadialAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> RadialSelectAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightMoveAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightLiftAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TObjectPtr<UInputAction> FlightLookAction;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TSubclassOf<UGameplayAbility> LightAbility;
    UPROPERTY(EditDefaultsOnly, Category="AME|Input") TSubclassOf<UGameplayAbility> HeavyAbility;
    UPROPERTY(EditDefaultsOnly, Category="AME|Drone", meta=(ClampMin="1")) float RepositionRange = 3000;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="AME|Drone") TObjectPtr<APawn> Engineer;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="AME|Drone") TObjectPtr<APawn> Drone;
    UPROPERTY(BlueprintReadOnly, Category="AME|Input") bool bRadialOpen = false;
    UPROPERTY(BlueprintReadOnly, Category="AME|Input") EAMEDroneCommand RadialSelection = EAMEDroneCommand::Follow;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
private:
    UFUNCTION(Server, Reliable) void ServerDroneCommand(EAMEDroneCommand Command);
    UFUNCTION() void PawnLost(AActor* Actor);
    void RecoverEngineer();
    void BeginDirect();
    APlayerController* Controller() const;
    bool PairAlive() const;
    void UpdateLocalInput();
    void ClearLocalInput();
    void Light(const FInputActionValue& Value);
    void Heavy(const FInputActionValue& Value);
    void Attack(TSubclassOf<UGameplayAbility> Ability);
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
    bool bCoverApplied = false;
    bool bRecovering = false;
    bool bHandoffInProgress = false;
    bool bRecoveryRequested = false;
    bool bWasCrouched = false;
    bool bWantedCrouch = false;
    EMovementMode SavedMovementMode = MOVE_Walking;
    uint8 SavedCustomMode = 0;
};
