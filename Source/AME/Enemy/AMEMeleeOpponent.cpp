#include "AMEMeleeOpponent.h"

#include "AMEOpponentAnimInstance.h"
#include "AMEOpponentTask.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEBladeAttackAbility.h"
#include "../Core/AMEBladeTraceComponent.h"
#include "../Core/AMEGameplayLibrary.h"
#include "../Core/AMEGameplayTags.h"
#include "../Core/AMEMeleeComponent.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/UnrealNetwork.h"
#include "StateTreeExecutionContext.h"

namespace
{
constexpr double MaxHeightDifference = 110.;
constexpr float BlockTurnSeconds = .15f;
// It lines a swing up on its target during the windup, at the rate a locked-on player's body turns.
constexpr float WindupTurnSpeed = 720.f;
// Play-time choices for every opponent. They outlast a play session and reset with the process.
TOptional<bool> DrillChoice[static_cast<int32>(EAMEOpponentDrill::Count)];
TOptional<EAMEOpponentAttacks> AttacksChoice;
const TCHAR* const AttackNames[] = { TEXT("lights"), TEXT("heavies"), TEXT("mix") };
}

AAMEMeleeOpponent::AAMEMeleeOpponent()
{
    bReplicates = true;
    SetReplicateMovement(true);
    AutoPossessAI = EAutoPossessAI::Disabled;
    bUseControllerRotationYaw = false;

    GetMesh()->SetRelativeLocationAndRotation(FVector(0., 0., -88.), FRotator(0., -90., 0.));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    // The blade trace reads sockets off this mesh on the server whether or not it is on screen.
    GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    GetMesh()->bEnableUpdateRateOptimizations = false;
    GetMesh()->SetAnimInstanceClass(UAMEOpponentAnimInstance::StaticClass());

    auto* Movement = GetCharacterMovement();
    Movement->bRunPhysicsWithNoController = true;
    Movement->bOrientRotationToMovement = true;
    Movement->RotationRate = FRotator(0., 540., 0.);
    Movement->MaxWalkSpeed = 220.f;

    AbilitySystem = CreateDefaultSubobject<UAMEAbilitySystemComponent>(TEXT("AbilitySystem"));
    AbilitySystem->TeamId = 1;
    LightAbility = UAMEBladeLightAttack::StaticClass();
    AbilitySystem->StartupAbilities.Add(LightAbility);
    HeavyAbility = UAMEBladeHeavyAttack::StaticClass();
    AbilitySystem->StartupAbilities.Add(HeavyAbility);
    Melee = CreateDefaultSubobject<UAMEMeleeComponent>(TEXT("Melee"));
    Blade = CreateDefaultSubobject<UAMEBladeTraceComponent>(TEXT("Blade"));
    Behavior = CreateDefaultSubobject<UStateTreeComponent>(TEXT("Behavior"));
    Behavior->SetStartLogicAutomatically(false);

    DaggerRight = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DaggerRight"));
    DaggerLeft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DaggerLeft"));
    DaggerRight->SetupAttachment(GetMesh(), TEXT("hand_r"));
    DaggerLeft->SetupAttachment(GetMesh(), TEXT("hand_l"));
    for (UStaticMeshComponent* Dagger : { DaggerRight.Get(), DaggerLeft.Get() })
    {
        Dagger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Dagger->SetGenerateOverlapEvents(false);
        Dagger->SetCanEverAffectNavigation(false);
    }
}

UAbilitySystemComponent* AAMEMeleeOpponent::GetAbilitySystemComponent() const
{
    return AbilitySystem;
}

void AAMEMeleeOpponent::BeginPlay()
{
    if (!Cast<UAMEOpponentAnimInstance>(GetMesh()->GetAnimInstance()))
        GetMesh()->SetAnimInstanceClass(UAMEOpponentAnimInstance::StaticClass());
    Super::BeginPlay();
    Melee->OnPresentationChanged.AddUObject(this, &AAMEMeleeOpponent::RefreshAnimation);
    RefreshAnimation();
    if (!HasAuthority())
        return;

    const auto* Mesh = GetMesh();
    const UAnimSequence* Clips[] = { IdleAnimation.Get(), WalkAnimation.Get(), DefeatAnimation.Get() };
    for (const UAnimSequence* Clip : Clips)
    {
        if (const TCHAR* Error = AMEMelee::GetClipError(Clip, Mesh, EAMEClipUse::Pose))
        {
            UE_LOG(LogAMECombat, Error, TEXT("%s idle, walk or defeat animation: %s"), *GetName(), Error);
            return;
        }
    }
    // The swings, the guard's clips and the hit reactions are checked where they are used, in the shared
    // components.
    if (!Blade->Moveset || Blade->Moveset->LightChain.IsEmpty() || !Melee->Reactions || !LightAbility
        || ApproachDistance > AcquisitionRadius || RecoveryTime <= 0.f)
    {
        UE_LOG(LogAMECombat, Error, TEXT("%s needs a moveset with a light chain, a hit reaction set and valid ranges"),
            *GetName());
        return;
    }

    Melee->OnStruck.AddUObject(this, &AAMEMeleeOpponent::Struck);
    AbilitySystem->OnDefeated.AddDynamic(this, &AAMEMeleeOpponent::Defeated);
    Behavior->StartLogic();
    ShowDrill();
}

