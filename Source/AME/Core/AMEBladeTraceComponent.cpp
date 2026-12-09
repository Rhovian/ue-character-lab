#include "AMEBladeTraceComponent.h"

#include "AMEBladeMotion.h"
#include "AMEBladeWindowNotifyState.h"
#include "AMEBladeAttackAbility.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEGameplayLibrary.h"
#include "ACMCollisionsMasterComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/RootMotionSource.h"
#include "UObject/UObjectGlobals.h"

namespace
{
const FName BladeTraceName(TEXT("AMEBlade"));
// Leave headroom over the accepted 200 cm/s walk and below the 250 cm/s moving-heavy jog threshold.
constexpr float LightWalkSpeedLimit = 225.f;
}

UAMEBladeTraceComponent::UAMEBladeTraceComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    SetIsReplicatedByDefault(true);
    bAutoApplyDamage = false;
    bAllowMultipleHitsPerSwing = false;
    bIgnoreOwner = true;
}

void UAMEBladeTraceComponent::BeginPlay()
{
    Super::BeginPlay();
    // Enforce the GAS-only path even if inherited ACF Blueprint defaults were edited.
    bAutoApplyDamage = false;
    bAllowMultipleHitsPerSwing = false;
    ClearCollisionChannels();
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        SetMoveset(Moveset);
        UE_CLOG(!Melee, LogAMECombat, Error, TEXT("%s needs an AMEMeleeComponent beside its blade component"),
            *Character->GetName());
        // GASP's AC_PreCMCTick runs UpdateRotation_PreCMC, which rewrites RotationRate.
        AddTickPrerequisiteComponent(FindObjectFast<UActorComponent>(Character, TEXT("AC_PreCMCTick")));
        if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
            Movement->AddTickPrerequisiteComponent(this);
        SetupCollisionManager(Character->GetMesh(), { ECC_Pawn });
        SetActorOwner(GetOwner());
        const AGameModeBase* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr;
        if (UACMCollisionsMasterComponent* Master = GameMode
            ? GameMode->FindComponentByClass<UACMCollisionsMasterComponent>() : nullptr)
        {
            // Non-physics meshes finish pose/queued notifies before sweeps. Physics blending
            // dispatches in EndPhysics instead, so that window may run one frame later.
            Master->AddTickPrerequisiteComponent(Character->GetMesh());
        }
    }
    OnCollisionDetected.AddDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
}

bool UAMEBladeTraceComponent::CanUseMovingHeavy() const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    if (!Moveset || !Moveset->MovingHeavyMontage
        || !Movement || !Movement->IsMovingOnGround() || Movement->IsCrouching())
        return false;
    const FVector Velocity = Movement->Velocity;
    constexpr float MinJogSpeed = 250.f;
    constexpr float ForwardDot = .866f;
    return Velocity.SizeSquared2D() >= FMath::Square(MinJogSpeed)
        && FVector::DotProduct(Velocity.GetSafeNormal2D(), Character->GetActorForwardVector()) >= ForwardDot;
}

bool UAMEBladeTraceComponent::HandleAttack(bool bHeavy, TSubclassOf<UGameplayAbility>& Ability)
{
    if (!bHeavy && Ability && TryBufferLightAttack()) return true;
    // A heavy from a forward jog becomes the moving heavy.
    if (bHeavy && Ability == UAMEBladeHeavyAttack::StaticClass() && CanUseMovingHeavy())
        Ability = UAMEBladeMovingHeavyAttack::StaticClass();
    return false;
}

AActor* UAMEBladeTraceComponent::GetComboLock(FVector& OutDirection) const
{
    OutDirection = ComboLockDirection;
    return ComboLockTarget.Get();
}

bool UAMEBladeTraceComponent::TryBufferLightAttack()
{
    auto* Attack = Cast<UAMEBladeAttackAbility>(SwingAbility.Get());
    return GetOwner() && GetOwner()->HasAuthority() && Attack && Attack->BufferLightFollowup();
}

bool UAMEBladeTraceComponent::HasLightFollowup(int32 LightStep) const
{
    return Moveset && Moveset->CanJoinLightStep(LightStep);
}

bool UAMEBladeTraceComponent::IsContactResolved(float Position)
{
    if (IsTraceActive(BladeTraceName) || !Move.GetMontage()) return false;
    // ACF 4.6 StopSingleTrace queues removal. Wait for both the authored end and the actual trace close.
    for (const FAnimNotifyEvent& Event : Move.GetMontage()->Notifies)
    {
        if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>())
            return Position >= Event.GetEndTriggerTime();
    }
    return false;
}

