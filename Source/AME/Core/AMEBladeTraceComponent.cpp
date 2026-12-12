#include "AMEBladeTraceComponent.h"

#include "AMEBladeMotion.h"
#include "AMEBladeTrailComponent.h"
#include "AMEBladeWindowNotifyState.h"
#include "AMEBladeAttackAbility.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEGameplayLibrary.h"
#include "ACMCollisionsMasterComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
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
        {
            Movement->AddTickPrerequisiteComponent(this);
            // An owner's lock-on component takes this over to shape the swing's line as well.
            if (!Movement->ProcessRootMotionPostConvertToWorld.IsBound())
                Movement->ProcessRootMotionPostConvertToWorld.BindUObject(this, &ThisClass::ConvertSwingMotion);
        }
        SetupCollisionManager(Character->GetMesh(), { ECC_Pawn });
        UAMEBladeTrailComponent::Attach(*this, *Character->GetMesh());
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

bool UAMEBladeTraceComponent::HandleAttack(EAMEAttackPress Press, TSubclassOf<UGameplayAbility>& Ability)
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !Moveset) return false;
    if (SwingAbility)
    {
        // A press during a move is for the next position of the chain.
        QueuePress(Press);
        return true;
    }
    // A press at rest starts a chain. With a heavy to hold for, a button is neither weight until its release or
    // the window decides.
    Chain = {};
    if (Press == EAMEAttackPress::Button && !Moveset->HeavyChain.IsEmpty())
    {
        Chain.HeldSince = GetWorld()->GetTimeSeconds();
        if (!Moveset->Windup.Clip)
        {
            // With no windup clip nothing plays yet: the pawn stays as it is until the press is decided.
            SetComponentTickEnabled(true);
            return true;
        }
    }
    // A heavy from a forward jog becomes the moving heavy.
    if (Press == EAMEAttackPress::Heavy && Ability == UAMEBladeHeavyAttack::StaticClass() && CanUseMovingHeavy())
        Ability = UAMEBladeMovingHeavyAttack::StaticClass();
    return false;
}

const FAMEAttackWindup* UAMEBladeTraceComponent::GetWindup() const
{
    return Moveset && Moveset->Windup.Clip && !Moveset->HeavyChain.IsEmpty() ? &Moveset->Windup : nullptr;
}

void UAMEBladeTraceComponent::ReleaseAttack()
{
    auto* Attack = Cast<UAMEBladeAttackAbility>(SwingAbility.Get());
    if (Attack && Attack->WindupTask)
    {
        Chain.HeldSince = -1.;
        Attack->ReleaseWindup();
    }
    else if (GetOwner() && GetOwner()->HasAuthority())
    {
        if (SwingAbility) DecideHeldPress(false);
        else StartHeldPress(false);
    }
}

void UAMEBladeTraceComponent::StartHeldPress(bool bHeavy)
{
    if (Chain.HeldSince < 0.) return;
    Chain = {};
    SetComponentTickEnabled(false);
    auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner());
    if (!UAMEGameplayLibrary::CanAttack(ASC)) return;
    // The same choices a decided press makes at rest: the light, or the heavy, which is the moving heavy from a
    // forward jog.
    if (!bHeavy) ASC->TryActivateAbilityByClass(UAMEBladeLightAttack::StaticClass());
    else if (CanUseMovingHeavy()) ASC->TryActivateAbilityByClass(UAMEBladeMovingHeavyAttack::StaticClass());
    else UAMEBladeAttackAbility::StartHeavyFromHold(ASC);
}

void UAMEBladeTraceComponent::QueuePress(EAMEAttackPress Press)
{
    if (Press != EAMEAttackPress::Button)
        QueueMove(Press == EAMEAttackPress::Heavy);
    else if (Chain.HeldSince < 0.)
    {
        // With no heavy at the next position there is nothing to hold for.
        if (Moveset->HeavyChain.IsValidIndex(Chain.Step + Chain.Queued.Num() + 1))
            Chain.HeldSince = GetWorld()->GetTimeSeconds();
        else
            QueueMove(false);
    }
}

void UAMEBladeTraceComponent::DecideHeldPress(bool bHeavy)
{
    if (Chain.HeldSince < 0.) return;
    Chain.HeldSince = -1.;
    QueueMove(bHeavy);
}