void AAMEMeleeOpponent::EndPlay(const EEndPlayReason::Type Reason)
{
    AbilitySystem->OnDefeated.RemoveDynamic(this, &AAMEMeleeOpponent::Defeated);
    Melee->OnPresentationChanged.RemoveAll(this);
    Melee->OnStruck.RemoveAll(this);
    Super::EndPlay(Reason);
}

bool AAMEMeleeOpponent::IsLiveTarget(const APawn* Pawn) const
{
    return AbilitySystem->IsLiveEnemy(UAMEAbilitySystemComponent::Find(Pawn)) && Pawn->IsPlayerControlled()
        && !Pawn->IsHidden();
}

bool AAMEMeleeOpponent::Approach(double Now)
{
    // A reaction or a struck guard holds it where it stands.
    const APawn* Pawn = Melee->IsReacting() || Melee->GetGuardPhase() == EAMEGuardPhase::Hit || Now < ReadyAt
        || !UAMEGameplayLibrary::CanAttack(AbilitySystem) ? nullptr : FindTarget(AcquisitionRadius);
    if (!Pawn)
    {
        StopApproach();
        Show(EAMEOpponentPose::Idle);
        return false;
    }
    const FVector Offset = Pawn->GetActorLocation() - GetActorLocation();
    if (Offset.SizeSquared2D() <= FMath::Square(ApproachDistance))
        return true;

    Show(EAMEOpponentPose::Walk);
    AddMovementInput(Offset.GetSafeNormal2D());
    return false;
}

APawn* AAMEMeleeOpponent::FindTarget(float Radius) const
{
    return IsDrill(EAMEOpponentDrill::Engage) ? FindPlayer(Radius) : nullptr;
}

APawn* AAMEMeleeOpponent::FindPlayer(float Radius) const
{
    APawn* Best = nullptr;
    double BestDistance = FMath::Square(static_cast<double>(Radius));
    for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        APawn* Candidate = It->IsValid() ? It->Get()->GetPawn() : nullptr;
        if (!IsLiveTarget(Candidate))
            continue;

        const FVector Offset = Candidate->GetActorLocation() - GetActorLocation();
        const double Distance = Offset.SizeSquared2D();
        if (Distance <= BestDistance && FMath::Abs(Offset.Z) <= MaxHeightDifference)
        {
            Best = Candidate;
            BestDistance = Distance;
        }
    }

    return Best;
}

void AAMEMeleeOpponent::PressAttack()
{
    // The same press a player makes, light or heavy at any chain position. The shared attack abilities and
    // their press buffer do the rest.
    const EAMEOpponentAttacks Weights = GetAttacks();
    const bool bHeavy = HeavyAbility && Weights != EAMEOpponentAttacks::Lights
        && (Weights == EAMEOpponentAttacks::Heavies || FMath::FRand() < HeavyChance);
    IAMECombatControls::PressAttack(this, bHeavy ? EAMEAttackPress::Heavy : EAMEAttackPress::Light,
        bHeavy ? HeavyAbility : LightAbility);
}

bool AAMEMeleeOpponent::BeginAttack(double Now)
{
    if (Melee->IsReacting() || Now < ReadyAt || !FindTarget(ApproachDistance))
        return false;
    StopApproach();
    Show(EAMEOpponentPose::Idle);
    PressAttack();
    return Blade->IsSwinging();
}

