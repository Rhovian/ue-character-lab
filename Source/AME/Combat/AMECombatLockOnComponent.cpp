#include "AMECombatLockOnComponent.h"

#include "AMEWeaponStanceComponent.h"
#include "../Core/AMEBladeTraceComponent.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEGameplayLibrary.h"
#include "Animation/AnimMontage.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    constexpr float MinCameraDot = 0.79f; // About 38 degrees off the camera axis.
    constexpr float MinControlYawDot = 0.26f; // About 75 degrees from the pawn's control yaw.
    constexpr double FrontalDot = .7071067811865476;

    APlayerController* GetPossessingPlayer(const APawn* Pawn)
    {
        auto* Player = IsValid(Pawn) ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
        return IsValid(Player) && Player->GetPawn() == Pawn ? Player : nullptr;
    }

    bool IsLiveHostile(const UAMEAbilitySystemComponent& Source, const APawn* Target)
    {
        const auto* TargetASC = UAMEAbilitySystemComponent::Find(Target);
        return TargetASC && !Target->IsHidden() && TargetASC->GetAvatarActor() == Target
            && Source.IsLiveEnemy(TargetASC);
    }

    bool IsInAcquisitionCone(const APlayerController& Player, const APawn& Pawn, const APawn& Target, float Range)
    {
        const FVector Forward = FRotator(0., Player.GetControlRotation().Yaw, 0.).Vector();
        const FVector ToTarget = Target.GetActorLocation() - Pawn.GetActorLocation();
        return ToTarget.SizeSquared() <= FMath::Square(Range)
            && FVector::DotProduct(Forward, ToTarget.GetSafeNormal2D()) >= MinControlYawDot;
    }

    APawn* FindVisibleTarget(const APlayerController& Player, APawn& Pawn,
        const UAMEAbilitySystemComponent& Source, float Range)
    {
        FVector ViewLocation;
        FRotator ViewRotation;
        Player.GetPlayerViewPoint(ViewLocation, ViewRotation);
        APawn* Best = nullptr;
        double BestDot = MinCameraDot;
        for (TActorIterator<APawn> It(Pawn.GetWorld()); It; ++It)
        {
            APawn* Target = *It;
            if (!IsInAcquisitionCone(Player, Pawn, *Target, Range) || !IsLiveHostile(Source, Target))
                continue;

            const FVector ToTarget = Target->GetTargetLocation(&Pawn) - ViewLocation;
            const double Dot = FVector::DotProduct(ViewRotation.Vector(), ToTarget.GetSafeNormal());
            if (Dot > BestDot && Player.LineOfSightTo(Target, ViewLocation)
                && Player.LineOfSightTo(Target, Pawn.GetPawnViewLocation()))
            {
                Best = Target;
                BestDot = Dot;
            }
        }
        return Best;
    }

    // The server has no camera to aim with: when a locked target is defeated the lock passes to the nearest enemy.
    APawn* FindNearestTarget(const APlayerController& Player, APawn& Pawn,
        const UAMEAbilitySystemComponent& Source, float Range)
    {
        APawn* Best = nullptr;
        double BestDistance = FMath::Square(static_cast<double>(Range));
        for (TActorIterator<APawn> It(Pawn.GetWorld()); It; ++It)
        {
            const double Distance = FVector::DistSquared(It->GetActorLocation(), Pawn.GetActorLocation());
            if (Distance <= BestDistance && IsLiveHostile(Source, *It)
                && Player.LineOfSightTo(*It, Pawn.GetPawnViewLocation()))
            {
                Best = *It;
                BestDistance = Distance;
            }
        }
        return Best;
    }
}

