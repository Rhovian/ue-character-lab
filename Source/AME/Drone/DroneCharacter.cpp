#include "DroneCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StateTreeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DroneTuning.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "GameFramework/SpringArmComponent.h"

DEFINE_LOG_CATEGORY(LogAMEDrone);


ADroneCharacter::ADroneCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    AbilitySystem = CreateDefaultSubobject<UAMEAbilitySystemComponent>(TEXT("AbilitySystem"));
    bReplicates = true;
    SetReplicateMovement(true);
    GetCapsuleComponent()->InitCapsuleSize(25, 25);
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Gun = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Gun"));
    Gun->SetupAttachment(GetMesh());
    Gun->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetCapsuleComponent()->OnComponentHit.AddDynamic(this, &ADroneCharacter::ReportFlightHit);
    CameraArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraArm"));
    CameraArm->SetupAttachment(GetCapsuleComponent());
    CameraArm->bUsePawnControlRotation = true;
    CameraArm->SetUsingAbsoluteRotation(true);
    CameraArm->TargetArmLength = 250;
    CameraArm->SocketOffset = FVector(0, 0, 100);
    CameraArm->bDoCollisionTest = true;
    FlightCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FlightCamera"));
    FlightCamera->SetupAttachment(CameraArm, USpringArmComponent::SocketName);
    FlightCamera->bUsePawnControlRotation = false;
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

UAbilitySystemComponent* ADroneCharacter::GetAbilitySystemComponent() const
{
    return AbilitySystem;
}

float ADroneCharacter::GetCommandRange() const
{
    return Settings().CommandRange;
}

bool ADroneCharacter::CanFly(APawn* Engineer, AME::Drone::FlightControl Control) const
{
    auto* EngineerAbilitySystem = IsValid(Engineer)
        ? UAMEAbilitySystemComponent::Find(Engineer) : nullptr;
    AME::Drone::FlightEligibility Eligibility;
    Eligibility.DroneCanAct = IsValid(AbilitySystem) && AbilitySystem->CanAct();
    Eligibility.EngineerCanAct = IsValid(EngineerAbilitySystem) && EngineerAbilitySystem->CanAct();
    return Eligibility.Allows(Control);
}

void ADroneCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    TelemetryElapsed += DeltaSeconds;
    if (TelemetryElapsed >= 0.1f)
    {
        TelemetryElapsed = FMath::Fmod(TelemetryElapsed, 0.1f);
        UE_LOG(LogAMEDrone, Verbose, TEXT("sample actor=%s authority=%d mode=%d location=%s target=%s distance=%.2f speed=%.2f stalled=%.3f"),
            *GetName(), HasAuthority(), static_cast<int32>(FlightMode), *GetActorLocation().ToString(),
            *CommandDestination.ToString(), FVector::Distance(GetActorLocation(), CommandDestination),
            GetVelocity().Size(), Progress.Stalled);
    }
    if (HasAuthority() && (!CanFly(EngineerPawn, FlightMode == EDroneFlightMode::Direct
        ? AME::Drone::FlightControl::Direct : AME::Drone::FlightControl::Autonomous)
        || (GetController() && GetController() != ResponsibleController)))
    {
        // Do not just gate input: prior velocity and incoming CMC moves must stop too.
        // CMC MOVE_None performs no movement (UE 5.8 CharacterMovementComponent.cpp,
        // PerformMovement). Core owns possession/engineer recovery, including defeat.
        StopFlight(EDroneFlightMode::Hold);
        GetCharacterMovement()->DisableMovement();
    }
}

bool ADroneCharacter::InitializeFlight(AController* Responsible, APawn* Engineer)
{
    if (!HasAuthority() || ResponsibleController || !IsValid(Responsible) || !IsValid(Engineer)
        || Engineer == this || Responsible->GetPawn() != Engineer) return false;
    if (!CanFly(Engineer, AME::Drone::FlightControl::Autonomous)) return false;
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(),
        FollowDestination(Engineer)), Settings().CommandRange)) return false;
    ResponsibleController = Responsible;
    EngineerPawn = Engineer;
    SetOwner(Responsible);
    if (RequestFollow(Responsible)) return true;
    ResponsibleController = nullptr;
    EngineerPawn = nullptr;
    SetOwner(nullptr);
    return false;
}

bool ADroneCharacter::IsAuthorized(AController* Requester) const
{
    return CanFly(EngineerPawn, FlightMode == EDroneFlightMode::Direct
        ? AME::Drone::FlightControl::Direct : AME::Drone::FlightControl::Autonomous) && IsValid(Requester) && Requester == ResponsibleController
        && (Requester->GetPawn() == EngineerPawn || Requester->GetPawn() == this);
}

