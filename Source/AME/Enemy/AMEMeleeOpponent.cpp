#include "AMEMeleeOpponent.h"

#include "AMEOpponentTask.h"
#include "../Combat/AMEEngineerMoveset.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEAttributeSet.h"
#include "../Core/AMEGameplayLibrary.h"
#include "../Core/AMEGameplayTags.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StateTreeComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "GameplayEffectExtension.h"
#include "Net/UnrealNetwork.h"
#include "StateTreeExecutionContext.h"

namespace
{
constexpr double MaxHeightDifference = 110.;
// Close frontal gate with allowance for the engineer's capsule radius.
constexpr double StrikeFacingDot = 0.82; // About 35 degrees either side of the committed facing.
constexpr double StrikeHeight = 65.;
constexpr float HitRecoveryTurnSpeed = 540.f;
constexpr float HitImpactTurnSpeed = 1200.f;
constexpr double BulkKnockbackFraction = 0.9;
const FName DaggerKnockbackName(TEXT("AMEDaggerKnockback"));
}

AAMEMeleeOpponent::AAMEMeleeOpponent()
{
    bReplicates = true;
    SetReplicateMovement(true);
    AutoPossessAI = EAutoPossessAI::Disabled;
    bUseControllerRotationYaw = false;

    GetMesh()->SetRelativeLocationAndRotation(FVector(0., 0., -88.), FRotator(0., -90., 0.));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    auto* Movement = GetCharacterMovement();
    Movement->bRunPhysicsWithNoController = true;
    Movement->bOrientRotationToMovement = true;
    Movement->RotationRate = FRotator(0., 540., 0.);
    Movement->MaxWalkSpeed = 220.f;

    AbilitySystem = CreateDefaultSubobject<UAMEAbilitySystemComponent>(TEXT("AbilitySystem"));
    AbilitySystem->TeamId = 1;
    Behavior = CreateDefaultSubobject<UStateTreeComponent>(TEXT("Behavior"));
    Behavior->SetStartLogicAutomatically(false);
}

UAbilitySystemComponent* AAMEMeleeOpponent::GetAbilitySystemComponent() const
{
    return AbilitySystem;
}

void AAMEMeleeOpponent::BeginPlay()
{
    AbilitySystem->bPreventDefeat = bPreventDefeat;
    Super::BeginPlay();
    if (!HasAuthority())
    {
        OnRep_Presentation();
        return;
    }

    const USkeletalMesh* Mesh = GetMesh()->GetSkeletalMeshAsset();
    const auto* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
    const auto IsCompatible = [Skeleton](const UAnimSequence* Clip)
    {
        return Skeleton && IsValid(Clip) && Clip->GetSkeleton() == Skeleton && Clip->GetPlayLength() > 0.f;
    };
    const UAnimSequence* Clips[] = { IdleAnimation.Get(), WalkAnimation.Get(), HitAnimation.Get(), DefeatAnimation.Get() };
    for (const UAnimSequence* Clip : Clips)
    {
        if (!IsCompatible(Clip))
        {
            UE_LOG(LogTemp, Error, TEXT("%s needs compatible idle, walk, hit and defeat animations"), *GetName());
            return;
        }
    }
    const bool bLegacyStrikeValid = IsCompatible(AttackAnimation) && StrikeTime > 0.f
        && StrikeTime <= AttackAnimation->GetPlayLength();
    if (!((!LightCombo.IsEmpty() || bLegacyStrikeValid)
        && ApproachDistance <= StrikeDistance && ApproachDistance <= AcquisitionRadius && RecoveryTime > 0.f))
    {
        UE_LOG(LogTemp, Error, TEXT("%s has invalid opponent timing or range defaults"), *GetName());
        return;
    }
    for (int32 Index = 0; Index < LightCombo.Num(); ++Index)
    {
        const auto& Step = LightCombo[Index];
        const auto* Clip = Step.Animation.Get();
        if (!IsCompatible(Clip) || !FMath::IsFinite(Clip->RateScale) || Clip->RateScale <= 0.f
            || !(Step.ContactTime > 0.f && Step.ContactTime <= Clip->GetPlayLength()
                && (Step.JoinTime == 0.f || (Index < LightCombo.Num() - 1
                    && Step.JoinTime > Step.ContactTime && Step.JoinTime <= Clip->GetPlayLength()))))
        {
            UE_LOG(LogTemp, Error, TEXT("%s has an invalid animation, contact or join at LightCombo[%d]"), *GetName(), Index);
            return;
        }
    }

    OnRep_Presentation();
    AbilitySystem->GetGameplayAttributeValueChangeDelegate(UAMEAttributeSet::GetHealthAttribute())
        .AddUObject(this, &AAMEMeleeOpponent::HealthChanged);
    Behavior->StartLogic();
}