UAMECombatLockOnComponent::UAMECombatLockOnComponent()
{
    SetIsReplicatedByDefault(true);
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UAMECombatLockOnComponent::BeginPlay()
{
    Super::BeginPlay();
    if (auto* Character = Cast<ACharacter>(GetOwner()))
    {
        // GASP updates CMC rotation in AC_PreCMCTick. Apply our override before CMC consumes it.
        AddTickPrerequisiteComponent(FindObjectFast<UActorComponent>(Character, TEXT("AC_PreCMCTick")));
        auto* Movement = Character->GetCharacterMovement();
        Movement->AddTickPrerequisiteComponent(this);
        // UE 5.8 MotionWarpingCharacterAdapter binds PreConvert. Preserve any existing post handler but the
        // blade component's, whose strike distance this one applies itself.
        auto& Convert = Movement->ProcessRootMotionPostConvertToWorld;
        if (!Convert.IsBound() || Convert.IsBoundToObject(Character->FindComponentByClass<UAMEBladeTraceComponent>()))
            Convert.BindUObject(this, &ThisClass::ConvertLockedRootMotion);
        Character->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::ControllerChanged);
        Character->OnCharacterMovementUpdated.AddDynamic(this, &ThisClass::TurnLockedBody);
        AddTickPrerequisiteActor(Character->GetController());
        OnRep_LockedTarget();
    }
}

void UAMECombatLockOnComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    StopTrackingView();
    RestoreMovementRotation();
    if (auto* Character = Cast<ACharacter>(GetOwner()))
    {
        Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::ControllerChanged);
        Character->OnCharacterMovementUpdated.RemoveDynamic(this, &ThisClass::TurnLockedBody);
        auto* Movement = Character->GetCharacterMovement();
        Movement->RemoveTickPrerequisiteComponent(this);
        if (Movement->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
            Movement->ProcessRootMotionPostConvertToWorld.Unbind();
    }
    Super::EndPlay(Reason);
}

void UAMECombatLockOnComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMECombatLockOnComponent, LockedTarget);
}

AActor* UAMECombatLockOnComponent::GetLockedTarget() const
{
    return IsValid(LockedTarget) ? LockedTarget.Get() : nullptr;
}

AActor* UAMECombatLockOnComponent::GetLiveLockedTarget() const
{
    auto* Source = UAMEAbilitySystemComponent::Find(GetOwner());
    return UAMEGameplayLibrary::CanAttack(Source) && IsLiveHostile(*Source, LockedTarget.Get())
        ? LockedTarget.Get() : nullptr;
}

void UAMECombatLockOnComponent::ToggleLockOn()
{
    auto* Character = Cast<ACharacter>(GetOwner());
    const auto* Player = GetPossessingPlayer(Character);
    if (!Player || !Player->IsLocalController())
        return;

    auto* Source = UAMEAbilitySystemComponent::Find(Character);
    APawn* Candidate = !GetLockedTarget() && UAMEGameplayLibrary::CanAttack(Source)
        ? FindVisibleTarget(*Player, *Character, *Source, AcquisitionRange) : nullptr;
    ServerToggleLockOn(Candidate);
}

void UAMECombatLockOnComponent::ClearLockOn()
{
    const auto* Player = GetPossessingPlayer(Cast<APawn>(GetOwner()));
    if (!Player || !Player->IsLocalController()) return;

    if (!GetOwner()->HasAuthority() && LockedTarget)
    {
        LockedTarget = nullptr;
        OnRep_LockedTarget();
    }
    // A null candidate can release a server lock, including an acquisition still in flight.
    ServerToggleLockOn(nullptr);
}

void UAMECombatLockOnComponent::ServerToggleLockOn_Implementation(APawn* Candidate)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    const auto* Player = GetPossessingPlayer(Character);
    if (!Player)
        return;

    if (LockedTarget)
    {
        SetLockedTarget(nullptr);
        if (auto* Stance = Character->FindComponentByClass<UAMEWeaponStanceComponent>()) Stance->SeekArmed(false);
        return;
    }

    auto* Source = UAMEAbilitySystemComponent::Find(Character);
    if (UAMEGameplayLibrary::CanAttack(Source) && IsLiveHostile(*Source, Candidate)
        && IsInAcquisitionCone(*Player, *Character, *Candidate, AcquisitionRange)
        && Player->LineOfSightTo(Candidate, Character->GetPawnViewLocation()))
    {
        SetLockedTarget(Candidate);
    }
}

