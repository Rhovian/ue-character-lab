#include "DroneCharacter.h"

#if !UE_BUILD_SHIPPING
#include "Components/BoxComponent.h"
#include "../Core/AMEPlayerControlComponent.h"
#include "DroneTuning.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

namespace
{
class FDroneRouteFixture;
TSharedPtr<FDroneRouteFixture> ActiveProbe;

// TimerManager owns the gameplay clock; AddSP delegates use UE's weak shared-pointer
// lifetime binding. No reflected test actor or console entry compiles into Shipping.
class FDroneRouteFixture : public TSharedFromThis<FDroneRouteFixture>
{
public:
    bool Start(UWorld* InWorld, const FString& InCase)
    {
        World = InWorld;
        Case = InCase;
        auto* PC = InWorld->GetFirstPlayerController();
        Control = PC ? PC->FindComponentByClass<UAMEPlayerControlComponent>() : nullptr;
        if (!Control.IsValid() || IsValid(Control->Drone) || !IsValid(PC->GetPawn()))
        {
            UE_LOG(LogAMEDrone, Error, TEXT("Probe needs Core controller, live engineer and no registered drone")); return false;
        }
        auto* Class = LoadClass<ADroneCharacter>(nullptr, TEXT("/Game/AME/Drone/BP_ProjectDrone.BP_ProjectDrone_C"));
        if (!Class) { UE_LOG(LogAMEDrone, Error, TEXT("Missing BP_ProjectDrone")); return false; }
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding;
        Drone = InWorld->SpawnActor<ADroneCharacter>(Class,
            PC->GetPawn()->GetActorLocation() + FVector(0, 400, 200), FRotator::ZeroRotator, Params);
        if (!Drone.IsValid() || !Control->RegisterDrone(Drone.Get()))
        {
            UE_LOG(LogAMEDrone, Error, TEXT("Probe Spawn/RegisterDrone failed")); return false;
        }
        const auto& Tune = Settings();
        const float Travel = FMath::Min(FMath::Max(500.f, 4 * Tune.Tolerance), Tune.CommandRange * 0.25f);
        if (Travel <= 2 * Tune.Tolerance + 60)
        {
            UE_LOG(LogAMEDrone, Error, TEXT("Probe CommandRange too small for tuned tolerance/blocker")); return false;
        }
        Destination = Drone->GetActorLocation() + FVector(Travel, 0, 0);
        CheckAt = Tune.BlockedSeconds + 2 * (Travel / FMath::Max(1.f, Tune.Speed)
            + Tune.Speed / FMath::Max(1.f, Tune.Acceleration)) + 1;
        Deadline = CheckAt + 2 * (Travel / FMath::Max(1.f, Tune.Speed)
            + Tune.Speed / FMath::Max(1.f, Tune.Acceleration)
            + Tune.Speed / FMath::Max(1.f, Tune.Braking) + 2);
        if (Case == TEXT("unreachable"))
        {
            const FVector BadGoal = Destination + FVector(0, 0, Tune.ProjectionExtent.Z + Tune.GroundHeight + 100);
            if (FVector::Distance(BadGoal, Drone->GetActorLocation()) > Tune.CommandRange)
            {
                UE_LOG(LogAMEDrone, Error, TEXT("Probe tuning cannot fit unreachable projection inside CommandRange")); return false;
            }
            const bool Accepted = Drone->RequestReposition(PC, BadGoal);
            UE_LOG(LogAMEDrone, Display, TEXT("unreachable-rejection %s"),
                !Accepted && Drone->RouteFailure == EDroneRouteFailure::Unreachable ? TEXT("PASS") : TEXT("FAIL"));
        }
        else if (Case == TEXT("obstructed") || Case == TEXT("corners"))
        {
            if (!Drone->RequestReposition(PC, Destination))
            {
                UE_LOG(LogAMEDrone, Error, TEXT("%s probe route rejected: %s"),
                    *Case, *Drone->GetRouteFailureText().ToString()); return false;
            }
            if (Case == TEXT("corners"))
            {
                const int32 Points = Drone->GetRoutePointCount();
                if (Points < 3)
                {
                    UE_LOG(LogAMEDrone, Error, TEXT("Corner probe needs detour with >=3 points, got %d"), Points); return false;
                }
                UE_LOG(LogAMEDrone, Display, TEXT("corner-route-nontrivial PASS points=%d"), Points);
            }
            else
            {
                // Air-only blocker does not affect navdata: this isolates physical stall wiring.
                Obstruction = InWorld->SpawnActor<AActor>(Params);
                if (!Obstruction.IsValid())
                {
                    UE_LOG(LogAMEDrone, Error, TEXT("Could not spawn transient air blocker")); return false;
                }
                auto* Box = NewObject<UBoxComponent>(Obstruction.Get());
                Obstruction->SetRootComponent(Box);
                Obstruction->AddInstanceComponent(Box);
                Box->SetBoxExtent(FVector(30, Travel, 60));
                Box->SetCanEverAffectNavigation(false);
                Box->SetCollisionResponseToAllChannels(ECR_Block);
                Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
                Box->RegisterComponent();
                Box->SetWorldLocation(FVector(Drone->GetActorLocation().X + Travel / 2,
                    Drone->GetActorLocation().Y, Drone->NavigationDestination.Z));
            }
        }
        else
        {
            Deadline = 60; // Operator observation window, independent of flight tuning.
            if (Case == TEXT("direct")) Control->SubmitDroneCommand(EAMEDroneCommand::Direct);
        }
        if (Deadline > 300)
        {
            UE_LOG(LogAMEDrone, Error, TEXT("Probe tuning needs >300s; choose a bounded test setup")); return false;
        }
        Started = InWorld->GetTimeSeconds();
        CleanupHandle = FWorldDelegates::OnWorldCleanup.AddSP(AsShared(), &FDroneRouteFixture::WorldCleanup);
        InWorld->GetTimerManager().SetTimer(Timer,
            FTimerDelegate::CreateSP(AsShared(), &FDroneRouteFixture::Tick), 0.05f, true);
        UE_LOG(LogAMEDrone, Display, TEXT("START %s check=%.2fs timeout=%.2fs (tuning snapshot)"), *Case, CheckAt, Deadline);
        return true;
    }

