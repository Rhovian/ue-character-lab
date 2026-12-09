#pragma once

#include "Components/ActorComponent.h"
#include "../Core/AMECombatControls.h"
#include "AMECombatLockOnComponent.generated.h"

class AController;
class ACharacter;
class APawn;
class APlayerController;
class UCharacterMovementComponent;

UCLASS(ClassGroup="AME", meta=(BlueprintSpawnableComponent))
class AME_API UAMECombatLockOnComponent : public UActorComponent, public IAMECombatControls
{
    GENERATED_BODY()

public:
    UAMECombatLockOnComponent();

    virtual void ToggleLockOn() override;
    virtual void ClearLockOn() override;
    virtual AActor* GetLockedTarget() const override;
    AActor* GetLiveLockedTarget() const;

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;

private:
    UPROPERTY(EditDefaultsOnly, Category="AME|Combat|Lock On", meta=(ClampMin="100", ClampMax="5000", Units="cm"))
    float AcquisitionRange = 1500.f;

    // The effective retention range is at least the acquisition range.
    UPROPERTY(EditDefaultsOnly, Category="AME|Combat|Lock On", meta=(ClampMin="100", ClampMax="5000", Units="cm"))
    float RetentionRange = 1800.f;

    UPROPERTY(EditDefaultsOnly, Category="AME|Combat|Lock On", meta=(ClampMin="1", ClampMax="30"))
    float CameraFollowSpeed = 12.f;

    UPROPERTY(EditDefaultsOnly, Category="AME|Combat|Lock On", meta=(ClampMin="-30", ClampMax="20", Units="deg"))
    float CameraPitchOffset = -10.f;

    UPROPERTY(ReplicatedUsing=OnRep_LockedTarget)
    TObjectPtr<APawn> LockedTarget;

    TWeakObjectPtr<APlayerController> TrackingController;
    TWeakObjectPtr<UCharacterMovementComponent> TurningMovement;
    bool bSavedOrientToMovement = false;
    bool bSavedControllerDesiredRotation = false;
    float BodyYaw = 0.f;

    UFUNCTION(Server, Reliable)
    void ServerToggleLockOn(APawn* Candidate);

    UFUNCTION()
    void OnRep_LockedTarget();

    UFUNCTION()
    void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    UFUNCTION()
    void TurnLockedBody(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);
    FTransform ConvertLockedRootMotion(const FTransform& Motion, UCharacterMovementComponent* Movement, float DeltaSeconds);

    void SetLockedTarget(APawn* Target);
    void StopTrackingView();
    void RestoreMovementRotation();
};