FVector ADroneCharacter::FollowDestination(APawn* Engineer) const
{
    const auto Target = AME::Drone::FollowTarget(PointOf(Engineer->GetActorLocation()),
        Engineer->GetActorRotation().Yaw, PointOf(Settings().FollowOffset));
    return FVector(Target.X, Target.Y, Target.Z);
}

bool ADroneCharacter::RequestFollow(AController* Requester)
{
    if (!HasAuthority() || !IsAuthorized(Requester) || GetController()
        || FlightMode == EDroneFlightMode::Direct) return false;
    const FVector Target = FollowDestination(EngineerPawn);
    if (!AME::Drone::InRange(FVector::Distance(GetActorLocation(), Target), Settings().CommandRange)) return false;
    // Follow accepts a continuous intent, even if its current point is off-mesh.
    // Retain waiting state on a retry so an unchanged failure does not spam logs.
    if (FlightMode != EDroneFlightMode::FollowWaiting) FlightMode = EDroneFlightMode::Follow;
    if (!PlanGroundRoute(EngineerPawn, Target)) return true;
    GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    FlightMode = EDroneFlightMode::Follow;
    Progress.Reset(PointOf(GetActorLocation()), PointOf(CommandDestination));
    return true;
}

bool ADroneCharacter::RequestReposition(AController* Requester, FVector Destination)
{
    if (!HasAuthority() || !IsAuthorized(Requester) || GetController()
        || FlightMode == EDroneFlightMode::Direct || !AME::Drone::InRange(
            FVector::Distance(GetActorLocation(), Destination), Settings().CommandRange)) return false;
    // A one-shot command replaces Follow intent before querying: failure is terminal.
    StopFlight(EDroneFlightMode::Reposition);
    if (!PlanGroundRoute(EngineerPawn, Destination)) return false;
    GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    Progress.Reset(PointOf(GetActorLocation()), PointOf(Destination));
    return true;
}

void ADroneCharacter::StopFlight(EDroneFlightMode Mode)
{
    FlightMode = Mode;
    // Core HUD queries current context, not historical failure. FailRoute sets a
    // fresh reason after stopping; possession, unpossession and ordinary holds clear it.
    RouteFailure = EDroneRouteFailure::None;
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
}

void ADroneCharacter::PossessedBy(AController* NewController)
{
    Super::PossessedBy(NewController);
    if (!HasAuthority()) return;
    // Operator ruling: refuse new Direct entry after engineer defeat. Core must
    // reject before Possess/cover changes; an already controlled drone is retained.
    // Explicit entry intent is independent of the mode about to be overwritten.
    const bool Eligible = NewController == ResponsibleController
        && CanFly(EngineerPawn, AME::Drone::FlightControl::DirectEntry);
    StopFlight(EDroneFlightMode::Hold); // Any possession suspends autonomous steering.
    if (Eligible)
    {
        GetCharacterMovement()->SetMovementMode(MOVE_Flying);
        StopFlight(EDroneFlightMode::Direct);
        GetCharacterMovement()->MaxFlySpeed = FMath::Max(1.f, Settings().Speed);
    }
}

void ADroneCharacter::UnPossessed()
{
    Super::UnPossessed();
    if (!HasAuthority()) return;
    StopFlight(EDroneFlightMode::Hold);
    SetOwner(IsValid(ResponsibleController) ? ResponsibleController.Get() : nullptr);
    // Core may possess the engineer after UnPossessed returns; resume through its next RequestFollow.
}

void ADroneCharacter::FlightInput(FVector WorldInput)
{
    // Local possession is sufficient for prediction. The engineer may be irrelevant
    // to this connection; only the server can require its ASC and authoritative mode.
    if (!IsLocallyControlled() || !GetController() || !GetController()->IsPlayerController()
        || WorldInput.ContainsNaN()) return;
    if (HasAuthority() && (FlightMode != EDroneFlightMode::Direct || !IsAuthorized(GetController()))) return;
    // UE 5.8 CharacterMovementComponent.cpp: ControlledCharacterMove /
    // ReplicateMoveToServer already predict, transport and correct movement.
    AddMovementInput(WorldInput.GetClampedToMaxSize(1), 1, true);
}

void ADroneCharacter::ReportFlightHit(UPrimitiveComponent*, AActor* OtherActor,
    UPrimitiveComponent*, FVector, const FHitResult& Hit)
{
    UE_LOG(LogAMEDrone, Verbose, TEXT("hit actor=%s other=%s location=%s"),
        *GetName(), *GetNameSafe(OtherActor), *Hit.ImpactPoint.ToString());
}

void ADroneCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ADroneCharacter, FlightMode);
    DOREPLIFETIME(ADroneCharacter, RouteFailure);
    DOREPLIFETIME(ADroneCharacter, CommandDestination);
    DOREPLIFETIME(ADroneCharacter, NavigationDestination);
    DOREPLIFETIME(ADroneCharacter, EngineerPawn);
    DOREPLIFETIME(ADroneCharacter, ResponsibleController);
}
