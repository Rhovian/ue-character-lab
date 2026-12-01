#include "AMEPlayerControlComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEDroneControl.h"
#include "AMEGameplayTags.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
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
        || EngineerASC->TeamId != DroneASC->TeamId || !Bridge->InitializeFlight(PC, Current)) return false;
    Engineer = Current;
    Drone = Pawn;
    Engineer->OnDestroyed.AddUniqueDynamic(this, &UAMEPlayerControlComponent::PawnLost);
    Drone->OnDestroyed.AddUniqueDynamic(this, &UAMEPlayerControlComponent::PawnLost);
    EngineerASC->OnDefeated.AddUniqueDynamic(this, &UAMEPlayerControlComponent::PawnLost);
    DroneASC->OnDefeated.AddUniqueDynamic(this, &UAMEPlayerControlComponent::PawnLost);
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
        if (!FMath::IsFinite(RepositionRange) || RepositionRange <= 0) return;
        FVector Origin;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Origin, Rotation);
        if (Origin.ContainsNaN() || Rotation.ContainsNaN()) return;
        const FVector End = Origin + Rotation.Vector() * RepositionRange;
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(AMEDroneReposition), false, Engineer);
        Query.AddIgnoredActor(Drone);
        GetWorld()->LineTraceSingleByChannel(Hit, Origin, End, ECC_Visibility, Query);
        // Destination comes from the server view. A20 rechecks finiteness and distance from drone.
        Bridge->RequestReposition(PC, Hit.bBlockingHit ? Hit.ImpactPoint : End);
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
    {
        TGuardValue<bool> HandoffGuard(bHandoffInProgress, true);
        Movement->StopMovementImmediately();
        Character->Crouch();
        // Character::Crouch sets intent; CMC::Crouch performs the capsule test now, before we hold movement.
        Movement->Crouch(false);
        Movement->DisableMovement();
        UAMEAbilitySystemComponent::Find(Engineer)->AddLooseGameplayTag(AMETags::Cover, 1,
            EGameplayTagReplicationState::TagAndCountToAll);
        if (!bRecoveryRequested && PairAlive()) PC->Possess(Drone);
    }
    if (bRecoveryRequested || PC->GetPawn() != Drone || !PairAlive()) RecoverEngineer();
}

void UAMEPlayerControlComponent::RecoverEngineer()
{
    APlayerController* PC = Controller();
    if (!PC || !PC->HasAuthority() || !bCoverApplied || bRecovering) return;
    // Defer loss callbacks until Possess finishes changing its pawn; then consume recovery once.
    if (bHandoffInProgress) { bRecoveryRequested = true; return; }
    bRecoveryRequested = false;
    TGuardValue<bool> RecoveryGuard(bRecovering, true);
    bCoverApplied = false;
    auto* ASC = UAMEAbilitySystemComponent::Find(Engineer);
    const bool EngineerAlive = ASC && !ASC->IsDefeated();
    if (PC->GetPawn() == Drone) PC->UnPossess();
    if (EngineerAlive && (!Engineer->GetController() || Engineer->GetController() == PC))
        PC->Possess(Engineer);
    if (auto* Character = Cast<ACharacter>(Engineer); IsValid(Character))
    {
        auto* Movement = Character->GetCharacterMovement();
        Movement->StopMovementImmediately();
        Movement->SetMovementMode(SavedMovementMode, SavedCustomMode);
        if (bWasCrouched) Movement->Crouch(false);
        else Movement->UnCrouch(false);
        Movement->bWantsToCrouch = bWantedCrouch;
    }
    if (ASC && ASC->IsDefeated() && PC->GetPawn() == Engineer) PC->UnPossess();
    if (ASC) ASC->RemoveLooseGameplayTag(AMETags::Cover, 1, EGameplayTagReplicationState::TagAndCountToAll);
    if (PairAlive() && PC->GetPawn() == Engineer)
        if (auto* Bridge = Cast<IAMEDroneControl>(Drone)) Bridge->RequestFollow(PC);
}

void UAMEPlayerControlComponent::PawnLost(AActor* Actor)
{
    RecoverEngineer();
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
    RecoverEngineer();
    for (APawn* Pawn : { Engineer.Get(), Drone.Get() })
    {
        if (!IsValid(Pawn)) continue;
        Pawn->OnDestroyed.RemoveDynamic(this, &UAMEPlayerControlComponent::PawnLost);
        if (auto* ASC = UAMEAbilitySystemComponent::Find(Pawn))
            ASC->OnDefeated.RemoveDynamic(this, &UAMEPlayerControlComponent::PawnLost);
    }
    ClearLocalInput();
    Super::EndPlay(Reason);
}

void UAMEPlayerControlComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMEPlayerControlComponent, Engineer);
    DOREPLIFETIME(UAMEPlayerControlComponent, Drone);
}
