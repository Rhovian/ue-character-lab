#include "AMEHUD.h"

#include "AMEDroneControl.h"
#include "AMEPlayerControlComponent.h"
#include "Engine/Canvas.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

void AAMEHUD::DrawHUD()
{
    Super::DrawHUD();
    auto* PC = GetOwningPlayerController();
    const auto* Input = PC ? PC->FindComponentByClass<UAMEPlayerControlComponent>() : nullptr;
    if (!Canvas || !Input) return;
    if (IsValid(Input->Drone))
    {
        if (const auto* DroneControl = Cast<IAMEDroneControl>(Input->Drone.Get()))
        {
            const FText Failure = DroneControl->GetRouteFailureText();
            if (!Failure.IsEmpty())
                DrawText(Failure.ToString(), FColor::Red, 32.f, Canvas->ClipY - 72.f);
        }
    }
    if (!Input->bRadialOpen) return;
    const float X = Canvas->ClipX * .5f;
    const float Y = Canvas->ClipY * .5f;
    auto Label = [this, Input](const FString& Text, EAMEDroneCommand Command, float Left, float Top)
    {
        DrawText(Text, Input->RadialSelection == Command ? FColor::Yellow : FColor::White, Left, Top);
    };
    if (Input->RadialSelection == EAMEDroneCommand::Return)
        Label(TEXT("Release: return to engineer"), EAMEDroneCommand::Return, X - 110, Y);
    else
    {
        DrawLine(X - 100, Y - 100, X + 100, Y + 100, FLinearColor::Gray);
        DrawLine(X + 100, Y - 100, X - 100, Y + 100, FLinearColor::Gray);
        Label(TEXT("Follow"), EAMEDroneCommand::Follow, X - 170, Y);
        Label(TEXT("Reposition"), EAMEDroneCommand::Reposition, X + 110, Y);
        Label(TEXT("Direct flight"), EAMEDroneCommand::Direct, X - 40, Y - 120);
        Label(TEXT("Direct flight"), EAMEDroneCommand::Direct, X - 40, Y + 110);
        DrawText(TEXT("Release to command"), FColor::White, X - 70, Y + 150);
    }
}