    void Stop()
    {
        const auto KeepAlive = AsShared(); // ClearTimer/global reset may release the last external owner.
        if (World.IsValid()) World->GetTimerManager().ClearTimer(Timer);
        FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
        if (Obstruction.IsValid()) Obstruction->Destroy();
        if (Drone.IsValid()) Drone->Destroy(); // Core handles loss/return, even when probe is aborted.
        if (ActiveProbe.Get() == this) ActiveProbe.Reset();
    }

private:
    const UDroneTuning& Settings() const
    {
        return Drone.IsValid() && Drone->Tuning ? *Drone->Tuning : *GetDefault<UDroneTuning>();
    }
    void WorldCleanup(UWorld* EndingWorld, bool, bool)
    {
        if (World.Get() == EndingWorld) Stop();
    }
    void Tick()
    {
        if (!World.IsValid() || !Drone.IsValid() || !Control.IsValid()) { Stop(); return; }
        const float Elapsed = World->GetTimeSeconds() - Started;
        const bool NeedsRecovery = Case == TEXT("unreachable") || Case == TEXT("obstructed");
        if (NeedsRecovery && !RecoverySent && Elapsed >= CheckAt)
        {
            const auto Expected = Case == TEXT("obstructed")
                ? EDroneRouteFailure::FlightObstructed : EDroneRouteFailure::Unreachable;
            const bool Stopped = Drone->FlightMode == EDroneFlightMode::Blocked
                && Drone->RouteFailure == Expected && Drone->GetVelocity().IsNearlyZero();
            const TCHAR* Label = Case == TEXT("obstructed")
                ? TEXT("flight-obstruction-bound") : TEXT("rejection-remains-stopped");
            UE_LOG(LogAMEDrone, Display, TEXT("%s %s t=%.3f"), Label, Stopped ? TEXT("PASS") : TEXT("FAIL"), Elapsed);
            if (Obstruction.IsValid()) Obstruction->Destroy();
            const bool Accepted = Drone->RequestReposition(Drone->ResponsibleController, Destination)
                && Drone->RouteFailure == EDroneRouteFailure::None && Drone->GetRouteFailureText().IsEmpty();
            UE_LOG(LogAMEDrone, Display, TEXT("explicit-recovery-command %s"), Accepted ? TEXT("PASS") : TEXT("FAIL"));
            RecoverySent = true;
        }
        if (Elapsed >= Deadline)
        {
            if (NeedsRecovery || Case == TEXT("corners"))
            {
                const bool Arrived = Drone->FlightMode == EDroneFlightMode::Hold
                    && FVector::Distance(Drone->GetActorLocation(), Drone->NavigationDestination) <= Settings().Tolerance;
                UE_LOG(LogAMEDrone, Display, TEXT("%s %s"),
                    Case == TEXT("corners") ? TEXT("corner-route-arrival") : TEXT("recovery-arrival"),
                    Arrived ? TEXT("PASS") : TEXT("FAIL"));
            }
            UE_LOG(LogAMEDrone, Display, TEXT("END %s (operator/network checks still required)"), *Case);
            Stop();
        }
    }
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<ADroneCharacter> Drone;
    TWeakObjectPtr<UAMEPlayerControlComponent> Control;
    TWeakObjectPtr<AActor> Obstruction;
    FTimerHandle Timer;
    FDelegateHandle CleanupHandle;
    FString Case;
    FVector Destination;
    float Started = 0, CheckAt = 0, Deadline = 0;
    bool RecoverySent = false;
};

FAutoConsoleCommandWithWorldAndArgs DroneRouteCommand(TEXT("ame.Drone.Route"),
    TEXT("PIE authority only: ame.Drone.Route follow|unreachable|obstructed|corners|direct. Stop PIE to abort."),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
    {
        if (!World || World->WorldType != EWorldType::PIE || World->GetNetMode() == NM_Client) return;
        if (ActiveProbe) { UE_LOG(LogAMEDrone, Error, TEXT("Probe already active")); return; }
        if (Args.Num() != 1 || (Args[0] != TEXT("follow") && Args[0] != TEXT("unreachable")
            && Args[0] != TEXT("obstructed") && Args[0] != TEXT("corners") && Args[0] != TEXT("direct")))
        {
            UE_LOG(LogAMEDrone, Error, TEXT("Specify follow, unreachable, obstructed, corners or direct")); return;
        }
        ActiveProbe = MakeShared<FDroneRouteFixture>();
        const auto Probe = ActiveProbe;
        if (!Probe->Start(World, Args[0])) Probe->Stop();
    }));
}
#endif // !UE_BUILD_SHIPPING
