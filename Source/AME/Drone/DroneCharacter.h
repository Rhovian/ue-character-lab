#pragma once

#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "Core/AMEDroneControl.h"
#include "DroneFlightPolicy.h"
#include "DroneCharacter.generated.h"

class UAMEAbilitySystemComponent;
class UDroneTuning;
class UStateTreeComponent;
class UStaticMeshComponent;
class UCameraComponent;
class USpringArmComponent;

UENUM(BlueprintType)
enum class EDroneFlightMode : uint8 { Hold, Follow, Reposition, Direct, Blocked };

// Core owns input contexts, possession, cover and GAS. This pawn owns only flight.
// Core forwards commands on the server; StateTree calls the same Request* functions.
UCLASS()
class AME_API ADroneCharacter : public ACharacter, public IAbilitySystemInterface, public IAMEDroneControl
{
    GENERATED_BODY()
public:
    ADroneCharacter();
    virtual void Tick(float DeltaSeconds) override;
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    virtual float GetCommandRange() const override;
    virtual void PossessedBy(AController* NewController) override;
    virtual void UnPossessed() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // Trusted server setup seam, not an RPC. Engineer must currently belong to Responsible.
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    virtual bool InitializeFlight(AController* Responsible, APawn* Engineer) override;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    virtual bool RequestFollow(AController* Requester) override;
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    virtual bool RequestReposition(AController* Requester, FVector Destination) override;
    // Autonomous steering is exclusively driven by the Drone StateTree task.
    void AdvanceAutonomy(float DeltaSeconds);
    // Core calls locally on the possessed drone; stock CMC transports predicted movement.
    UFUNCTION(BlueprintCallable, Category="Drone")
    virtual void FlightInput(FVector WorldInput) override;

    // Exactly one shared Core ASC; it owns attributes and actor-info lifecycle.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UAMEAbilitySystemComponent> AbilitySystem;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UStateTreeComponent> Autonomy;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UStaticMeshComponent> Gun;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UCameraComponent> FlightCamera;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<USpringArmComponent> CameraArm;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UDroneTuning> Tuning;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Drone")
    EDroneFlightMode FlightMode = EDroneFlightMode::Hold;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Drone")
    FVector CommandDestination = FVector::ZeroVector;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Drone")
    TObjectPtr<APawn> EngineerPawn;
    UPROPERTY(Replicated, BlueprintReadOnly, Category="Drone")
    TObjectPtr<AController> ResponsibleController;

private:
    virtual void BeginPlay() override;
    bool CanFly(APawn* Engineer) const;
    bool IsAuthorized(AController* Requester) const;
    void StopFlight(EDroneFlightMode Mode);
    FVector FollowDestination(APawn* Engineer) const;
    UFUNCTION()
    void ReportFlightHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
        UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);
    float TelemetryElapsed = 0;
    const UDroneTuning& Settings() const;
    AME::Drone::AutonomyPolicy Progress;
};
