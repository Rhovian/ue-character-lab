#pragma once

#include "GameFramework/Character.h"
#include "DroneFlightPolicy.h"
#include "DroneCharacter.generated.h"

class UDroneTuning;
class UStateTreeComponent;
class UStaticMeshComponent;
class UCameraComponent;

UENUM(BlueprintType)
enum class EDroneFlightMode : uint8 { Hold, Follow, Reposition, Direct, Blocked };

// Core owns input contexts, possession, cover and GAS. This pawn owns only flight.
// Core forwards commands on the server; StateTree calls the same Request* functions.
UCLASS()
class AME_API ADroneCharacter : public ACharacter
{
    GENERATED_BODY()
public:
    ADroneCharacter();
    virtual void PossessedBy(AController* NewController) override;
    virtual void UnPossessed() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // Trusted server setup seam, not an RPC. Engineer must currently belong to Responsible.
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    bool InitializeFlight(AController* Responsible, APawn* Engineer);
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    bool RequestFollow(AController* Requester);
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Drone")
    bool RequestReposition(AController* Requester, FVector Destination);
    // Autonomous steering is exclusively driven by the Drone StateTree task.
    void AdvanceAutonomy(float DeltaSeconds);
    // Core calls locally on the possessed drone; stock CMC transports predicted movement.
    UFUNCTION(BlueprintCallable, Category="Drone")
    void FlightInput(FVector WorldInput);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UStateTreeComponent> Autonomy;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UStaticMeshComponent> Gun;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Drone")
    TObjectPtr<UCameraComponent> FlightCamera;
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
    bool IsAuthorized(AController* Requester) const;
    void StopFlight(EDroneFlightMode Mode);
    FVector FollowDestination() const;
    const UDroneTuning& Settings() const;
    AME::Drone::ProgressWatch Progress;
};
