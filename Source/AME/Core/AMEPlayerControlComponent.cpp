#include "AMEPlayerControlComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEDroneControl.h"
#include "AMEGameplayTags.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

UAMEPlayerControlComponent::UAMEPlayerControlComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick = true;
}

APlayerController* UAMEPlayerControlComponent::Controller() const
{
    return Cast<APlayerController>(GetOwner());
}

void UAMEPlayerControlComponent::BeginPlay()
{
    Super::BeginPlay();
    if (auto* PC = Controller())
        PC->OnPossessedPawnChanged.AddDynamic(this, &ThisClass::ResetKeyboardGaitOnPossession);
    UpdateLocalInput();
}

bool UAMEPlayerControlComponent::PairAlive() const
{
    const auto* EngineerASC = UAMEAbilitySystemComponent::Find(Engineer);
    const auto* DroneASC = UAMEAbilitySystemComponent::Find(Drone);
    return EngineerASC && DroneASC && EngineerASC->CanAct() && DroneASC->CanAct();
}

bool UAMEPlayerControlComponent::RegisterDrone(APawn* Pawn)
{
    APlayerController* PC = Controller();
    APawn* Current = PC ? PC->GetPawn() : nullptr;
    auto* Bridge = Cast<IAMEDroneControl>(Pawn);
    auto* EngineerASC = UAMEAbilitySystemComponent::Find(Current);
    auto* DroneASC = UAMEAbilitySystemComponent::Find(Pawn);
    if (!PC || !PC->HasAuthority() || IsValid(Drone) || !Cast<ACharacter>(Current) || Current == Pawn
        || !Bridge || !EngineerASC || !DroneASC || !EngineerASC->CanAct() || !DroneASC->CanAct()
        || EngineerASC->TeamId != DroneASC->TeamId) return false;
    if (!Bridge->InitializeFlight(PC, Current)) return false;
    Engineer = Current;
    Drone = Pawn;
    return true;
}

void UAMEPlayerControlComponent::SubmitDroneCommand(EAMEDroneCommand Command)
{
    if (Controller() && (Controller()->IsLocalController() || Controller()->HasAuthority()))
        ServerDroneCommand(Command);
}

void UAMEPlayerControlComponent::ServerDroneCommand_Implementation(EAMEDroneCommand Command)
{
    APlayerController* PC = Controller();
    if (!PC || !PC->HasAuthority()) return;
    if (Command == EAMEDroneCommand::Return) { RecoverEngineer(); return; }
    if (!PairAlive() || PC->GetPawn() != Engineer || bCoverApplied) return;
    auto* Bridge = Cast<IAMEDroneControl>(Drone);
    if (!Bridge) return;
    switch (Command)
    {
    case EAMEDroneCommand::Follow:
        Bridge->RequestFollow(PC);
        break;
    case EAMEDroneCommand::Reposition:
    {
        const float Range = Bridge->GetCommandRange();
        if (!FMath::IsFinite(Range) || Range <= 0) return;
        FVector Origin;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Origin, Rotation);
        if (Origin.ContainsNaN() || Rotation.ContainsNaN()) return;
        const FVector DroneOrigin = Drone->GetActorLocation();
        if (DroneOrigin.ContainsNaN()) return;
        const FVector End = Origin + Rotation.Vector() * (FVector::Distance(Origin, DroneOrigin) + Range);
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(AMEDroneReposition), false, Engineer);
        Query.AddIgnoredActor(Drone);
        GetWorld()->LineTraceSingleByChannel(Hit, Origin, End, ECC_Visibility, Query);
        const FVector Candidate = Hit.bBlockingHit ? Hit.ImpactPoint : End;
        // UE 5.8 Math/Vector.h GetClampedToMaxSize performs the sphere projection.
        // Leave 1 cm inside the drone's bound to avoid roundoff rejecting a projected boundary point.
        const FVector Destination = DroneOrigin + (Candidate - DroneOrigin).GetClampedToMaxSize(
            FMath::Max(0.f, Range - 1.f));
        Bridge->RequestReposition(PC, Destination);
        break;
    }
    case EAMEDroneCommand::Direct: BeginDirect(); break;
    default: break;
    }
}

