#include "DroneCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StateTreeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DroneTuning.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"

ADroneCharacter::ADroneCharacter()
{
    bReplicates = true;
    SetReplicateMovement(true);
    GetCapsuleComponent()->InitCapsuleSize(25, 25);
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Gun = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Gun"));
    Gun->SetupAttachment(GetMesh());
    Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FlightCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FlightCamera"));
    FlightCamera->SetupAttachment(GetCapsuleComponent());
    FlightCamera->SetRelativeLocation(FVector(-250, 0, 100));
    FlightCamera->bUsePawnControlRotation = true;
    Autonomy = CreateDefaultSubobject<UStateTreeComponent>(TEXT("Autonomy"));
    Autonomy->SetStartLogicAutomatically(false);
    auto* Movement = GetCharacterMovement();
    Movement->DefaultLandMovementMode = MOVE_Flying;
    Movement->DefaultWaterMovementMode = MOVE_Flying;
    Movement->GravityScale = 0;
    Movement->bRunPhysicsWithNoController = true;
    Movement->bOrientRotationToMovement = true;
    Movement->RotationRate = FRotator(0, 180, 0);
    Movement->BrakingFrictionFactor = 0;
    bUseControllerRotationYaw = false;
}

const UDroneTuning& ADroneCharacter::Settings() const
{
    return Tuning ? *Tuning : *GetDefault<UDroneTuning>();
}

void ADroneCharacter::BeginPlay()
{
    Super::BeginPlay();
    auto* Movement = GetCharacterMovement();
    Movement->MaxFlySpeed = FMath::Max(1.f, Settings().Speed);
    Movement->MaxAcceleration = FMath::Max(1.f, Settings().Acceleration);
    Movement->BrakingDecelerationFlying = FMath::Max(1.f, Settings().Braking);
    Movement->SetMovementMode(MOVE_Flying);
    if (HasAuthority()) Autonomy->StartLogic();
    else Autonomy->SetComponentTickEnabled(false);
}

bool ADroneCharacter::InitializeFlight(AController* Responsible, APawn* Engineer)
{
    if (!HasAuthority() || ResponsibleController || !IsValid(Responsible) || !IsValid(Engineer)
        || Engineer == this || Responsible->GetPawn() != Engineer) return false;
    ResponsibleController = Responsible;
    EngineerPawn = Engineer;
    SetOwner(Responsible);
    return RequestFollow(Responsible);
}

bool ADroneCharacter::IsAuthorized(AController* Requester) const
{
    return IsValid(Requester) && Requester == ResponsibleController && IsValid(EngineerPawn)
        && (Requester->GetPawn() == EngineerPawn || Requester->GetPawn() == this);
}

FVector ADroneCharacter::FollowDestination() const
{
    // Yaw only: engineer aim pitch must not swing the follow offset into the ground.
    return EngineerPawn->GetActorLocation()
        + FRotator(0, EngineerPawn->GetActorRotation().Yaw, 0).RotateVector(Settings().FollowOffset);
}

bool ADroneCharacter::RequestFollow(AController* Requester)
{
    if (!AME::Drone::AcceptCommand(HasAuthority(), IsAuthorized(Requester),
        FlightMode == EDroneFlightMode::Direct, 0, Settings().CommandRange)) return false;
    CommandDestination = FollowDestination();
    FlightMode = EDroneFlightMode::Follow;
    Progress.Reset(FVector::Distance(GetActorLocation(), CommandDestination));
    return true;
}

bool ADroneCharacter::RequestReposition(AController* Requester, FVector Destination)
{
    if (Destination.ContainsNaN() || !AME::Drone::AcceptCommand(HasAuthority(), IsAuthorized(Requester),
        FlightMode == EDroneFlightMode::Direct, FVector::Distance(GetActorLocation(), Destination),
        Settings().CommandRange)) return false;
    StopFlight(EDroneFlightMode::Reposition);
    CommandDestination = Destination;
    Progress.Reset(FVector::Distance(GetActorLocation(), Destination));
    return true;
}

void ADroneCharacter::StopFlight(EDroneFlightMode Mode)
{
    FlightMode = Mode;
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
}

void ADroneCharacter::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    if (NewController == ResponsibleController && IsValid(EngineerPawn))
    {
        StopFlight(EDroneFlightMode::Direct);
        GetCharacterMovement()->MaxFlySpeed = FMath::Max(1.f, Settings().Speed);
    }
}

void ADroneCharacter::UnPossessed()
{
    Super::UnPossessed();
    if (!HasAuthority()) return;
    StopFlight(EDroneFlightMode::Hold);
    // Core may possess the engineer after UnPossessed returns; resume through its next RequestFollow.
}

void ADroneCharacter::FlightInput(FVector WorldInput)
{
    if (!IsLocallyControlled() || FlightMode != EDroneFlightMode::Direct
        || !IsAuthorized(GetController()) || WorldInput.ContainsNaN()) return;
    // UE 5.8 CharacterMovementComponent.cpp: ControlledCharacterMove /
    // ReplicateMoveToServer already predict, transport and correct movement.
    AddMovementInput(WorldInput.GetClampedToMaxSize(1), 1, true);
}

void ADroneCharacter::AdvanceAutonomy(float DeltaSeconds)
{
    if (!HasAuthority() || (FlightMode != EDroneFlightMode::Follow
        && FlightMode != EDroneFlightMode::Reposition)) return;
    if (!IsAuthorized(ResponsibleController)) { StopFlight(EDroneFlightMode::Hold); return; }
    if (FlightMode == EDroneFlightMode::Follow) CommandDestination = FollowDestination();
    const FVector Delta = CommandDestination - GetActorLocation();
    const float Distance = Delta.Size();
    if (!FMath::IsFinite(Distance) || Distance > Settings().CommandRange)
    {
        StopFlight(EDroneFlightMode::Blocked);
        return;
    }
    if (Distance <= Settings().Tolerance)
    {
        StopFlight(FlightMode);
        Progress.Reset(Distance);
        if (FlightMode == EDroneFlightMode::Reposition) FlightMode = EDroneFlightMode::Hold;
        return;
    }
    if (Progress.Update(Distance, DeltaSeconds, Settings().ProgressCentimeters, Settings().BlockedSeconds))
    {
        StopFlight(EDroneFlightMode::Blocked);
        return; // Explicit command required to retry. No teleport or unbounded avoidance.
    }
    auto* Movement = GetCharacterMovement();
    Movement->MaxFlySpeed = AME::Drone::ApproachSpeed(Distance, Settings().Tolerance,
        FMath::Max(1.f, Settings().Braking), FMath::Max(1.f, Settings().Speed));
    AddMovementInput(Delta.GetSafeNormal(), 1, true);
}

void ADroneCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ADroneCharacter, FlightMode);
    DOREPLIFETIME(ADroneCharacter, CommandDestination);
    DOREPLIFETIME(ADroneCharacter, EngineerPawn);
    DOREPLIFETIME(ADroneCharacter, ResponsibleController);
}