void UAMECombatLockOnComponent::SetLockedTarget(APawn* Target)
{
    LockedTarget = Target;
    OnRep_LockedTarget();
    GetOwner()->ForceNetUpdate();
    auto* Stance = Target ? GetOwner()->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    if (Stance) Stance->SeekArmed(true);
}

void UAMECombatLockOnComponent::OnRep_LockedTarget()
{
    const auto* Player = GetPossessingPlayer(Cast<APawn>(GetOwner()));
    const bool bTrack = GetLockedTarget() && (GetOwner()->HasAuthority()
        || GetOwner()->GetLocalRole() == ROLE_AutonomousProxy || (Player && Player->IsLocalController()));
    SetComponentTickEnabled(bTrack);
    if (!bTrack)
    {
        StopTrackingView();
        RestoreMovementRotation();
    }
}

void UAMECombatLockOnComponent::ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
    RemoveTickPrerequisiteActor(OldController);
    AddTickPrerequisiteActor(NewController);
    StopTrackingView();
    RestoreMovementRotation();
    if (Pawn->HasAuthority() && LockedTarget)
        SetLockedTarget(nullptr);
    else
        OnRep_LockedTarget();
}

void UAMECombatLockOnComponent::StopTrackingView()
{
    if (auto* Player = TrackingController.Get())
        Player->SetIgnoreLookInput(false);
    TrackingController.Reset();
}

void UAMECombatLockOnComponent::RestoreMovementRotation()
{
    if (auto* Movement = TurningMovement.Get())
    {
        Movement->bOrientRotationToMovement = bSavedOrientToMovement;
        Movement->bUseControllerDesiredRotation = bSavedControllerDesiredRotation;
    }
    TurningMovement.Reset();
}

void UAMECombatLockOnComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    auto* Character = CastChecked<ACharacter>(GetOwner());
    auto* Player = GetPossessingPlayer(Character);
    const auto* Target = LockedTarget.Get();
    auto* Source = UAMEAbilitySystemComponent::Find(Character);
    const bool bCanFight = Player && UAMEGameplayLibrary::CanAttack(Source);
    const bool bDefeated = bCanFight && !IsLiveHostile(*Source, Target);
    if (!bCanFight || bDefeated
        || Character->GetDistanceTo(Target) > FMath::Max(AcquisitionRange, RetentionRange)
        || (Character->HasAuthority() && !Player->LineOfSightTo(Target, Character->GetPawnViewLocation())))
    {
        if (Character->HasAuthority())
            SetLockedTarget(bDefeated ? FindNearestTarget(*Player, *Character, *Source, AcquisitionRange) : nullptr);
        else
        {
            // A client can see defeat before the server's replicated clear arrives.
            StopTrackingView();
            RestoreMovementRotation();
        }
        return;
    }

    if (Player->IsLocalController() && Player->GetViewTarget() == Character)
    {
        if (!TrackingController.IsValid())
        {
            Player->SetIgnoreLookInput(true);
            TrackingController = Player;
        }
        // GASP's BoomArmCameraNode uses DrivenControlRotationCameraNode for its default input.
        FRotator Desired = (Target->GetTargetLocation(Character) - Character->GetActorLocation()).Rotation();
        Desired.Pitch = FMath::Clamp(Desired.Pitch + CameraPitchOffset, -65., 45.);
        Player->SetControlRotation(FMath::RInterpTo(
            Player->GetControlRotation(), Desired, DeltaTime, CameraFollowSpeed));
    }
    else
        StopTrackingView();

    auto* Movement = Character->GetCharacterMovement();
    const auto* Blade = Character->FindComponentByClass<UAMEBladeTraceComponent>();
    const auto* Melee = UAMEMeleeComponent::Find(Character);
    const bool bOutgoingSwing = Blade && Blade->IsSwinging();
    if (!Movement->IsMovingOnGround() || (Melee && (Melee->IsCommitted() || Melee->IsRecoveringFacing()))
        || (!bOutgoingSwing && (Character->IsPlayingRootMotion() || Movement->HasRootMotionSources())))
    {
        RestoreMovementRotation();
        return;
    }
    if (!TurningMovement.IsValid())
    {
        bSavedOrientToMovement = Movement->bOrientRotationToMovement;
        bSavedControllerDesiredRotation = Movement->bUseControllerDesiredRotation;
        TurningMovement = Movement;
        BodyYaw = Character->GetActorRotation().Yaw;
    }
    Movement->bOrientRotationToMovement = false;
    Movement->bUseControllerDesiredRotation = false;
}