void UAMEPlayerControlComponent::BeginDirect()
{
    APlayerController* PC = Controller();
    auto* Character = Cast<ACharacter>(Engineer);
    if (!PC || !PC->HasAuthority() || !PairAlive() || PC->GetPawn() != Engineer
        || !Character || bCoverApplied || Drone->GetController()) return;
    auto* Movement = Character->GetCharacterMovement();
    bWasCrouched = Character->bIsCrouched;
    bWantedCrouch = Movement->bWantsToCrouch;
    SavedMovementMode = Movement->MovementMode;
    SavedCustomMode = Movement->CustomMovementMode;
    bCoverApplied = true;
    Movement->StopMovementImmediately();
    Character->Crouch();
    // Character::Crouch sets intent; CMC::Crouch performs the capsule test now, before we hold movement.
    Movement->Crouch(false);
    Movement->DisableMovement();
    UAMEAbilitySystemComponent::Find(Engineer)->AddLooseGameplayTag(AMETags::Cover, 1,
        EGameplayTagReplicationState::TagAndCountToAll);
    if (PairAlive()) PC->Possess(Drone);
    if (PC->GetPawn() != Drone || !PairAlive()) RecoverEngineer();
}

void UAMEPlayerControlComponent::RecoverEngineer()
{
    APlayerController* PC = Controller();
    if (!PC || !PC->HasAuthority() || !bCoverApplied || bRecovering) return;
    TGuardValue<bool> RecoveryGuard(bRecovering, true);
    auto* ASC = UAMEAbilitySystemComponent::Find(Engineer);
    const bool EngineerDefeated = ASC && ASC->IsDefeated();
    const bool EngineerAlive = ASC && !EngineerDefeated;
    const auto* DroneASC = UAMEAbilitySystemComponent::Find(Drone);
    const bool DroneCanAct = DroneASC && DroneASC->CanAct();
    const bool ControlsDrone = IsValid(Drone) && PC->GetPawn() == Drone;
    if (AME::Core::KeepDroneControlAfterDefeat(EngineerDefeated, DroneCanAct, ControlsDrone))
    {
        RestoreEngineerState();
        return; // No hand-back to the defeated engineer; keep direct drone possession.
    }
    if (PC->GetPawn() == Drone) PC->UnPossess();
    if (EngineerAlive && (!Engineer->GetController() || Engineer->GetController() == PC))
        PC->Possess(Engineer);
    RestoreEngineerState();
    if (ASC && ASC->IsDefeated() && PC->GetPawn() == Engineer) PC->UnPossess();
    if (PairAlive() && PC->GetPawn() == Engineer)
        if (auto* Bridge = Cast<IAMEDroneControl>(Drone)) Bridge->RequestFollow(PC);
}

void UAMEPlayerControlComponent::RestoreEngineerState()
{
    if (!GetOwner()->HasAuthority() || !bCoverApplied) return;
    bCoverApplied = false;
    if (auto* Character = Cast<ACharacter>(Engineer); IsValid(Character))
    {
        auto* Movement = Character->GetCharacterMovement();
        Movement->StopMovementImmediately();
        Movement->SetMovementMode(SavedMovementMode, SavedCustomMode);
        if (bWasCrouched) Movement->Crouch(false);
        else Movement->UnCrouch(false);
        Movement->bWantsToCrouch = bWantedCrouch;
    }
    if (auto* ASC = UAMEAbilitySystemComponent::Find(Engineer))
        ASC->RemoveLooseGameplayTag(AMETags::Cover, 1, EGameplayTagReplicationState::TagAndCountToAll);
}

void UAMEPlayerControlComponent::TickComponent(float DeltaTime, ELevelTick TickType,
    FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    APlayerController* PC = Controller();
    if (!PC) return;
    if (PC->HasAuthority() && bCoverApplied && (!PairAlive() || PC->GetPawn() != Drone)) RecoverEngineer();
    if (PC->IsLocalController()) UpdateLocalInput();
}

void UAMEPlayerControlComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* PC = Controller())
        PC->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::ResetKeyboardGaitOnPossession);
    // Teardown restores state without starting a new possession or autonomy command.
    RestoreEngineerState();
    ClearLocalInput();
    Super::EndPlay(Reason);
}

void UAMEPlayerControlComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UAMEPlayerControlComponent, Drone, COND_OwnerOnly);
}
