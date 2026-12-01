#include "AMEPlayerControlComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEDroneControl.h"
#include "AMEGameplayLibrary.h"
#include "Abilities/GameplayAbility.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"

void UAMEPlayerControlComponent::ClearLocalInput()
{
    // UE 5.8 EnhancedInputComponent.h RemoveBindingByHandle and EnhancedInputSubsystemInterface.h
    // RemoveMappingContext already support removing only this component's bindings/contexts.
    if (BoundInput.IsValid())
        for (uint32 Handle : BindingHandles) BoundInput->RemoveBindingByHandle(Handle);
    if (InputSubsystem.IsValid())
    {
        InputSubsystem->RemoveMappingContext(CombatContext);
        InputSubsystem->RemoveMappingContext(DroneContext);
        InputSubsystem->RemoveMappingContext(CommandContext);
    }
    BindingHandles.Reset();
    BoundInput.Reset();
    InputSubsystem.Reset();
    bContextsAdded = false;
    RadialCancel(FInputActionValue());
}

void UAMEPlayerControlComponent::UpdateLocalInput()
{
    APlayerController* PC = Controller();
    if (!PC || !PC->IsLocalController() || !PC->GetLocalPlayer()) return;
    auto* Input = Cast<UEnhancedInputComponent>(PC->InputComponent);
    auto* Subsystem = PC->GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    if (!Input || !Subsystem) { ClearLocalInput(); return; }
    if (BoundInput.Get() != Input || InputSubsystem.Get() != Subsystem)
    {
        ClearLocalInput();
        BoundInput = Input;
        InputSubsystem = Subsystem;
        auto Bind = [this, Input](const UInputAction* Action, ETriggerEvent Event,
            void (UAMEPlayerControlComponent::*Function)(const FInputActionValue&))
        {
            if (Action) BindingHandles.Add(Input->BindAction(Action, Event, this, Function).GetHandle());
        };
        Bind(LightAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::Light);
        Bind(HeavyAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::Heavy);
        Bind(RadialAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::RadialStart);
        Bind(RadialAction, ETriggerEvent::Completed, &UAMEPlayerControlComponent::RadialEnd);
        Bind(RadialAction, ETriggerEvent::Canceled, &UAMEPlayerControlComponent::RadialCancel);
        Bind(RadialSelectAction, ETriggerEvent::Triggered, &UAMEPlayerControlComponent::RadialSelect);
        Bind(FlightMoveAction, ETriggerEvent::Triggered, &UAMEPlayerControlComponent::Move);
        Bind(FlightLiftAction, ETriggerEvent::Triggered, &UAMEPlayerControlComponent::Lift);
        Bind(FlightLookAction, ETriggerEvent::Triggered, &UAMEPlayerControlComponent::Look);
    }
    const bool bDirect = IsValid(Drone) && PC->GetPawn() == Drone;
    if (!bContextsAdded || bFlightContext != bDirect)
    {
        // Command selection is non-consuming, so ordinary look works until the menu suppresses it.
        // Flight movement/look mappings exist only while directly possessing the drone.
        Subsystem->RemoveMappingContext(CombatContext);
        Subsystem->RemoveMappingContext(DroneContext);
        if (!bDirect && CombatContext) Subsystem->AddMappingContext(CombatContext, 1);
        Subsystem->RemoveMappingContext(CommandContext);
        if (bDirect && DroneContext) Subsystem->AddMappingContext(DroneContext, 10);
        if (CommandContext) Subsystem->AddMappingContext(CommandContext, 20);
        bFlightContext = bDirect;
        bContextsAdded = true;
        RadialCancel(FInputActionValue());
    }
}

void UAMEPlayerControlComponent::Attack(TSubclassOf<UGameplayAbility> Ability)
{
    APlayerController* PC = Controller();
    if (!PC || PC->GetPawn() == Drone || bRadialOpen || !Ability) return;
    if (auto* ASC = UAMEAbilitySystemComponent::Find(PC->GetPawn()); UAMEGameplayLibrary::CanAttack(ASC))
        ASC->TryActivateAbilityByClass(Ability);
}
void UAMEPlayerControlComponent::Light(const FInputActionValue& Value) { Attack(LightAbility); }
void UAMEPlayerControlComponent::Heavy(const FInputActionValue& Value) { Attack(HeavyAbility); }

void UAMEPlayerControlComponent::RadialStart(const FInputActionValue& Value)
{
    APlayerController* PC = Controller();
    if (!PC) return;
    bRadialOpen = true;
    if (!bLookSuppressed) { PC->SetIgnoreLookInput(true); bLookSuppressed = true; }
    RadialSelection = PC->GetPawn() == Drone ? EAMEDroneCommand::Return : EAMEDroneCommand::Follow;
}

void UAMEPlayerControlComponent::RadialSelect(const FInputActionValue& Value)
{
    if (!bRadialOpen || Controller()->GetPawn() == Drone) return;
    const FVector2D Axis = Value.Get<FVector2D>();
    if (Axis.ContainsNaN() || Axis.SizeSquared() < .25f) return;
    // Three radial sectors: left follow, right reposition, up/down direct. UI reads RadialSelection.
    RadialSelection = FMath::Abs(Axis.Y) > FMath::Abs(Axis.X) ? EAMEDroneCommand::Direct
        : Axis.X > 0 ? EAMEDroneCommand::Reposition : EAMEDroneCommand::Follow;
}

void UAMEPlayerControlComponent::RadialEnd(const FInputActionValue& Value)
{
    if (!bRadialOpen) return;
    RadialCancel(Value);
    SubmitDroneCommand(RadialSelection);
}
void UAMEPlayerControlComponent::RadialCancel(const FInputActionValue& Value)
{
    bRadialOpen = false;
    if (bLookSuppressed && Controller()) Controller()->SetIgnoreLookInput(false);
    bLookSuppressed = false;
}

void UAMEPlayerControlComponent::Move(const FInputActionValue& Value)
{
    APlayerController* PC = Controller();
    if (!PC || PC->GetPawn() != Drone || bRadialOpen) return;
    auto* Bridge = Cast<IAMEDroneControl>(Drone);
    const FVector2D Axis = Value.Get<FVector2D>();
    if (!Bridge || Axis.ContainsNaN()) return;
    const FRotator Yaw(0, PC->GetControlRotation().Yaw, 0);
    Bridge->FlightInput(Yaw.RotateVector(FVector(Axis.Y, Axis.X, 0)));
}

void UAMEPlayerControlComponent::Lift(const FInputActionValue& Value)
{
    APlayerController* PC = Controller();
    const float Axis = Value.Get<float>();
    if (!PC || PC->GetPawn() != Drone || bRadialOpen || !FMath::IsFinite(Axis)) return;
    if (auto* Bridge = Cast<IAMEDroneControl>(Drone)) Bridge->FlightInput(FVector(0, 0, Axis));
}

void UAMEPlayerControlComponent::Look(const FInputActionValue& Value)
{
    APlayerController* PC = Controller();
    if (!PC || PC->GetPawn() != Drone || bRadialOpen) return;
    const FVector2D Axis = Value.Get<FVector2D>();
    if (Axis.ContainsNaN()) return;
    PC->AddYawInput(Axis.X);
    PC->AddPitchInput(Axis.Y);
}
