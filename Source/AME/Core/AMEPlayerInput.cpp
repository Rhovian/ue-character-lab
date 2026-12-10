#include "AMEPlayerControlComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMECombatControls.h"
#include "AMEDroneControl.h"
#include "AMEGameplayLibrary.h"
#include "AMEKeyboardGaitPawn.h"
#include "AMEMeleeComponent.h"
#include "Abilities/GameplayAbility.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/InputDeviceSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"

namespace
{
    constexpr double KeyboardTapMaxSeconds = .20;
    constexpr double KeyboardSecondPressSeconds = .28;
    enum EKeyboardGait : uint8 { Enabled = 1, Walk = 2, Sprint = 4, Strafe = 8 };
}

void IAMECombatControls::ForEach(const APawn* Pawn, TFunctionRef<void(IAMECombatControls&)> Function)
{
    if (!Pawn) return;
    if (auto* Controls = Cast<IAMECombatControls>(const_cast<APawn*>(Pawn))) Function(*Controls);
    for (UActorComponent* Component : Pawn->GetComponents())
    {
        if (auto* Controls = Cast<IAMECombatControls>(Component)) Function(*Controls);
    }
}

bool IAMECombatControls::All(const APawn* Pawn, TFunctionRef<bool(IAMECombatControls&)> Function)
{
    bool bAll = true;
    ForEach(Pawn, [&](IAMECombatControls& Controls) { bAll = bAll && Function(Controls); });
    return bAll;
}

void IAMECombatControls::PressAttack(APawn* Pawn, EAMEAttackPress Press, TSubclassOf<UGameplayAbility> Ability)
{
    bool bHandled = false;
    ForEach(Pawn, [&](IAMECombatControls& Controls) { bHandled = bHandled || Controls.HandleAttack(Press, Ability); });
    auto* ASC = bHandled || !Ability ? nullptr : UAMEAbilitySystemComponent::Find(Pawn);
    if (UAMEGameplayLibrary::CanAttack(ASC)) ASC->TryActivateAbilityByClass(Ability);
}

AActor* IAMECombatControls::FindLockedTarget(const APawn* Pawn)
{
    AActor* Target = nullptr;
    ForEach(Pawn, [&Target](IAMECombatControls& Controls) { if (!Target) Target = Controls.GetLockedTarget(); });
    return Target;
}

bool IAMECombatControls::IsLockedOnEnemy(const APawn* Pawn)
{
    const auto* Source = UAMEAbilitySystemComponent::Find(Pawn);
    return Source && Source->IsLiveEnemy(UAMEAbilitySystemComponent::Find(FindLockedTarget(Pawn)));
}

void UAMEPlayerControlComponent::ClearLocalInput()
{
    GuardEnd(FInputActionValue());
    LightReleased(FInputActionValue());
    ReleaseKeyboardGait(Controller() ? Controller()->GetPawn() : nullptr);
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
        Bind(LightAction, ETriggerEvent::Completed, &UAMEPlayerControlComponent::LightReleased);
        Bind(LightAction, ETriggerEvent::Canceled, &UAMEPlayerControlComponent::LightReleased);
        Bind(HeavyAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::Heavy);
        Bind(GuardAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::GuardStart);
        Bind(GuardAction, ETriggerEvent::Completed, &UAMEPlayerControlComponent::GuardEnd);
        Bind(GuardAction, ETriggerEvent::Canceled, &UAMEPlayerControlComponent::GuardEnd);
        Bind(WeaponStanceAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::ToggleWeaponStance);
        Bind(LockOnAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::ToggleLockOn);
        Bind(RunAction, ETriggerEvent::Triggered, &UAMEPlayerControlComponent::Run);
        Bind(KeyboardGaitAction, ETriggerEvent::Started, &UAMEPlayerControlComponent::KeyboardGaitPressed);
        Bind(KeyboardGaitAction, ETriggerEvent::Completed, &UAMEPlayerControlComponent::KeyboardGaitReleased);
        Bind(KeyboardGaitAction, ETriggerEvent::Canceled, &UAMEPlayerControlComponent::KeyboardGaitCanceled);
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
    UpdateKeyboardGait();
}