void UAMECombatLockOnComponent::TurnLockedBody(float DeltaSeconds, FVector, FVector)
{
    const auto* Movement = TurningMovement.Get();
    const auto* Target = Movement ? GetLiveLockedTarget() : nullptr;
    if (!Target || !Movement->IsMovingOnGround() || DeltaSeconds <= 0.f) return;
    auto* Character = Movement->GetCharacterOwner();
    const auto* Melee = UAMEMeleeComponent::Find(Character);
    if (Melee && (Melee->IsCommitted() || Melee->IsRecoveringFacing())) return;
    const FVector Line = (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
    if (Line.IsNearlyZero()) return;

    // CMC has already applied this frame's root motion. Carry forward only target-facing yaw;
    // the montage still supplies all displacement and the camera has its own tracking rate.
    BodyYaw = FMath::FixedTurn(BodyYaw, Line.Rotation().Yaw, 720.f * FMath::Min(DeltaSeconds, .05f));
    FRotator Rotation = Character->GetActorRotation();
    Rotation.Yaw = BodyYaw;
    Character->SetActorRotation(Rotation);
}

FTransform UAMECombatLockOnComponent::ConvertLockedRootMotion(
    const FTransform& Motion, UCharacterMovementComponent* Movement, float)
{
    const auto* Target = GetLiveLockedTarget();
    if (!Target || !Movement->IsMovingOnGround()) return Motion;
    const auto* Character = Movement->GetCharacterOwner();
    const auto* Blade = Character->FindComponentByClass<UAMEBladeTraceComponent>();
    const auto* Instance = Character->GetRootMotionAnimMontageInstance();
    const auto* Montage = Instance ? Instance->Montage.Get() : nullptr;
    if (!Blade || !Blade->Moveset || !Blade->Moveset->IsAttackMontage(Montage)) return Motion;

    FTransform LockedMotion = Motion;
    FRotator RootRotation = Motion.GetRotation().Rotator();
    RootRotation.Yaw = 0.;
    LockedMotion.SetRotation(RootRotation.Quaternion());
    if (!Blade->Moveset->IsAttackMontage(Montage, true)) return Blade->LimitAdvance(LockedMotion, Target);

    const FVector Line = (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
    const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
    const FVector DefenderBack = -Target->GetActorForwardVector().GetSafeNormal2D();
    if (FVector::DotProduct(Line, Forward) < FrontalDot || FVector::DotProduct(Line, DefenderBack) < FrontalDot)
        return Blade->LimitAdvance(LockedMotion, Target);
    FVector ComboLine;
    if (Character->GetLocalRole() != ROLE_SimulatedProxy
        && (Blade->GetComboLock(ComboLine) != Target || FVector::DotProduct(Line, ComboLine) < FrontalDot))
        return Blade->LimitAdvance(LockedMotion, Target);

    const FVector Travel = Motion.GetTranslation();
    // Keep the signed authored advance, with no extra translation to reach the target.
    LockedMotion.SetTranslation(Line * FVector::DotProduct(Travel, Forward) + FVector(0., 0., Travel.Z));
    return Blade->LimitAdvance(LockedMotion, Target);
}
