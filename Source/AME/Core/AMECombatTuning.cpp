#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

// Practice controls over time, for judging a contact frame by frame. The Combat Tuning panel runs these too.
namespace
{
    constexpr float Speeds[] = { 1.f, .5f, .25f, .1f };

    void Show(const UWorld* World)
    {
        if (!GEngine) return;
        const APlayerController* Player = World->GetFirstPlayerController();
        GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetTypeHash(FName(TEXT("AME.Tune")))), 6.f, FColor::Yellow, FString::Printf(
            TEXT("Time    P  %s     O  speed: %g x     ;  mouse: %s"), UGameplayStatics::IsGamePaused(World) ? TEXT("PAUSED") : TEXT("running"),
            UGameplayStatics::GetGlobalTimeDilation(World), Player && Player->ShouldShowMouseCursor() ? TEXT("FREE") : TEXT("in game")));
    }

    FAutoConsoleCommandWithWorldAndArgs TuningCommands[] = {
        { TEXT("AME.Tune.Pause"), TEXT("Pause or resume the game. Optional 0 or 1."),
            FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
            {
                UGameplayStatics::SetGamePaused(World, Args.IsEmpty() ? !UGameplayStatics::IsGamePaused(World) : Args[0].ToBool());
                Show(World);
            }) },
        { TEXT("AME.Tune.Speed"),
            TEXT("Set how fast the game runs, from 0.05 to 1. Without a value it steps through 1, 0.5, 0.25 and 0.1."),
            FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
            {
                float Next = Speeds[0];
                if (!Args.IsEmpty()) Next = FMath::Clamp(FCString::Atof(*Args[0]), .05f, 1.f);
                else
                {
                    // The step after the one in use, or full speed from any other value.
                    const float Now = UGameplayStatics::GetGlobalTimeDilation(World);
                    for (int32 Index = 0; Index + 1 < UE_ARRAY_COUNT(Speeds); ++Index)
                        if (FMath::IsNearlyEqual(Now, Speeds[Index], .01f)) Next = Speeds[Index + 1];
                }
                UGameplayStatics::SetGlobalTimeDilation(World, Next);
                Show(World);
            }) },
        { TEXT("AME.Tune.Mouse"), TEXT("Free the mouse from the game, to click in the editor, or give it back. Optional 0 or 1."),
            FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
            {
                APlayerController* Player = World->GetFirstPlayerController();
                if (!Player) return;
                const bool bFree = Args.IsEmpty() ? !Player->ShouldShowMouseCursor() : Args[0].ToBool();
                Player->SetShowMouseCursor(bFree);
                if (bFree)
                {
                    // The game keeps its keys, and the cursor can leave the view for the editor's panels.
                    FInputModeGameAndUI Mode;
                    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
                    Mode.SetHideCursorDuringCapture(false);
                    Player->SetInputMode(Mode);
                }
                else Player->SetInputMode(FInputModeGameOnly());
                Show(World);
            }) },
        { TEXT("AME.Tune.Step"), TEXT("While paused, run one frame."),
            FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
            {
                if (!UGameplayStatics::IsGamePaused(World)) return;
                UGameplayStatics::SetGamePaused(World, false);
                const TSharedRef<FDelegateHandle> Handle = MakeShared<FDelegateHandle>();
                *Handle = FWorldDelegates::OnWorldPostActorTick.AddLambda(
                    [Handle, Stepped = TWeakObjectPtr<UWorld>(World)](UWorld* Ticked, ELevelTick, float)
                    {
                        if (Stepped.IsValid() && Ticked != Stepped.Get()) return;
                        if (Stepped.IsValid()) UGameplayStatics::SetGamePaused(Ticked, true);
                        FWorldDelegates::OnWorldPostActorTick.Remove(*Handle);
                    });
            }) },
    };
}