void UAMEPlayerControlComponent::ActivateCombatAbility(TSubclassOf<UGameplayAbility> Ability)
{
    APlayerController* PC = Controller();
    if (!PC || PC->GetPawn() == Drone || bRadialOpen || !Ability) return;
    if (auto* ASC = UAMEAbilitySystemComponent::Find(PC->GetPawn()); UAMEGameplayLibrary::CanAttack(ASC))
        ASC->TryActivateAbilityByClass(Ability);
}
void UAMEPlayerControlComponent::Light(const FInputActionValue& Value)
{
    bAttackHeld = true;
    RequestAttack(false);
}

void UAMEPlayerControlComponent::LightReleased(const FInputActionValue& Value)
{
    if (!bAttackHeld) return;
    bAttackHeld = false;
    const auto Release = [](IAMECombatControls& Controls) { Controls.ReleaseAttack(); };
    const APlayerController* PC = Controller();
    // The owner's own copy of the swing leaves its windup with the server's.
    if (PC && PC->GetPawn() && !PC->GetPawn()->HasAuthority()) IAMECombatControls::ForEach(PC->GetPawn(), Release);
    ServerReleaseAttack();
}

void UAMEPlayerControlComponent::ServerReleaseAttack_Implementation()
{
    const APlayerController* PC = Controller();
    IAMECombatControls::ForEach(PC ? PC->GetPawn() : nullptr,
        [](IAMECombatControls& Controls) { Controls.ReleaseAttack(); });
}
void UAMEPlayerControlComponent::Heavy(const FInputActionValue& Value) { RequestAttack(true); }

void UAMEPlayerControlComponent::GuardStart(const FInputActionValue& Value)
{
    const APlayerController* PC = Controller();
    if (!PC || !PC->GetPawn() || PC->GetPawn() == Drone || bRadialOpen || bGuardInputHeld) return;
    bGuardInputHeld = true;
    ServerSetGuardHeld(true);
}

void UAMEPlayerControlComponent::GuardEnd(const FInputActionValue& Value)
{
    if (!bGuardInputHeld) return;
    bGuardInputHeld = false;
    ServerSetGuardHeld(false);
}

void UAMEPlayerControlComponent::ServerSetGuardHeld_Implementation(bool bHeld)
{
    const APlayerController* PC = Controller();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || Pawn == Drone || (bHeld && bRadialOpen)) return;
    if (auto* Melee = UAMEMeleeComponent::Find(Pawn))
        Melee->SetGuardHeld(bHeld);
}

void UAMEPlayerControlComponent::RequestAttack(bool bHeavy)
{
    if (const APlayerController* PC = Controller(); PC && PC->GetPawn() != Drone && !bRadialOpen)
        ServerAttack(bHeavy);
}

void UAMEPlayerControlComponent::ServerAttack_Implementation(bool bHeavy)
{
    const APlayerController* PC = Controller();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (Pawn && Pawn != Drone && !bRadialOpen)
        IAMECombatControls::PressAttack(Pawn, bHeavy ? EAMEAttackPress::Heavy : EAMEAttackPress::Button,
            bHeavy ? HeavyAbility : LightAbility);
}

void UAMEPlayerControlComponent::ToggleWeaponStance(const FInputActionValue& Value) { ActivateCombatAbility(WeaponStanceAbility); }

void UAMEPlayerControlComponent::ToggleLockOn(const FInputActionValue& Value)
{
    const APlayerController* PC = Controller();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || Pawn == Drone || bRadialOpen) return;
    IAMECombatControls::ForEach(Pawn, [](IAMECombatControls& Controls) { Controls.ToggleLockOn(); });
}

void UAMEPlayerControlComponent::Run(const FInputActionValue& Value)
{
    if (Value.Get<bool>()) RequestRunStow();
}

void UAMEPlayerControlComponent::RequestRunStow() const
{
    APlayerController* PC = Controller();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || Pawn == Drone || bRadialOpen) return;
    IAMECombatControls::ForEach(Pawn, [](IAMECombatControls& Controls) { Controls.RequestStowForRun(); });
}