void UAMEBladeTraceComponent::QueueMove(bool bHeavy)
{
    // One press per remaining position, each joined from the move queued before it.
    const int32 Position = Chain.Step + Chain.Queued.Num() + 1;
    const FAMEBladeMove* From = &Move;
    if (!Chain.Queued.IsEmpty())
    {
        const auto& Before = Moveset->GetChain(Chain.Queued.Last());
        From = Before.IsValidIndex(Position - 1) ? &Before[Position - 1] : nullptr;
    }
    const auto& Moves = Moveset->GetChain(bHeavy);
    if (SwingAbility && From && Moves.IsValidIndex(Position) && FAMEAttackChain::CanJoin(*From, Moves[Position]))
        Chain.Queued.Add(bHeavy);
}

int32 UAMEBladeTraceComponent::TakeJoin(float Position, bool& bOutHeavy)
{
    if (Chain.Queued.IsEmpty() || Position < Move.JoinTime || !IsContactResolved(Position)) return INDEX_NONE;
    bOutHeavy = Chain.Queued[0];
    Chain.Queued.RemoveAt(0);
    return ++Chain.Step;
}

FTransform UAMEBladeTraceComponent::LimitAdvance(const FTransform& Motion, const AActor* Target) const
{
    const auto* Character = Cast<ACharacter>(GetOwner());
    const auto* Instance = Character ? Character->GetRootMotionAnimMontageInstance() : nullptr;
    if (!Target || !Instance || !Moveset || Moveset->StrikeDistance <= 0.f || !Moveset->IsAttackMontage(Instance->Montage))
        return Motion;
    const FVector Offset = Target->GetActorLocation() - Character->GetActorLocation();
    const FVector Line = Offset.GetSafeNormal2D();
    const double Advance = FVector::DotProduct(Motion.GetTranslation(), Line);
    const double Room = FMath::Max(Offset.Size2D() - Moveset->StrikeDistance, 0.);
    if (Advance <= Room) return Motion;
    FTransform Limited = Motion;
    Limited.AddToTranslation(Line * (Room - Advance));
    return Limited;
}

FTransform UAMEBladeTraceComponent::ConvertSwingMotion(const FTransform& Motion, UCharacterMovementComponent* Movement, float)
{
    return LimitAdvance(Motion, IAMECombatControls::FindLockedTarget(Movement->GetCharacterOwner()));
}

AActor* UAMEBladeTraceComponent::GetComboLock(FVector& OutDirection) const
{
    OutDirection = ComboLockDirection;
    return ComboLockTarget.Get();
}

bool UAMEBladeTraceComponent::IsContactResolved(float Position)
{
    if (bWindowLive || !Move.GetMontage()) return false;
    // ACF 4.6 StopSingleTrace queues removal. Wait for both the last strike's authored end and the actual trace
    // close.
    float LastEnd = -1.f;
    for (const FAnimNotifyEvent& Event : Move.GetMontage()->Notifies)
    {
        if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>())
            LastEnd = FMath::Max(LastEnd, Event.GetEndTriggerTime());
    }
    for (int32 Index = 0; Index < SwingBlades.Num(); ++Index)
    {
        if (IsTraceActive(FName(BladeTraceName, Index + 1))) return false;
    }
    return LastEnd >= 0.f && Position >= LastEnd;
}

TArray<FAMEBlade> UAMEBladeTraceComponent::GetBlades(const UAnimMontage* Montage) const
{
    TArray<FAMEBlade> Blades = Moveset ? Moveset->Blades : TArray<FAMEBlade>();
    // A montage with authored weapon tracks says where its own first blade is.
    const auto* Motion = Montage ? Montage->FindMetaDataByClass<UAMEBladeMotion>() : nullptr;
    if (Motion && !Blades.IsEmpty())
    {
        Blades[0].Start = Motion->BladeStart;
        Blades[0].End = Motion->BladeEnd;
    }
    return Blades;
}