bool AAMEMeleeOpponent::AdvanceAttack(double Now, float DeltaSeconds)
{
    if (!Blade->IsSwinging())
    {
        ReadyAt = Now + RecoveryTime;
        return true;
    }
    const APawn* Pawn = FindTarget(AcquisitionRadius);
    if (!Pawn)
        return false;
    // It keeps pressing while it has a target, as a player working through a chain does.
    PressAttack();
    if (Blade->IsWindingUp())
    {
        // Commit facing by contact. A sidestep after the blade is live leaves the swing behind.
        const FVector Toward = (Pawn->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
        const FRotator Current = GetActorRotation();
        if (!Toward.IsNearlyZero())
            SetActorRotation(FRotator(Current.Pitch, FMath::FixedTurn(static_cast<float>(Current.Yaw),
                static_cast<float>(Toward.Rotation().Yaw), WindupTurnSpeed * DeltaSeconds), Current.Roll));
    }
    return false;
}

bool AAMEMeleeOpponent::Recover(double Now)
{
    Show(EAMEOpponentPose::Idle);
    return Now >= ReadyAt && !Melee->IsReacting() && !IsOpened();
}

void AAMEMeleeOpponent::StopApproach()
{
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
}

bool AAMEMeleeOpponent::InterruptForReaction()
{
    StopApproach();
    return true;
}

bool AAMEMeleeOpponent::IsOpened() const
{
    return AbilitySystem->HasMatchingGameplayTag(AMETags::HeavyPunish)
        || AbilitySystem->HasMatchingGameplayTag(AMETags::LightPunish);
}

void AAMEMeleeOpponent::HoldGuard()
{
    // The same intent a player's guard button gives. A counter opening keeps the guard down until it is spent
    // or expires.
    const bool bParry = IsDrill(EAMEOpponentDrill::Parry);
    Melee->SetDeflectsEverything(bParry);
    Melee->SetGuardHeld(
        (bParry || IsDrill(EAMEOpponentDrill::Guard)) && !Blade->IsSwinging() && !IsOpened() && !Melee->IsReacting());
}

bool AAMEMeleeOpponent::IsDrill(EAMEOpponentDrill Switch) const
{
    const bool bPlaced[] = { bEngagePlayers, bGuardEverything, bParryEverything };
    return DrillChoice[static_cast<int32>(Switch)].Get(bPlaced[static_cast<int32>(Switch)]);
}

EAMEOpponentAttacks AAMEMeleeOpponent::GetAttacks() const
{
    return AttacksChoice.Get(Attacks);
}

FString AAMEMeleeOpponent::DescribeDrill(UWorld* World)
{
    // UE 5.8 TActorIterator asserts on a null world.
    if (!World) return FString();
    TActorIterator<AAMEMeleeOpponent> First(World);
    if (!First) return FString();
    const auto State = [&First](EAMEOpponentDrill Switch) { return First->IsDrill(Switch) ? TEXT("ON") : TEXT("off"); };
    return FString::Printf(
        TEXT("Opponent    [  attacks you: %s     =  with: %s     ]  guards: %s     '  parries: %s     \\  nobody can be defeated: %s"),
        State(EAMEOpponentDrill::Engage), AttackNames[static_cast<int32>(First->GetAttacks())], State(EAMEOpponentDrill::Guard),
        State(EAMEOpponentDrill::Parry), UAMEAbilitySystemComponent::IsDefeatOff() ? TEXT("ON") : TEXT("off"));
}

void AAMEMeleeOpponent::ShowDrill() const
{
    const FString Text = DescribeDrill(GetWorld());
    UE_LOG(LogAMECombat, Log, TEXT("%s"), *Text);
    if (GEngine) GEngine->AddOnScreenDebugMessage(static_cast<uint64>(GetTypeHash(StaticClass())), 6.f, FColor::Yellow, Text);
}

void AAMEMeleeOpponent::SwitchDrill(UWorld* World, EAMEOpponentDrill Switch, const TArray<FString>& Args)
{
    TActorIterator<AAMEMeleeOpponent> First(World);
    auto& Choice = DrillChoice[static_cast<int32>(Switch)];
    Choice = Args.IsEmpty() ? !(First ? First->IsDrill(Switch) : Choice.Get(false)) : Args[0].ToBool();
    if (First) First->ShowDrill();
}

void AAMEMeleeOpponent::SwitchAttacks(UWorld* World, const TArray<FString>& Args)
{
    TActorIterator<AAMEMeleeOpponent> First(World);
    // A name picks that choice. Without one it steps to the next.
    int32 Next = (static_cast<int32>(First ? First->GetAttacks() : AttacksChoice.Get(EAMEOpponentAttacks::Mix)) + 1) % 3;
    for (int32 Index = 0; Index < 3 && !Args.IsEmpty(); ++Index)
    {
        if (Args[0].Equals(AttackNames[Index], ESearchCase::IgnoreCase)) Next = Index;
    }
    AttacksChoice = static_cast<EAMEOpponentAttacks>(Next);
    if (First) First->ShowDrill();
}

namespace
{
FAutoConsoleCommandWithWorldAndArgs DrillCommands[] = {
    { TEXT("AME.Opponent.Engage"), TEXT("Switch whether opponents attack players. Optional 0 or 1."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        { AAMEMeleeOpponent::SwitchDrill(World, EAMEOpponentDrill::Engage, Args); }) },
    { TEXT("AME.Opponent.Guard"), TEXT("Switch whether opponents hold a guard. Optional 0 or 1."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        { AAMEMeleeOpponent::SwitchDrill(World, EAMEOpponentDrill::Guard, Args); }) },
    { TEXT("AME.Opponent.Parry"), TEXT("Switch whether opponents deflect every strike they guard. Optional 0 or 1."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        { AAMEMeleeOpponent::SwitchDrill(World, EAMEOpponentDrill::Parry, Args); }) },
    { TEXT("AME.Opponent.Attacks"), TEXT("Step opponents through lights, heavies and the mix. Optional lights, heavies or mix."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        { AAMEMeleeOpponent::SwitchAttacks(World, Args); }) },
};
}

void AAMEMeleeOpponent::Struck(const FAMEMeleeContact& Contact)
{
    // A guard squares up to its attacker at once.
    if (Contact.Outcome != EAMEContactOutcome::Clean)
        Melee->TurnToFace(Contact.Attacker, BlockTurnSeconds);
}

void AAMEMeleeOpponent::Defeated(AActor* Avatar)
{
    Behavior->StopLogic(TEXT("Opponent defeated"));
    StopApproach();
    Show(EAMEOpponentPose::Defeated);
}

void AAMEMeleeOpponent::Show(EAMEOpponentPose InPose)
{
    if (Pose == InPose)
        return;
    Pose = InPose;
    RefreshAnimation();
    ForceNetUpdate();
}

void AAMEMeleeOpponent::RefreshAnimation()
{
    // The base pose. Swings and hit reactions are montages on the slot above it.
    const UAnimSequenceBase* Clip = nullptr;
    bool bLoop = false;
    float Position = 0.f;
    double StartedAt = 0.;
    if (Pose == EAMEOpponentPose::Defeated)
        Clip = DefeatAnimation;
    else if (Pose == EAMEOpponentPose::Walk)
    {
        Clip = WalkAnimation;
        bLoop = true;
    }
    else if (const auto* Guard = Melee->GetGuardClip(Position, StartedAt, bLoop))
        Clip = Guard;
    else
    {
        Clip = IdleAnimation;
        bLoop = true;
    }

    // The shared moveset's guard clips are montages. This rig plays the sequence inside one.
    auto* Sequence = AMEMelee::GetSequence(const_cast<UAnimSequenceBase*>(Clip), Position);
    auto* Anim = Cast<UAMEOpponentAnimInstance>(GetMesh()->GetAnimInstance());
    if (!Sequence || !Anim || (ShownClip == Clip && ShownStartedAt == StartedAt))
        return;
    ShownClip = Clip;
    ShownStartedAt = StartedAt;
    Anim->Play(Sequence, bLoop, bLoop ? PoseBlendSeconds : ActionBlendSeconds, Position);
}

void AAMEMeleeOpponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AAMEMeleeOpponent, Pose);
}