FAMEBladeMove UAMEBladeTraceComponent::GetMove(bool bHeavy, bool bMovingHeavy, int32 LightStep) const
{
    check(Moveset);
    FAMEBladeMove Attack = bHeavy ? Moveset->Heavy
        : Moveset->LightChain.IsValidIndex(LightStep) ? Moveset->LightChain[LightStep] : FAMEBladeMove();
    if (bMovingHeavy) Attack.Clip = Moveset->MovingHeavyMontage;
    const UAnimMontage* Montage = Attack.GetMontage();
    if (const auto* Motion = Montage ? Montage->FindMetaDataByClass<UAMEBladeMotion>() : nullptr)
    {
        Attack.BladeStart = Motion->BladeStart;
        Attack.BladeEnd = Motion->BladeEnd;
    }
    return Attack;
}

const TCHAR* UAMEBladeTraceComponent::GetConfigurationError(
    UAbilitySystemComponent* ASC, const FAMEBladeMove& Attack) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    const UWorld* World = GetWorld();
    const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
    if (!Character || !Mesh) return TEXT("Blade component requires a character with a hidden mannequin mesh");
    if (!ASC) return TEXT("Shared ASC missing");
    if (ASC->GetAvatarActor() != Character) return TEXT("ASC avatar must be the blade's owner");
    if (!ASC->AbilityActorInfo.IsValid() || ASC->AbilityActorInfo->SkeletalMeshComponent.Get() != Mesh)
        return TEXT("ASC actor info must use the hidden mannequin mesh");
    if (Mesh->VisibilityBasedAnimTickOption != EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones)
        return TEXT("Hidden mannequin must always tick pose and refresh bones");
    if (Mesh->bEnableUpdateRateOptimizations) return TEXT("Disable update-rate optimizations on hidden mannequin");
    if (!GameMode || !GameMode->FindComponentByClass<UACMCollisionsMasterComponent>())
        return TEXT("Authoritative game mode requires ACF collision master");
    return Attack.GetConfigurationError(Mesh);
}

bool UAMEBladeTraceComponent::CanBegin(
    UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy, int32 LightStep) const
{
    if (!GetOwner() || SwingAbility)
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected: no owner or another swing is active"));
        return false;
    }
    if (!Moveset) return false;
    const FAMEBladeMove Attack = GetMove(bHeavy, bMovingHeavy, LightStep);
    if (!GetOwner()->HasAuthority()) return Attack.GetMontage() != nullptr;
    if (!Melee || Melee->IsReacting()) return false;
    if (Melee->IsGuardRaised() && !GetMatchingOpenedAttacker(bHeavy)) return false;
    if (!bHeavy)
    {
        const auto* Character = Cast<ACharacter>(GetOwner());
        const auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
        if (!Movement || !Movement->IsMovingOnGround() || Movement->IsCrouching()
            || (LightStep == 0 && Movement->Velocity.SizeSquared2D() > FMath::Square(LightWalkSpeedLimit)))
            return false;
    }
    if (bMovingHeavy && (!CanUseMovingHeavy() || !Attack.GetMontage() || !Attack.GetMontage()->HasRootMotion())) return false;
    if (!IAMECombatControls::All(Cast<APawn>(GetOwner()), [](IAMECombatControls& Part) { return Part.AllowsSwing(); }))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected by one of the owner's combat parts"));
        return false;
    }
    if (const TCHAR* Error = GetConfigurationError(ASC, Attack))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("%s %s attack rejected: %s"), *GetNameSafe(GetOwner()),
            bHeavy ? TEXT("heavy") : TEXT("light"), Error);
        return false;
    }
    if (!UAMEGameplayLibrary::CanAttack(ASC))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected by Core live/disabled/defeated check"));
        return false;
    }
    return true;
}

bool UAMEBladeTraceComponent::BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy,
    bool bMovingHeavy, int32 LightStep)
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    if (!Ability || !Movement || !CanBegin(ASC, bHeavy, bMovingHeavy, LightStep))
    {
        return false;
    }
    if (Melee)
    {
        Melee->CancelGuard();
        Melee->StopRecoveryFacing();
    }
    if (bHeavy || LightStep == 0)
    {
        AActor* Locked = IAMECombatControls::FindLockedTarget(Character);
        const auto* Source = UAMEAbilitySystemComponent::Find(Character);
        ComboLockTarget = Source && Source->IsLiveEnemy(UAMEAbilitySystemComponent::Find(Locked)) ? Locked : nullptr;
        const auto* Target = ComboLockTarget.Get();
        ComboLockDirection = Target
            ? (Target->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D()
            : FVector::ZeroVector;
    }
    SwingAbility = Ability;
    SourceASC = ASC;
    Move = GetMove(bHeavy, bMovingHeavy, LightStep);
    bHeavySwing = bHeavy;
    bWindowOpened = false;
    // CMC gives animation root motion precedence. The zero source holds movement until control is released.
    TSharedPtr<FRootMotionSource_ConstantForce> Hold = MakeShared<FRootMotionSource_ConstantForce>();
    // UE 5.8 FRootMotionSource::Matches uses InstanceName for server-to-owner ID matching.
    // At a combo join the old hold can still be pending removal when the new one is applied.
    Hold->InstanceName = FName(Ability->GetClass()->GetFName(), LightStep);
    Hold->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
    HoldSourceID = Movement->ApplyRootMotionSource(Hold);
    SwingMovement = Movement;
    SavedYawRate = Movement->RotationRate.Yaw;
    bSavedControllerYaw = Character->bUseControllerRotationYaw;
    Character->bUseControllerRotationYaw = false;
    Movement->RotationRate.Yaw = 0;
    SetComponentTickEnabled(true);
    if (!Character->HasAuthority()) return true;
    // ACF 4.6 UpdateCollisions/StopSingleTrace already owns per-trace per-swing deduplication.
    // Exactly one montage notify state owns this trace window; no per-frame restarts.
    FTraceInfo Trace;
    Trace.StartSocket = Move.BladeStart;
    Trace.EndSocket = Move.BladeEnd;
    Trace.Radius = Move.TraceRadius;
    SetTraceConfig(BladeTraceName, Trace);
    return true;
}

void UAMEBladeTraceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    if (UCharacterMovementComponent* Movement = SwingMovement.Get(); Movement && Movement->RotationRate.Yaw != 0)
    {
        SavedYawRate = Movement->RotationRate.Yaw;
        Movement->RotationRate.Yaw = 0;
    }
    if (auto* Attack = Cast<UAMEBladeAttackAbility>(SwingAbility.Get()))
        Attack->TryAdvanceLightCombo();
}

bool UAMEBladeTraceComponent::MatchesNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    return Character && Character->HasAuthority() && Mesh == Character->GetMesh()
        && SwingAbility && Animation == Move.Clip.Get();
}

bool UAMEBladeTraceComponent::IsSwingPlaying() const
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !SwingAbility || !SourceASC
        || SourceASC->GetAnimatingAbility() != SwingAbility || SourceASC->GetCurrentMontage() != Move.Clip)
    {
        return false;
    }
    return true;
}

void UAMEBladeTraceComponent::BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation)
{
    if (MatchesNotify(Mesh, Animation) && IsSwingPlaying())
    {
        // UE 5.8 AnimInstance::TriggerAnimNotifies begins each queued state once, including
        // intervals crossed within one update. ACF retains its per-swing ignore/crossframe state.
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade notify begin: %s"), *GetNameSafe(GetOwner()));
        StartSingleTrace(BladeTraceName);
        bWindowOpened = true;
        if (Melee) Melee->EmitSwing(Mesh->GetSocketLocation(Move.BladeStart));
        TryConfirmedRiposte();
    }
}

void UAMEBladeTraceComponent::EndBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation)
{
    if (MatchesNotify(Mesh, Animation))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade notify end: %s"), *GetNameSafe(GetOwner()));
        CloseWindow();
    }
}

void UAMEBladeTraceComponent::HandleBladeHit(const FHitResult& Hit)
{
    if (!IsSwingPlaying() || !IsTraceActive(BladeTraceName) || Hit.GetActor() == ConfirmedRiposteHit.Get()) return;
    const auto* Opened = GetMatchingOpenedAttacker(bHeavySwing);
    const bool bMatchingHit = Opened && Opened->GetAvatarActor() == Hit.GetActor();
    if (ApplyBladeHit(Hit))
    {
        if (bMatchingHit) ClearOpening();
    }
    else
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade hit rejected by Core damage eligibility/tuning: %s"),
            *GetNameSafe(Hit.GetActor()));
    }
}

void UAMEBladeTraceComponent::CloseWindow()
{
    StopSingleTrace(BladeTraceName);
}

void UAMEBladeTraceComponent::ReleaseMovement(UGameplayAbility* Ability)
{
    if (!SwingAbility || SwingAbility != Ability)
    {
        return;
    }
    if (bHeavySwing || !GetOwner() || !GetOwner()->HasAuthority()) SetComponentTickEnabled(false);
    if (UCharacterMovementComponent* Movement = SwingMovement.Get())
    {
        Movement->RemoveRootMotionSourceByID(HoldSourceID);
        if (Movement->RotationRate.Yaw == 0) Movement->RotationRate.Yaw = SavedYawRate;
        if (ACharacter* Character = Movement->GetCharacterOwner())
            Character->bUseControllerRotationYaw = bSavedControllerYaw;
    }
    SwingMovement.Reset();
}

void UAMEBladeTraceComponent::FinishSwing(UGameplayAbility* Ability)
{
    if (!SwingAbility || SwingAbility != Ability) return;
    ReleaseMovement(Ability);
    SetComponentTickEnabled(false);
    if (GetOwner() && GetOwner()->HasAuthority()) CloseWindow();
    SwingAbility = nullptr;
    SourceASC = nullptr;
    ConfirmedRiposteHit.Reset();
}

void UAMEBladeTraceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    FinishSwing(SwingAbility);
    OnCollisionDetected.RemoveDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
    Super::EndPlay(Reason);
}