FAMEBladeMove UAMEBladeTraceComponent::GetMove(bool bHeavy, bool bMovingHeavy, int32 Step) const
{
    check(Moveset);
    const auto& Moves = Moveset->GetChain(bHeavy);
    FAMEBladeMove Attack = Moves.IsValidIndex(Step) ? Moves[Step] : FAMEBladeMove();
    Attack.Damage *= Moveset->DamageScale;
    if (bMovingHeavy)
    {
        // Its own montage at its own speed, with the first heavy's damage and response.
        Attack.Clip = Moveset->MovingHeavyMontage;
        Attack.PlayRate = 1.f;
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
    const TArray<FAMEBlade> Blades = GetBlades(Attack.GetMontage());
    if (Blades.IsEmpty()) return TEXT("The moveset names no blade to trace");
    for (const FAMEBlade& Blade : Blades)
    {
        if (!FMath::IsFinite(Blade.Radius) || Blade.Radius <= 0.f) return TEXT("Blade radius must be finite and positive");
        if (!Mesh->DoesSocketExist(Blade.Start) || !Mesh->DoesSocketExist(Blade.End))
            return TEXT("A blade's socket is missing on the hidden mannequin");
    }
    if (const auto* Windup = GetWindup())
    {
        if (const TCHAR* Error = AMEMelee::GetClipError(Windup->Clip, Mesh, EAMEClipUse::Windup)) return Error;
    }
    return Attack.GetConfigurationError(Mesh);
}

bool UAMEBladeTraceComponent::CanBegin(
    UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy, int32 Step) const
{
    if (!GetOwner() || SwingAbility)
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected: no owner or another swing is active"));
        return false;
    }
    if (!Moveset) return false;
    const FAMEBladeMove Attack = GetMove(bHeavy, bMovingHeavy, Step);
    if (!GetOwner()->HasAuthority()) return Attack.GetMontage() != nullptr;
    if (!Melee || Melee->IsRecoveringFromHit()) return false;
    // The lock is focus, not exclusivity: the blade still hits whoever it reaches.
    if (!IAMECombatControls::IsLockedOnEnemy(Cast<APawn>(GetOwner()))) return false;
    if (Melee->IsGuardRaised() && !GetMatchingOpenedAttacker(bHeavy)) return false;
    if (!bHeavy)
    {
        const auto* Character = Cast<ACharacter>(GetOwner());
        const auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
        if (!Movement || !Movement->IsMovingOnGround() || Movement->IsCrouching()
            || (Step == 0 && Movement->Velocity.SizeSquared2D() > FMath::Square(LightWalkSpeedLimit)))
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
    bool bMovingHeavy, int32 Step)
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
    if (!Ability || !Movement || !CanBegin(ASC, bHeavy, bMovingHeavy, Step))
    {
        return false;
    }
    if (Melee)
    {
        Melee->CancelGuard();
        Melee->ReleaseReaction();
        Melee->StopRecoveryFacing();
    }
    if (Step == 0)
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
    Move = GetMove(bHeavy, bMovingHeavy, Step);
    bHeavySwing = bHeavy;
    bWindowOpened = false;
    SwingSoundedTo = -1.f;
    // CMC gives animation root motion precedence. The zero source holds movement until control is released.
    TSharedPtr<FRootMotionSource_ConstantForce> Hold = MakeShared<FRootMotionSource_ConstantForce>();
    // UE 5.8 FRootMotionSource::Matches uses InstanceName for server-to-owner ID matching.
    // At a combo join the old hold can still be pending removal when the new one is applied.
    Hold->InstanceName = FName(Ability->GetClass()->GetFName(), Step);
    Hold->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
    HoldSourceID = Movement->ApplyRootMotionSource(Hold);
    SwingMovement = Movement;
    SavedYawRate = Movement->RotationRate.Yaw;
    bSavedControllerYaw = Character->bUseControllerRotationYaw;
    Character->bUseControllerRotationYaw = false;
    Movement->RotationRate.Yaw = 0;
    SetComponentTickEnabled(true);
    if (!Character->HasAuthority()) return true;
    SwingBlades = GetBlades(Move.GetMontage());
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
    if (!GetOwner()->HasAuthority() || !Moveset) return;
    if (!SwingAbility)
    {
        // A button held at rest. It ticks only until the window makes it the heavy.
        if (Chain.HeldSince < 0.) SetComponentTickEnabled(false);
        else if (GetWorld()->GetTimeSeconds() - Chain.HeldSince >= Moveset->Windup.Window) StartHeldPress(true);
        return;
    }
    SoundSwing();
    // The windup and a join each end one ability to start another, so each step reads the swing afresh.
    if (auto* Attack = Cast<UAMEBladeAttackAbility>(SwingAbility.Get()))
    {
        if (Attack->WindupTask)
            Attack->AdvanceWindup();
        else if (Chain.HeldSince >= 0. && GetWorld()->GetTimeSeconds() - Chain.HeldSince >= Moveset->Windup.Window)
            DecideHeldPress(true);
    }
    if (auto* Attack = Cast<UAMEBladeAttackAbility>(SwingAbility.Get())) Attack->TryAdvanceChain();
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

void UAMEBladeTraceComponent::BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
    const UAMEBladeWindowNotifyState& Window)
{
    if (MatchesNotify(Mesh, Animation) && IsSwingPlaying())
    {
        // One ACF trace per edge of this strike: the moveset's blades, or the one line the strike names, such
        // as a kick's. Each window configures its own, so a kick can follow a cut in one move.
        TArray<FAMEBlade> Edges = SwingBlades;
        if (!Window.TraceStart.IsNone() && !Edges.IsEmpty())
        {
            Edges.SetNum(1);
            Edges[0].Start = Window.TraceStart;
            Edges[0].End = Window.TraceEnd;
        }
        // UE 5.8 AnimInstance::TriggerAnimNotifies begins each queued state once, including
        // intervals crossed within one update. ACF 4.6 keeps a hit list per trace, so two blades could each
        // report the same target: the strike's own list keeps it to one hit.
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade notify begin: %s"), *GetNameSafe(GetOwner()));
        StruckThisStrike.Reset();
        StrikeContact = Window.Contact;
        for (int32 Index = 0; Index < Edges.Num(); ++Index)
        {
            FTraceInfo Trace;
            Trace.StartSocket = Edges[Index].Start;
            Trace.EndSocket = Edges[Index].End;
            Trace.Radius = Edges[Index].Radius;
            SetTraceConfig(FName(BladeTraceName, Index + 1), Trace);
            StartSingleTrace(FName(BladeTraceName, Index + 1));
        }
        bWindowOpened = bWindowLive = true;
        SoundSwing(&Window);
    }
}