EStateTreeRunStatus FAMEOpponentTask::EnterState(FStateTreeExecutionContext& Context,
    const FStateTreeTransitionResult& Transition) const
{
    // The UE 5.8 StateTreeComponent constructs the execution context with its owning actor.
    auto* Opponent = Cast<AAMEMeleeOpponent>(Context.GetOwner());
    if (!Opponent || !Opponent->HasAuthority())
        return EStateTreeRunStatus::Failed;
    const EAMEOpponentPhase Phase = Context.GetInstanceData(*this).Phase;
    if (Phase == EAMEOpponentPhase::Attack && !Opponent->BeginAttack(Opponent->GetWorld()->GetTimeSeconds()))
        return EStateTreeRunStatus::Succeeded;
    return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FAMEOpponentTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
    auto& Opponent = *CastChecked<AAMEMeleeOpponent>(Context.GetOwner());
    const double Now = Opponent.GetWorld()->GetTimeSeconds();
    Opponent.HoldGuard();
    bool bComplete = false;
    switch (Context.GetInstanceData(*this).Phase)
    {
    case EAMEOpponentPhase::Approach: bComplete = Opponent.Approach(Now); break;
    case EAMEOpponentPhase::Attack: bComplete = Opponent.AdvanceAttack(Now, DeltaTime); break;
    case EAMEOpponentPhase::Recover: bComplete = Opponent.Recover(Now); break;
    }
    return bComplete ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}
