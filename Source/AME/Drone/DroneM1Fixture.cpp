#include "DroneM1Fixture.h"

#include "Components/BoxComponent.h"
#include "Core/AMEPlayerControlComponent.h"
#include "DroneCharacter.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogAMEDroneM1, Log, All);

// UE 5.8 AutomationTest.h latent automation operates inside its runner; this opt-in
// operator probe uses Actor ticking for gameplay time/EndPlay cleanup instead of a
// hand-written asynchronous scheduler or polling the editor from a worker.
static FAutoConsoleCommandWithWorldAndArgs DroneM1Command(TEXT("ame.DroneM1"),
    TEXT("PIE authority only: ame.DroneM1 follow|blocked|direct. Stop PIE to abort."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() == NM_Client) return;
        if (Args.Num() != 1 || (Args[0] != TEXT("follow") && Args[0] != TEXT("blocked") && Args[0] != TEXT("direct")))
        {
            UE_LOG(LogAMEDroneM1, Error, TEXT("Specify follow, blocked or direct")); return;
        }
        for (TActorIterator<ADroneM1Fixture> It(World); It; ++It)
        {
            UE_LOG(LogAMEDroneM1, Error, TEXT("Probe already running; stop PIE to abort")); return;
        }
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        auto* Probe = World->SpawnActor<ADroneM1Fixture>(Params);
        if (Probe && !Probe->Start(Args[0])) Probe->Destroy();
    }));

ADroneM1Fixture::ADroneM1Fixture()
{
    PrimaryActorTick.bCanEverTick = true;
    Wall = CreateDefaultSubobject<UBoxComponent>(TEXT("ProbeWall"));
    SetRootComponent(Wall);
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->SetBoxExtent(FVector(30, 300, 300));
}

bool ADroneM1Fixture::Start(const FString& Scenario)
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    Control = PC ? PC->FindComponentByClass<UAMEPlayerControlComponent>() : nullptr;
    if (!Control || IsValid(Control->Drone) || !IsValid(PC->GetPawn()))
    {
        UE_LOG(LogAMEDroneM1, Error, TEXT("Need Core controller, possessed live engineer, no registered drone")); return false;
    }
    auto* Class = LoadClass<ADroneCharacter>(nullptr, TEXT("/Game/AME/Drone/BP_ProjectDrone.BP_ProjectDrone_C"));
    if (!Class) { UE_LOG(LogAMEDroneM1, Error, TEXT("Missing reserved BP_ProjectDrone asset")); return false; }
    const FVector Origin = PC->GetPawn()->GetActorLocation() + FVector(0, 400, 200);
    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
    Drone = GetWorld()->SpawnActor<ADroneCharacter>(Class, Origin, FRotator::ZeroRotator, Params);
    if (!Drone || !Control->RegisterDrone(Drone))
    {
        UE_LOG(LogAMEDroneM1, Error, TEXT("Spawn/RegisterDrone failed (collision, ASC or range)")); return false;
    }
    Case = Scenario;
    Destination = Drone->GetActorLocation() + FVector(500, 0, 0);
    if (Case == TEXT("blocked"))
    {
        SetActorLocation(Drone->GetActorLocation() + FVector(150, 0, 0));
        Wall->SetCollisionResponseToAllChannels(ECR_Block);
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        if (!Drone->RequestReposition(PC, Destination)) return false;
    }
    else if (Case == TEXT("direct")) Control->SubmitDroneCommand(EAMEDroneCommand::Direct);
    UE_LOG(LogAMEDroneM1, Display, TEXT("START %s; enable LogAMEDrone Verbose for samples/hits; timeout %.0fs"),
        *Case, Case == TEXT("blocked") ? 20.f : 60.f);
    return true;
}

void ADroneM1Fixture::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Elapsed += DeltaSeconds;
    if (!IsValid(Drone) || !IsValid(Control)) { Destroy(); return; }
    if (Case == TEXT("blocked") && Stage == 0 && Elapsed >= 8)
    {
        const bool Stopped = Drone->FlightMode == EDroneFlightMode::Blocked && Drone->GetVelocity().IsNearlyZero();
        UE_LOG(LogAMEDroneM1, Display, TEXT("blocked-stop %s t=%.3f mode=%d"),
            Stopped ? TEXT("PASS") : TEXT("FAIL"), Elapsed, static_cast<int32>(Drone->FlightMode));
        Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        const bool Accepted = Drone->RequestReposition(Drone->ResponsibleController, Destination);
        UE_LOG(LogAMEDroneM1, Display, TEXT("explicit-recovery-command %s"), Accepted ? TEXT("PASS") : TEXT("FAIL"));
        Stage = 1;
    }
    if (Elapsed >= (Case == TEXT("blocked") ? 20 : 60))
    {
        if (Case == TEXT("blocked"))
        {
            const bool Arrived = Drone->FlightMode == EDroneFlightMode::Hold
                && FVector::Distance(Drone->GetActorLocation(), Destination) <= 35;
            UE_LOG(LogAMEDroneM1, Display, TEXT("recovery-arrival %s"), Arrived ? TEXT("PASS") : TEXT("FAIL"));
        }
        UE_LOG(LogAMEDroneM1, Display, TEXT("END %s (operator/network checks still required)"), *Case);
        Destroy();
    }
}

void ADroneM1Fixture::EndPlay(const EEndPlayReason::Type Reason)
{
    // Destroying only our transient drone invokes Core's loss recovery, even on abort.
    if (IsValid(Drone)) Drone->Destroy();
    Super::EndPlay(Reason);
}