void UAMEBladeTraceComponent::SoundSwing(const UAMEBladeWindowNotifyState* Opened)
{
    const auto* Character = Cast<ACharacter>(GetOwner());
    const USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    const UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    if (!Melee || !Anim || SwingBlades.IsEmpty() || !IsSwingPlaying()) return;
    // The sound leads its window as the ribbon does, so the whoosh peaks as the blade arrives. A window that
    // opens sooner than that into the clip sounds as it opens.
    const float Position = Anim->Montage_GetPosition(Move.GetMontage());
    const float Lead = UAMEBladeTrailComponent::LeadSeconds * Move.PlayRate;
    for (const FAnimNotifyEvent& Event : Move.GetMontage()->Notifies)
    {
        const auto* Window = Cast<UAMEBladeWindowNotifyState>(Event.NotifyStateClass);
        const float Opens = Event.GetTriggerTime();
        if (!Window || Opens <= SwingSoundedTo) continue;
        if (Window != Opened && (Position < Opens - Lead || Position >= Opens)) continue;
        SwingSoundedTo = Opens;
        Melee->EmitSwing(Mesh->GetSocketLocation(Window->TraceStart.IsNone() ? SwingBlades[0].Start : Window->TraceStart));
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
    if (!IsSwingPlaying() || !bWindowLive || StruckThisStrike.Contains(Hit.GetActor())) return;
    const auto* Opened = GetMatchingOpenedAttacker(bHeavySwing);
    const bool bMatchingHit = Opened && Opened->GetAvatarActor() == Hit.GetActor();
    if (ApplyBladeHit(Hit))
    {
        StruckThisStrike.Add(Hit.GetActor());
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
    for (int32 Index = 0; Index < SwingBlades.Num(); ++Index) StopSingleTrace(FName(BladeTraceName, Index + 1));
    bWindowLive = false;
}

void UAMEBladeTraceComponent::ReleaseMovement(UGameplayAbility* Ability)
{
    if (!SwingAbility || SwingAbility != Ability)
    {
        return;
    }
    if (!GetOwner() || !GetOwner()->HasAuthority()) SetComponentTickEnabled(false);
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
    StruckThisStrike.Reset();
    // A swing that ends without handing over ends its chain and drops the presses still waiting.
    if (!bJoining) Chain = {};
}

void UAMEBladeTraceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    FinishSwing(SwingAbility);
    OnCollisionDetected.RemoveDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
    const auto* Character = Cast<ACharacter>(GetOwner());
    if (auto* Movement = Character ? Character->GetCharacterMovement() : nullptr;
        Movement && Movement->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
        Movement->ProcessRootMotionPostConvertToWorld.Unbind();
    Super::EndPlay(Reason);
}