void AAMEMeleeOpponent::EndPlay(const EEndPlayReason::Type Reason)
{
    AbilitySystem->GetGameplayAttributeValueChangeDelegate(UAMEAttributeSet::GetHealthAttribute()).RemoveAll(this);
    Super::EndPlay(Reason);
}

bool AAMEMeleeOpponent::IsLiveTarget(const APawn* Pawn) const
{
    const auto* OtherASC = UAMEAbilitySystemComponent::Find(Pawn);
    return OtherASC && OtherASC != AbilitySystem && OtherASC->TeamId != AbilitySystem->TeamId
        && OtherASC->GetVitals() && !OtherASC->IsDefeated() && Pawn->IsPlayerControlled() && !Pawn->IsHidden();
}

bool AAMEMeleeOpponent::Approach(double Now)
{
    if (Now < ReadyAt || (!bEngagePlayers && Presentation.Pose == EAMEOpponentPose::Hit && Now < AnimationEndsAt))
    {
        if (Now >= AnimationEndsAt)
            Show(EAMEOpponentPose::Idle);
        return false;
    }

    if (!UAMEGameplayLibrary::CanAttack(AbilitySystem))
    {
        Show(EAMEOpponentPose::Idle);
        return false;
    }

    const APawn* Pawn = FindTarget(AcquisitionRadius);
    if (!Pawn)
    {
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
    if (!bEngagePlayers)
        return nullptr;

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

bool AAMEMeleeOpponent::BeginAttack(double Now, int32 Step)
{
    Target.Reset();
    if (!UAMEGameplayLibrary::CanAttack(AbilitySystem) || (Step == 0 && Now < ReadyAt))
        return false;
    APawn* Pawn = FindTarget(Step == 0 ? ApproachDistance : StrikeDistance);
    if (!Pawn)
        return false;
    Target = Pawn;

    StopApproach();
    // Commit facing at windup. A sidestep can leave the strike arc before the impact sample.
    const FVector Direction = (Pawn->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
    if (!Direction.IsNearlyZero())
        SetActorRotation(Direction.Rotation());

    if (LightCombo.IsEmpty())
    {
        ImpactAt = Now + StrikeTime;
        AnimationEndsAt = Now + AttackAnimation->GetPlayLength();
    }
    else
    {
        const auto& Swing = LightCombo[Step];
        const auto* Clip = Swing.Animation.Get();
        const float EndTime = Swing.JoinTime > 0.f ? Swing.JoinTime : Clip->GetPlayLength();
        ImpactAt = Now + Swing.ContactTime / Clip->RateScale;
        AnimationEndsAt = Now + EndTime / Clip->RateScale;
    }
    ReadyAt = AnimationEndsAt + RecoveryTime;
    Show(EAMEOpponentPose::Attack, Step);
    return true;
}

bool AAMEMeleeOpponent::AdvanceAttack(double Now)
{
    if (Presentation.Pose != EAMEOpponentPose::Attack || !UAMEGameplayLibrary::CanAttack(AbilitySystem))
        return true;
    if (Now < ImpactAt)
        return false;

    if (APawn* Pawn = Target.Get())
    {
        Target.Reset(); // Consume before calling Core, which can synchronously trigger reactions.
        if (!IsLiveTarget(Pawn))
            return true;
        const FVector Origin = GetActorLocation();
        const FVector End = Pawn->GetActorLocation();
        const FVector Offset = End - Origin;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(A11OpponentStrike), false, this);
        Query.AddIgnoredActor(Pawn);
        if (Offset.SizeSquared2D() <= FMath::Square(StrikeDistance)
            && FMath::Abs(Offset.Z) <= StrikeHeight
            && FVector::DotProduct(GetActorForwardVector(), Offset.GetSafeNormal2D()) >= StrikeFacingDot
            && !GetWorld()->LineTraceTestByChannel(Origin, End, ECC_Visibility, Query))
        {
            const FHitResult Hit(Pawn, Cast<UPrimitiveComponent>(Pawn->GetRootComponent()), End,
                -Offset.GetSafeNormal());
            bool bDeflected;
            UAMEGameplayLibrary::ApplyMeleeHit(AbilitySystem, Hit, Damage, false, bDeflected);
            if (Presentation.Pose != EAMEOpponentPose::Attack)
                return true;
            if (bDeflected)
            {
                UAnimSequence* Recoil = DeflectAnimation ? DeflectAnimation.Get() : HitAnimation.Get();
                AnimationEndsAt = Now + Recoil->GetPlayLength();
                ReadyAt = FMath::Max(ReadyAt, AnimationEndsAt);
                Show(EAMEOpponentPose::Deflected);
                return true;
            }
        }
    }
    if (LightCombo.IsEmpty())
        return true;
    if (Now < AnimationEndsAt)
        return false;

    // Resolve the crossed contact before a crossed join. Start the next read on this tick.
    const int32 Next = Presentation.Step + 1;
    return !LightCombo.IsValidIndex(Next) || !BeginAttack(Now, Next);
}

bool AAMEMeleeOpponent::Recover(double Now)
{
    if (Now >= AnimationEndsAt)
        Show(EAMEOpponentPose::Idle);
    return Now >= ReadyAt && !AbilitySystem->HasMatchingGameplayTag(AMETags::HeavyPunish)
        && !AbilitySystem->HasMatchingGameplayTag(AMETags::LightPunish);
}

void AAMEMeleeOpponent::StopApproach()
{
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
}

void AAMEMeleeOpponent::HealthChanged(const FOnAttributeChangeData& Data)
{
    // At the practice floor GAS still reports the incoming damage modifier.
    const bool bHitAtFloor = AbilitySystem->bPreventDefeat && Data.NewValue == 1.f && Data.GEModData
        && Data.GEModData->EvaluatedData.ModifierOp == EGameplayModOp::Additive
        && Data.GEModData->EvaluatedData.Magnitude < 0.f;
    if (Data.NewValue >= Data.OldValue && !bHitAtFloor)
        return;

    StopApproach();
    Target.Reset();
    RecoveryAttacker.Reset();
    bTurnOnImpact = false;
    if (Data.NewValue <= 0.f)
    {
        Behavior->StopLogic(TEXT("Opponent defeated"));
        Show(EAMEOpponentPose::Defeated);
        return;
    }

    UAnimSequence* HitReaction = nullptr;
    if (Data.GEModData)
    {
        const auto& Spec = Data.GEModData->EffectSpec;
        const auto Context = Spec.GetContext();
        auto* Source = Context.GetSourceObject();
        const auto* Response = Cast<UAMEMeleeImpactResponse>(Source);
        const FName Name = Response ? Response->Reaction : NAME_None;
        const auto Usable = [this](UAnimSequence* Clip) -> UAnimSequence*
        {
            return IsValid(Clip) && Clip->GetSkeleton() == HitAnimation->GetSkeleton()
                && Clip->GetPlayLength() > 0.f && FMath::IsFinite(Clip->RateScale) && Clip->RateScale > 0.f
                ? Clip : nullptr;
        };
        EAMEMeleeRecoil Recoil;
        if (UAMEGameplayLibrary::GetMeleeRecoil(Spec, Recoil))
        {
            RecoveryAttacker = Context.GetEffectCauser();
            bTurnOnImpact = Response && Response->bTurnToAttackerOnImpact;
            if (const auto* Override = Name.IsNone() ? nullptr : DirectionalHitReactionOverrides.Find(Name))
                HitReaction = Usable(Override->Clips.FindRef(Recoil).Get());
            if (!HitReaction)
                HitReaction = Usable(DirectionalHitReactions.FindRef(Recoil).Get());
        }
        else if (!Name.IsNone())
            HitReaction = Usable(HitReactionsByName.FindRef(Name).Get());
        else if (auto* Move = Cast<UAnimMontage>(Source))
            HitReaction = Usable(HitReactionsByMontage.FindRef(Move).Get());
    }

    // Preserve the existing interruption and recovery timing when swapping the visual.
    const double Now = GetWorld()->GetTimeSeconds();
    AnimationEndsAt = Now + HitAnimation->GetPlayLength();
    ReadyAt = FMath::Max(ReadyAt, AnimationEndsAt);
    if (!bEngagePlayers && HitReaction)
        AnimationEndsAt = Now + HitReaction->GetPlayLength() / HitReaction->RateScale;
    HitTurnStartsAt = bTurnOnImpact ? Now : FMath::Lerp(Now, AnimationEndsAt, 0.5);
    bAwaitingKnockbackTravel = !bTurnOnImpact && RecoveryAttacker.IsValid();
    Show(EAMEOpponentPose::Hit, 0, HitReaction);
}

bool AAMEMeleeOpponent::IsInBulkKnockbackTravel()
{
    const auto Source = GetCharacterMovement()->GetRootMotionSource(DaggerKnockbackName);
    if (!Source || Source->GetScriptStruct() != FRootMotionSource_MoveToDynamicForce::StaticStruct()
        || Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished)
        || Source->Status.HasFlag(ERootMotionSourceStatusFlags::MarkedForRemoval))
        return false;

    // CMC's MoveToDynamicForce maps curve values along the post-cap StartLocation-to-TargetLocation path.
    const auto& Travel = static_cast<const FRootMotionSource_MoveToDynamicForce&>(*Source);
    float Peak = 1.f;
    if (Travel.TimeMappingCurve)
    {
        float Minimum;
        Travel.TimeMappingCurve->GetValueRange(Minimum, Peak);
    }
    const FVector Path = Travel.TargetLocation - Travel.StartLocation;
    const FVector Moved = GetActorLocation() - Travel.StartLocation;
    return Moved.X * Path.X + Moved.Y * Path.Y < BulkKnockbackFraction * Peak * Path.SizeSquared2D();
}

void AAMEMeleeOpponent::TurnDuringHitRecovery(double Now, float DeltaSeconds)
{
    if (Presentation.Pose != EAMEOpponentPose::Hit || Now <= HitTurnStartsAt)
        return;

    const auto* Attacker = RecoveryAttacker.Get();
    const auto* AttackerASC = UAMEAbilitySystemComponent::Find(Attacker);
    if (!AttackerASC || AttackerASC->IsDefeated())
        return;
    if (bAwaitingKnockbackTravel && IsInBulkKnockbackTravel())
    {
        HitTurnStartsAt = Now;
        // Keep enough recovery time for the full shortest-arc turn even after a capped or interrupted shove.
        const double TurnEndsAt = Now + 180. / HitRecoveryTurnSpeed;
        AnimationEndsAt = FMath::Max(AnimationEndsAt, TurnEndsAt);
        ReadyAt = FMath::Max(ReadyAt, TurnEndsAt);
        return;
    }
    bAwaitingKnockbackTravel = false;
    const double TurnSeconds = FMath::Min(Now, AnimationEndsAt) - FMath::Max(Now - DeltaSeconds, HitTurnStartsAt);
    if (TurnSeconds <= 0.)
        return;

    const FVector Toward = (Attacker->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
    if (!Toward.IsNearlyZero())
    {
        const auto Current = GetActorRotation();
        const float TurnSpeed = bTurnOnImpact ? HitImpactTurnSpeed : HitRecoveryTurnSpeed;
        const double Yaw = FMath::FixedTurn(Current.Yaw, Toward.Rotation().Yaw, TurnSpeed * TurnSeconds);
        if (!FMath::IsNearlyEqual(Current.Yaw, Yaw))
            SetActorRotation(FRotator(Current.Pitch, Yaw, Current.Roll));
    }
}

void AAMEMeleeOpponent::Show(EAMEOpponentPose Pose, int32 Step, UAnimSequence* HitReaction)
{
    if (Presentation.Pose == Pose && Presentation.Step == Step && Pose != EAMEOpponentPose::Hit)
        return;

    Presentation.Pose = Pose;
    Presentation.Step = Step;
    Presentation.HitReaction = HitReaction;
    Presentation.StartedAt = GetWorld()->GetTimeSeconds();
    ++Presentation.Revision; // Consecutive dagger hits can replay the same clip on clients.
    OnRep_Presentation();
    ForceNetUpdate();
}

void AAMEMeleeOpponent::OnRep_Presentation()
{
    UAnimSequence* Clip = nullptr;
    bool bLoop = false;
    switch (Presentation.Pose)
    {
    case EAMEOpponentPose::Idle: Clip = IdleAnimation; bLoop = true; break;
    case EAMEOpponentPose::Walk: Clip = WalkAnimation; bLoop = true; break;
    case EAMEOpponentPose::Attack:
        Clip = LightCombo.IsValidIndex(Presentation.Step) ? LightCombo[Presentation.Step].Animation : AttackAnimation;
        break;
    case EAMEOpponentPose::Hit: Clip = Presentation.HitReaction ? Presentation.HitReaction : HitAnimation; break;
    case EAMEOpponentPose::Deflected: Clip = DeflectAnimation ? DeflectAnimation : HitAnimation; break;
    case EAMEOpponentPose::Defeated: Clip = DefeatAnimation; break;
    }
    if (Clip)
    {
        GetMesh()->PlayAnimation(Clip, bLoop);
        if (!HasAuthority() && Presentation.Pose == EAMEOpponentPose::Attack && !LightCombo.IsEmpty())
        {
            if (const auto* GameState = GetWorld()->GetGameState())
            {
                const double Elapsed = GameState->GetServerWorldTimeSeconds() - Presentation.StartedAt;
                const double Position = FMath::Clamp(Elapsed * Clip->RateScale, 0., double(Clip->GetPlayLength()));
                GetMesh()->SetPosition(Position, false);
            }
        }
    }
}

void AAMEMeleeOpponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AAMEMeleeOpponent, Presentation);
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
    Opponent.TurnDuringHitRecovery(Now, DeltaTime);
    bool bComplete = false;
    switch (Context.GetInstanceData(*this).Phase)
    {
    case EAMEOpponentPhase::Approach: bComplete = Opponent.Approach(Now); break;
    case EAMEOpponentPhase::Attack: bComplete = Opponent.AdvanceAttack(Now); break;
    case EAMEOpponentPhase::Recover: bComplete = Opponent.Recover(Now); break;
    }
    return bComplete ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Running;
}