void UAMEPlayerControlComponent::UpdateKeyboardGait()
{
    const auto* PC = Controller();
    APawn* Pawn = PC->GetPawn();
    if (!KeyboardGaitAction || !Pawn || Pawn == Drone || !Pawn->Implements<UAMEKeyboardGaitPawn>()) return;

    const auto* Devices = UInputDeviceSubsystem::Get();
    // UE 5.8 InputDeviceSubsystem.cpp can leave unclassified pads without a hardware type in PIE.
    const bool bGamepad = (Devices
        && Devices->GetMostRecentlyUsedHardwareDevice(PC->GetLocalPlayer()->GetPlatformUserId()).PrimaryDeviceType
            == EHardwareDevicePrimaryType::Gamepad)
        || PC->GetInputVectorKeyState(EKeys::Gamepad_Left2D).SizeSquared2D() > FMath::Square(.2);
    const bool bShiftDown = KeyboardShiftDownAt >= 0.;
    if (!bShiftDown && bGamepad)
    {
        ReleaseKeyboardGait(Pawn);
        return;
    }

    const bool bLocked = IAMECombatControls::FindLockedTarget(Pawn) != nullptr;
    if (bKeyboardRunLatched)
    {
        const auto* Input = Cast<UEnhancedPlayerInput>(PC->PlayerInput);
        const bool bMoving = Input
            && ((KeyboardMoveAction && Input->GetActionValue(KeyboardMoveAction).IsNonZero())
                || (KeyboardWorldSpaceMoveAction && Input->GetActionValue(KeyboardWorldSpaceMoveAction).IsNonZero()));
        bKeyboardRunLatched = !bLocked && (bMoving || (!bKeyboardRunHadMove && bShiftDown));
        bKeyboardRunHadMove |= bMoving;
        if (bKeyboardRunLatched) RequestRunStow();
    }

    const bool bWalk = !bShiftDown && !bKeyboardRunLatched;
    const uint8 Gait = Enabled | (bWalk ? Walk : 0) | (bKeyboardRunLatched ? Sprint : 0) | (bLocked ? Strafe : 0);
    if (Gait == LastKeyboardGait) return;
    LastKeyboardGait = Gait;
    IAMEKeyboardGaitPawn::Execute_ApplyKeyboardGait(Pawn, bWalk, bKeyboardRunLatched, bLocked);
}

void UAMEPlayerControlComponent::ReleaseKeyboardGait(APawn* Pawn)
{
    const bool bWasApplied = LastKeyboardGait != 0;
    LastKeyboardGait = 0;
    KeyboardGaitCanceled(FInputActionValue());
    if (bWasApplied && IsValid(Pawn) && Pawn->Implements<UAMEKeyboardGaitPawn>())
        IAMEKeyboardGaitPawn::Execute_ReleaseKeyboardGait(Pawn);
}

void UAMEPlayerControlComponent::KeyboardGaitPressed(const FInputActionValue& Value)
{
    const auto* PC = Controller();
    APawn* Pawn = PC ? PC->GetPawn() : nullptr;
    if (!Pawn || Pawn == Drone || !Pawn->Implements<UAMEKeyboardGaitPawn>()
        || bRadialOpen || KeyboardShiftDownAt >= 0.) return;

    const double Now = FPlatformTime::Seconds();
    if (!bKeyboardRunLatched && KeyboardTapReleasedAt >= 0.
        && Now - KeyboardTapReleasedAt <= KeyboardSecondPressSeconds)
    {
        bKeyboardRunLatched = true;
        bKeyboardRunHadMove = false;
        IAMECombatControls::ForEach(Pawn, [](IAMECombatControls& Controls) { Controls.ClearLockOn(); });
    }
    KeyboardShiftDownAt = Now;
    KeyboardTapReleasedAt = -1.;
}

void UAMEPlayerControlComponent::KeyboardGaitReleased(const FInputActionValue& Value)
{
    const double Now = FPlatformTime::Seconds();
    KeyboardTapReleasedAt = !bKeyboardRunLatched && KeyboardShiftDownAt >= 0.
        && Now - KeyboardShiftDownAt <= KeyboardTapMaxSeconds ? Now : -1.;
    KeyboardShiftDownAt = -1.;
}

void UAMEPlayerControlComponent::KeyboardGaitCanceled(const FInputActionValue&)
{
    KeyboardShiftDownAt = KeyboardTapReleasedAt = -1.;
    bKeyboardRunLatched = false;
}

void UAMEPlayerControlComponent::ResetKeyboardGaitOnPossession(APawn* OldPawn, APawn*)
{
    ReleaseKeyboardGait(OldPawn);
}

void UAMEPlayerControlComponent::RadialStart(const FInputActionValue& Value)
{
    APlayerController* PC = Controller();
    if (!PC) return;
    GuardEnd(Value);
    KeyboardGaitCanceled(Value);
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
