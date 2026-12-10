#include "AMEWeaponArmsAnimInstance.h"

#include "../Core/AMEBladeTraceComponent.h"
#include "AMECombatLockOnComponent.h"
#include "AMEWeaponStanceComponent.h"
#include "AMEWeaponStanceData.h"
#include "Animation/AnimClassInterface.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/BlendSpace.h"
#include "AnimNodes/AnimNode_BlendSpacePlayer.h"
#include "BlendStack/AnimNode_BlendStack.h"
#include "BoneControllers/AnimNode_OffsetRootBone.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    constexpr float WalkSpeed = 200.f;
    constexpr float JogSpeed = 500.f;

    TAutoConsoleVariable<int32> CVarForwardJogSync(TEXT("ame.Jog.SyncForward"), 0,
        TEXT("Equipped forward jog A/B. 0: original timing. 1: follow GASP stride phase."));

    TOptional<float> GetForwardJogFootPhase(const UAnimInstance& Locomotion)
    {
        static const FName PhaseCurve(TEXT("phase"));
        const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(Locomotion.GetClass());
        if (!AnimClass) return {};

        const FAnimNode_BlendStack_Standalone* ActiveStack = nullptr;
        for (const FStructProperty* Property : AnimClass->GetAnimNodeProperties())
        {
            if (!Property->Struct->IsChildOf(FAnimNode_BlendStack_Standalone::StaticStruct())) continue;
            const auto* Stack = Property->ContainerPtrToValuePtr<FAnimNode_BlendStack_Standalone>(&Locomotion);
            const float Weight = Stack->GetCachedBlendWeight();
            if (Weight > UE_KINDA_SMALL_NUMBER && (!ActiveStack || Weight > ActiveStack->GetCachedBlendWeight()))
                ActiveStack = Stack;
        }
        const auto* Sequence = ActiveStack ? Cast<UAnimSequenceBase>(ActiveStack->GetAnimAsset()) : nullptr;
        if (!Sequence || !Sequence->HasCurveData(PhaseCurve)) return {};
        const float Time = ActiveStack->GetCurrentAssetTime();
        // GASP's phase curve alternates between +1 (left) and -1 (right). Its slope identifies the half stride.
        constexpr float SlopeSampleSeconds = .001f;
        const float Earlier = Sequence->EvaluateCurveData(PhaseCurve, FAnimExtractContext(FMath::Max(0.f, Time - SlopeSampleSeconds)));
        const float Later = Sequence->EvaluateCurveData(PhaseCurve, FAnimExtractContext(FMath::Min(Sequence->GetPlayLength(), Time + SlopeSampleSeconds)));
        if (FMath::IsNearlyEqual(Earlier, Later)) return {};
        const float Signal = FMath::Clamp(Sequence->EvaluateCurveData(PhaseCurve, FAnimExtractContext(Time)), -1.f, 1.f);
        const float SinceLeft = Later > Earlier ? .5f + .25f * (1.f + Signal) : .25f * (1.f - Signal);
        constexpr float LeftPlantPhase = .225f / .8f;
        return FMath::Frac(LeftPlantPhase + SinceLeft + (ActiveStack->GetMirror() ? .5f : 0.f));
    }

    float IdlePoseBlendAtSpeed(float Speed)
    {
        return 1.f - FMath::SmoothStep(0.f, WalkSpeed, Speed);
    }

    bool UsesGaspJog(const UAMEWeaponStanceData& Stance)
    {
        return !Stance.ArmedJogBlendSpace && Stance.ArmedRunWeight == 0.f;
    }

    float JogBlendAtSpeed(float Speed)
    {
        // GASP's 300 cm/s backpedal must reach the same jog endpoint as its 500 cm/s forward gait.
        return FMath::SmoothStep(WalkSpeed, JogSpeed * .58f, Speed);
    }

    float FacingRelativeDirection(const APawn& Pawn, const FVector& Velocity)
    {
        const double Forward = FVector::DotProduct(Velocity, Pawn.GetActorForwardVector());
        const double Right = FVector::DotProduct(Velocity, Pawn.GetActorRightVector());
        return FMath::RadiansToDegrees(FMath::Atan2(Right, Forward));
    }
}

void UAMEWeaponArmsAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    PawnOwner = TryGetPawnOwner();
    ArmedJogBlendSpace = DefaultArmedJogBlendSpace;
    ArmedJogBlendWeight = JogProgress = 0.f;
    ArmedJogDirection = 0.f;
    ArmedWalkBlendSpace = LockedWalkArmBlendSpace = nullptr;
    ArmedWalkDirection = ArmedWalkBlendWeight = WalkProgress = LockedWalkReadyArmBlend = 0.f;
    LocomotionStopIdleSequence = nullptr;
    LocomotionStopIdleBlend = LocomotionIdleContextBlend = LocomotionIdleContextProgress = 0.f;
    ArmedIdleLegBlend = IdleForwardArmBlend = IdleForwardArmPhase = 0.f;
    StandingPoseStance.Reset();
    StandingPoseBlend = 0.f;
    LockFacingPoseWeight = 0.f;
    bHeldLockFacingPose = bSeedGaspFacing = false;
    GuardOverlaySequence = nullptr;
    bGuardOverlayLoop = bGuardOverlayRestart = false;
    GuardOverlayPhaseStartedAt = -1.;
    GuardOverlayWeight = GuardTorsoWeight = GuardBodyWeight = 0.f;
    MovingTransferBlend = WalkLowerBodyGaitBlend = StowBodyBlend = StowHeadBlend = StowHeadProgress = 0.f;
    StowLegBlend = ArmDestinationGaitBlend = ArmReachBlendSeconds = 0.f;
    LeftArmReturnSeconds = RightArmReturnSeconds = 0.f;
    bLeftArmAtDestination = bRightArmAtDestination = false;
    IdleReturn.SetBlendOption(EAlphaBlendOption::Linear);
    if (!IsAnyMontagePlaying()) ArmMontagesEnded();
    else if (TorsoLayerWeight == 0.f) ArmMontageStarted(GetCurrentActiveMontage());
    OnMontageStarted.AddUniqueDynamic(this, &ThisClass::ArmMontageStarted);
    // UE 5.8 AnimInstance.cpp broadcasts this after removing the last blended-out instance.
    OnAllMontageInstancesEnded.AddUniqueDynamic(this, &ThisClass::ArmMontagesEnded);
}

void UAMEWeaponArmsAnimInstance::ArmMontageStarted(UAnimMontage* Montage)
{
    if (!ArmedGait || Montage != ArmedGait->ArmedMontage)
    {
        ArmedGait = nullptr;
        if (TorsoLayerWeight == 0.f) ArmLayerWeight = 1.f;
    }
    TorsoLayerWeight = 1.f;
    TransferArmStart = ArmLayerWeight;
    SelectorStart = IdlePoseBlend;
    IncomingMontage = Montage;
}

void UAMEWeaponArmsAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    UpdateArmedWeight(DeltaSeconds, false);
    UpdateArmedWalk(DeltaSeconds);
    UpdateArmedJog(DeltaSeconds);
    UpdateTransferPose(DeltaSeconds);
    UpdateRootFacing(DeltaSeconds);
    UpdateGuardOverlay(DeltaSeconds);
}

void UAMEWeaponArmsAnimInstance::UpdateRootFacing(float DeltaSeconds)
{
    HitFacingWeight = 0.f;
    const auto* Character = Cast<ACharacter>(PawnOwner.Get());
    const auto* Blade = Character ? Character->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    const UAMEMeleeComponent* Melee = Blade ? UAMEMeleeComponent::Find(Character) : nullptr;
    if (!Melee) return;

    const auto* Mesh = GetSkelMeshComponent();
    auto* Anim = Mesh->GetAnimInstance();
    if (Melee->GetReactionMontageID() == INDEX_NONE)
    {
        const auto* Lock = Character->FindComponentByClass<UAMECombatLockOnComponent>();
        const auto* Movement = Character->GetCharacterMovement();
        const auto* Active = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
        const bool bCanHandoff = Movement->IsMovingOnGround();
        const bool bHold = bCanHandoff && Lock && Lock->GetLiveLockedTarget()
            && (!Active || (Blade->Moveset && Blade->Moveset->IsAttackMontage(Active)));
        // Keep the composed heading for the evaluation that seeds GASP. Release on the next pose.
        bSeedGaspFacing = bCanHandoff && !bHold && (bHeldLockFacingPose || bSeedGaspFacing)
            && LockFacingPoseWeight > 0.f;
        bHeldLockFacingPose = bHold;
        if (!bSeedGaspFacing)
            LockFacingPoseWeight = FMath::FInterpConstantTo(LockFacingPoseWeight,
                bHold ? 1.f : 0.f, DeltaSeconds, 1.f / (bHold ? .12f : .16f));
        const auto* Asset = Mesh->GetSkeletalMeshAsset();
        if (LockFacingPoseWeight > 0.f && Asset)
        {
            // The shared root control replaces component-space rotation, leaving translation alone.
            // The reference root follows the mesh's heading, including CMC smoothing on proxies.
            HitRootRotation = Asset->GetRefSkeleton().GetRefBonePose()[0].GetRotation().Rotator();
            HitFacingWeight = LockFacingPoseWeight;
        }
        return;
    }

    LockFacingPoseWeight = 0.f;
    bHeldLockFacingPose = bSeedGaspFacing = false;
    const auto* Instance = Anim ? Anim->GetMontageInstanceForID(Melee->GetReactionMontageID()) : nullptr;
    if (!Instance || !Instance->Montage) return;
    const float Position = Instance->GetPosition();
    const auto* Segment = Instance->Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Position);
    float ClipTime = 0.f;
    const auto* Clip = Segment ? Segment->GetAnimationData(Position, ClipTime) : nullptr;
    if (!Clip) return;

    // Simulated peers keep CMC's smoothing once the turn starts. The local driver uses its recovery yaw.
    const bool bSimulated = Character->GetLocalRole() == ROLE_SimulatedProxy;
    const bool bUseSmoothedFacing = bSimulated && Melee->GetPresentationTime() >= Melee->GetRecoveryTurnStart();
    const FQuat Basis = Character->GetBaseRotationOffset();
    const FQuat HitFacing = bUseSmoothedFacing ? Mesh->GetComponentQuat() * Basis.Inverse()
        : FRotator(0., Melee->GetRecoveryFacingYaw(), 0.).Quaternion();
    const FQuat Root = Clip->ExtractRootTrackTransform(FAnimExtractContext(double(ClipTime)), nullptr).GetRotation();
    HitRootRotation = (Mesh->GetComponentQuat().Inverse() * HitFacing * Basis * Root).Rotator();
    HitFacingWeight = 1.f;
}

void UAMEWeaponArmsAnimInstance::NativePostEvaluateAnimation()
{
    Super::NativePostEvaluateAnimation();
    if (!bSeedGaspFacing) return;

    const auto* Mesh = GetSkelMeshComponent();
    auto* Main = Mesh ? Mesh->GetAnimInstance() : nullptr;
    // UE 5.8 DoInstancePostEvaluation runs the source and then the post-process on the game thread
    // after the mesh task has finished. Never write the graph from CMC or while a task is active.
    if (!Main || !IsInGameThread() || Mesh->IsRunningParallelEvaluation()) return;
    bSeedGaspFacing = false;

    const auto* AnimClass = IAnimClassInterface::GetFromClass(Main->GetClass());
    // The engine exports the reflected type, but not this node's generated StaticStruct member.
    const auto* OffsetType = FindObject<UScriptStruct>(nullptr,
        TEXT("/Script/AnimationWarpingRuntime.AnimNode_OffsetRootBone"));
    if (!AnimClass || !OffsetType) return;

    FAnimNode_OffsetRootBone* Root = nullptr;
    for (const FStructProperty* Property : AnimClass->GetAnimNodeProperties())
    {
        if (Property->Struct != OffsetType) continue;
        if (Root) return; // A different graph without a unique root uses the ordinary visual fade.
        Root = Property->ContainerPtrToValuePtr<FAnimNode_OffsetRootBone>(Main);
    }
    if (!Root) return;

    const FQuat Component = GetProxyOnGameThreadStatic<FAnimInstanceProxy>(Main)->GetComponentTransform().GetRotation();
    // SimulatedRotation is world-space. Match the visible pose even if movement interrupted the ease-in.
    Root->SetOffsetRootRotation(FQuat::FastLerp(Root->GetOffsetRootRotation(), Component,
        LockFacingPoseWeight).GetNormalized());
    LockFacingPoseWeight = 0.f;
}

void UAMEWeaponArmsAnimInstance::UpdateGuardOverlay(float DeltaSeconds)
{
    bGuardOverlayRestart = false;
    float TargetWeight = 0.f;
    float TorsoTarget = 0.f;
    float BodyTarget = 0.f;
    const APawn* Pawn = PawnOwner.Get();
    const auto* Mesh = GetSkelMeshComponent();
    const UAnimInstance* MainAnim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const auto* Blade = Pawn && ArmedGait && MainAnim
        ? Pawn->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    const auto* GuardStance = Blade ? Pawn->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    const auto* Melee = GuardStance && Blade->Moveset ? UAMEMeleeComponent::Find(Pawn) : nullptr;
    float MontagePosition = 0.f;
    double PhaseStartedAt = 0.;
    bool bPhaseLoops = false;
    // The engineer's guard clips are montages. Their DefaultSlot segment names the sequence to overlay.
    const UAnimMontage* Montage = Melee && !GuardStance->HasBlockingMontage(*MainAnim)
        ? Cast<UAnimMontage>(Melee->GetGuardClip(MontagePosition, PhaseStartedAt, bPhaseLoops)) : nullptr;
    const FAnimTrack* Track = Montage ? Montage->GetAnimationData(TEXT("DefaultSlot")) : nullptr;
    const FAnimSegment* Segment = Track ? Track->GetSegmentAtTime(MontagePosition) : nullptr;
    float SampleTime = 0.f;
    // UE 5.8 FAnimSegment maps montage time to clip time, including trimming and the segment play rate.
    auto* Clip = Segment ? Cast<UAnimSequence>(Segment->GetAnimationData(MontagePosition, SampleTime)) : nullptr;
    if (Clip && !FMath::IsNearlyZero(Clip->RateScale))
    {
        const float Rate = Segment->GetValidPlayRate() * Montage->RateScale / Clip->RateScale;
        const bool bLoopClip = bPhaseLoops && FMath::IsNearlyZero(Segment->AnimStartTime)
            && FMath::IsNearlyEqual(Segment->AnimEndTime, Clip->GetPlayLength());
        const bool bTrimmedLoopWrapped = bPhaseLoops && !bLoopClip
            && (Rate > 0.f ? SampleTime < GuardOverlayStartTime : SampleTime > GuardOverlayStartTime);
        // BlendStack's time-delta test can restart the same sequence from the new phase in one update.
        bGuardOverlayRestart = GuardOverlaySequence == Clip
            && (GuardOverlayPhaseStartedAt != PhaseStartedAt || bTrimmedLoopWrapped);
        GuardOverlayPhaseStartedAt = PhaseStartedAt;
        GuardOverlaySequence = Clip;
        GuardOverlayStartTime = SampleTime;
        GuardOverlayPlayRate = Rate;
        bGuardOverlayLoop = bLoopClip;

        const float Moving = FMath::SmoothStep(0.f, WalkSpeed, static_cast<float>(Pawn->GetVelocity().Size2D()));
        const float MovingWeight = FMath::Clamp(Blade->Moveset->GuardOverlayMovingWeight, 0.f, 1.f);
        TargetWeight = FMath::Lerp(.92f, MovingWeight, Moving);
        // Standing, the clip poses the whole body. Moving, the legs stay with the gait and the torso leans in.
        TorsoTarget = 1.f;
        BodyTarget = 1.f - Moving;
    }
    // Keep the previous source during fade-out so the BlendStack can finish the last pose.
    GuardOverlayWeight = FMath::FInterpTo(GuardOverlayWeight, TargetWeight, DeltaSeconds, 18.f);
    GuardTorsoWeight = FMath::FInterpTo(GuardTorsoWeight, TorsoTarget, DeltaSeconds, 18.f);
    GuardBodyWeight = FMath::FInterpTo(GuardBodyWeight, BodyTarget, DeltaSeconds, 18.f);
}

void UAMEWeaponArmsAnimInstance::UpdateTransferPose(float DeltaSeconds)
{
    const APawn* Pawn = PawnOwner.Get();
    const auto* Weapon = Pawn ? Pawn->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    const UAnimMontage* Stow = Weapon && Weapon->Stance ? Weapon->Stance->StowMontage.Get() : nullptr;
    const UAnimMontage* Active = GetCurrentActiveMontage();
    const FAnimMontageInstance* const* StowInstance = Stow ? MontageInstances.FindByPredicate(
        [Stow](const FAnimMontageInstance* Instance) { return Instance && Instance->Montage == Stow; }) : nullptr;
    const bool bStowing = Stow && (!Active || Active == Stow) &&
        (StowInstance || (Weapon->State.bArmed && Weapon->State.TransitionStart >= 0.));
    const UAMEWeaponStanceData* Stance = Weapon ? Weapon->Stance.Get() : nullptr;
    const UAnimMontage* Draw = Stance ? Stance->DrawMontage.Get() : nullptr;
    const FAnimMontageInstance* const* DrawInstance = Draw ? MontageInstances.FindByPredicate(
        [Draw](const FAnimMontageInstance* Instance) { return Instance && Instance->Montage == Draw; }) : nullptr;
    const bool bTransferring = bStowing || DrawInstance;
    // When the destination gait is GASP, keep the same body as the slot disappears.
    // The incoming armed idle can still have weight after the draw instance is removed.
    const bool bGaspGait = Stance && UsesGaspJog(*Stance);
    const UPawnMovementComponent* Movement = bGaspGait ? Pawn->GetMovementComponent() : nullptr;
    const UAnimInstance* MainAnim = Movement ? GetSkelMeshComponent()->GetAnimInstance() : nullptr;
    const bool bBlocksGait = MainAnim && (Weapon->HasLocomotionIdleContext()
        ? Weapon->HasBlockingMontage(*MainAnim, true) : MainAnim->IsAnyMontagePlaying());
    const bool bGaspLocomotion = Movement && Movement->IsMovingOnGround() && !Movement->IsCrouching() &&
        MainAnim && !bBlocksGait;
    const float Speed = Pawn ? Pawn->GetVelocity().Size2D() : 0.f;
    const float Moving = (bTransferring || bGaspLocomotion) ? 1.f - IdlePoseBlendAtSpeed(Speed) : 0.f;
    const bool bSettledUnarmed = Weapon && !Weapon->State.bArmed && Weapon->State.TransitionStart < 0.;
    // Keep the walk torso through the draw handoff. Stow still returns to the unarmed gait.
    const bool bKeepWalkPose = bGaspGait && Stance->ArmedWalkWeight > 0.f && !bStowing && !bSettledUnarmed;
    MovingTransferBlend = bKeepWalkPose ? Moving * JogBlendAtSpeed(Speed) : Moving;
    // The graph restores the pelvis and legs separately while the full transfer mask is reduced.
    WalkLowerBodyGaitBlend = bKeepWalkPose && MovingTransferBlend < 1.f ? Moving : 0.f;
    WalkLowerBodyGaitBlend = FMath::Max(WalkLowerBodyGaitBlend, WalkProgress);

    // A hand that has transferred can already follow its destination while the other is still reaching.
    // Stay on that destination across montage removal, including the incoming armed-idle fade.
    const FAnimMontageInstance* Transfer = bStowing && StowInstance ? *StowInstance :
        (DrawInstance && (!Active || Active == Draw) ? *DrawInstance : nullptr);
    ArmDestinationGaitBlend = bStowing || bSettledUnarmed ? 1.f : (bGaspGait ? MovingTransferBlend : 0.f);
    if (bBlocksGait) ArmDestinationGaitBlend = 0.f;
    if (Transfer && Transfer->Montage->RateScale > 0.f)
    {
        const float Rate = Transfer->Montage->RateScale;
        const float Seconds = Transfer->GetPosition() / Rate;
        const float End = Transfer->Montage->GetPlayLength() / Rate;
        const float Left = bStowing ? Stance->Left.StowTransferTime : Stance->Left.DrawTransferTime;
        const float Right = bStowing ? Stance->Right.StowTransferTime : Stance->Right.DrawTransferTime;
        ArmReachBlendSeconds = Moving * FMath::Min(Left, Right);
        const float Fade = Transfer->Montage->GetDefaultBlendOutTime();
        LeftArmReturnSeconds = FMath::Max(Fade, End - Left);
        RightArmReturnSeconds = FMath::Max(Fade, End - Right);
        // Contact still mounts the weapon. Only the moving draw's arm return waits for follow-through.
        const float Hold = bStowing || !bGaspGait ? 0.f : FMath::Max(0.f, Stance->MovingDrawFollowThroughSeconds);
        bLeftArmAtDestination = Seconds >= FMath::Min(End, Left + Hold);
        bRightArmAtDestination = Seconds >= FMath::Min(End, Right + Hold);
        StowLegBlend = bStowing ? FMath::SmoothStep(0.f, FMath::Max(UE_KINDA_SMALL_NUMBER, FMath::Max(Left, Right)), Seconds) : 0.f;
    }
    else
    {
        bLeftArmAtDestination = bRightArmAtDestination = true;
        StowLegBlend = FMath::FInterpConstantTo(StowLegBlend, 0.f, DeltaSeconds, 10.f);
    }

    // Keep the authored reach to the first sheath. Settle the chest by the second contact.
    if (bStowing)
    {
        const float First = FMath::Min(Stance->Left.StowTransferTime, Stance->Right.StowTransferTime);
        const float Last = FMath::Max(Stance->Left.StowTransferTime, Stance->Right.StowTransferTime);
        const float Seconds = StowInstance && Stow->RateScale > 0.f ? (*StowInstance)->GetPosition() / Stow->RateScale : 0.f;
        StowBodyBlend = FMath::SmoothStep(First, FMath::Max(Last, First + UE_KINDA_SMALL_NUMBER), Seconds);
    }
    else
    {
        StowBodyBlend = FMath::FInterpConstantTo(StowBodyBlend, 0.f, DeltaSeconds, 10.f);
    }
    const float HeadBlendSeconds = bStowing ? .26f : .10f;
    StowHeadProgress = FMath::FInterpConstantTo(StowHeadProgress, bStowing ? 1.f : 0.f,
        DeltaSeconds, 1.f / HeadBlendSeconds);
    StowHeadBlend = FMath::SmoothStep(0.f, 1.f, StowHeadProgress);
}

void UAMEWeaponArmsAnimInstance::UpdateArmedWeight(float DeltaSeconds, bool bImmediate)
{
    if (bImmediate) IncomingMontage.Reset();
    // A stopped incoming instance can still contribute its last mask through its slot fade.
    const FAnimMontageInstance* Incoming = IncomingMontage.IsValid() ? GetActiveInstanceForMontage(IncomingMontage.Get()) : nullptr;
    const bool bOutgoing = !Incoming && (!ArmedGait || IncomingMontage.IsValid());
    if (bOutgoing && FullBodyIdleBlend == 0.f) return;
    if (ArmedGait) bFullBodyStance = ArmedGait->bUseFullBodyArmedIdle;
    const APawn* Pawn = (ArmedGait || bFullBodyStance) ? PawnOwner.Get() : nullptr;
    const float Speed = Pawn ? Pawn->GetVelocity().Size2D() : 0.f;
    const float Gait = Pawn ? IdlePoseBlendAtSpeed(Speed) : 0.f;
    const float SelectorTarget = bFullBodyStance && Pawn ? 1.f : (ArmedGait ? Gait : 0.f);
    if (Incoming)
    {
        // UE 5.8 UAnimInstance::UpdateAnimation advances montage weights before this update.
        const float Weight = Incoming->GetWeight();
        IdlePoseBlend = FMath::Lerp(SelectorStart, SelectorTarget, Weight);
        if (!ArmedGait) ArmLayerWeight = FMath::Lerp(TransferArmStart, 1.f, Weight);
        // Opted-in transfers keep following leg speed after the slot has reached full weight.
        if (Weight >= 1.f && (ArmedGait || !bFullBodyStance)) IncomingMontage.Reset();
    }
    else if (!bOutgoing) IdlePoseBlend = SelectorTarget;

    const UPawnMovementComponent* Movement = bFullBodyStance && Pawn ? Pawn->GetMovementComponent() : nullptr;
    const float Legs = Movement && Movement->IsMovingOnGround() && !Movement->IsCrouching() ? IdlePoseBlend * Gait : 0.f;
    FullBodyIdleBlend = bOutgoing ? FMath::Min(FullBodyIdleBlend, Legs) : Legs;
    if (bOutgoing || !ArmedGait || (!Pawn && !bImmediate)) return;

    const float Target = Speed <= WalkSpeed
        ? FMath::Lerp(ArmedGait->ArmedIdleWeight, ArmedGait->ArmedWalkWeight, Speed / WalkSpeed)
        : FMath::Lerp(ArmedGait->ArmedWalkWeight, ArmedGait->ArmedRunWeight,
            UsesGaspJog(*ArmedGait) ? JogBlendAtSpeed(Speed)
                : FMath::Min((Speed - WalkSpeed) / (JogSpeed - WalkSpeed), 1.f));
    const bool bReturning = Speed < WalkSpeed && Speed <= PreviousSpeed;
    PreviousSpeed = Speed;
    if (bImmediate)
    {
        ArmLayerWeight = Target;
        return;
    }
    if (!bReturning)
    {
        ArmLayerWeight = FMath::FInterpTo(ArmLayerWeight, Target, DeltaSeconds, 8.f);
        return;
    }

    const float Seconds = ArmedGait->ArmedIdleReturnSeconds;
    if (IdleReturn.GetDesiredValue() != Target || IdleReturn.GetBlendedValue() != ArmLayerWeight
        || IdleReturn.GetBlendTime() != Seconds)
    {
        IdleReturn.SetBlendTime(Seconds);
        IdleReturn.SetValueRange(ArmLayerWeight, Target);
        IdleReturn.Reset();
    }
    IdleReturn.Update(DeltaSeconds);
    ArmLayerWeight = IdleReturn.GetBlendedValue();
}

void UAMEWeaponArmsAnimInstance::UpdateStandingPose(float DeltaSeconds, float Target, UAMEWeaponStanceData* Stance)
{
    // A stow or attack clears ArmedGait before the outgoing idle has finished blending.
    // Retain its pose source and release the arm and leg masks together over the idle montage fade.
    if (Stance && Stance != StandingPoseStance.Get())
    {
        StandingPoseStance = Stance;
        StandingPoseBlend = 0.f;
    }
    const auto* Source = StandingPoseStance.Get();
    const float Seconds = Source && Source->ArmedMontage ? Source->ArmedMontage->GetDefaultBlendOutTime() : 0.f;
    StandingPoseBlend = Seconds > 0.f
        ? FMath::FInterpConstantTo(StandingPoseBlend, Target, DeltaSeconds, 1.f / Seconds) : Target;
    ArmedIdleLegBlend = Source && !Source->bUseFullBodyArmedIdle ? StandingPoseBlend * Source->ArmedIdleLegWeight : 0.f;
    IdleForwardArmBlend = Source && Source->LockedWalkArmBlendSpace && Source->IdleForwardArmPhase >= 0.f ? StandingPoseBlend : 0.f;
    IdleForwardArmPhase = IdleForwardArmBlend > 0.f ? Source->IdleForwardArmPhase : 0.f;
    if (IdleForwardArmBlend > 0.f) LockedWalkArmBlendSpace = Source->LockedWalkArmBlendSpace;
    if (StandingPoseBlend <= 0.f) StandingPoseStance.Reset();
}

void UAMEWeaponArmsAnimInstance::UpdateArmedWalk(float DeltaSeconds)
{
    constexpr float BlendSeconds = .18f;
    LocomotionStopIdleBlend = 0.f;
    LocomotionStopIdleSequence = ArmedGait ? ArmedGait->LocomotionStopIdleSequence.Get() : nullptr;
    auto* BlendSpace = ArmedGait ? ArmedGait->ArmedWalkBlendSpace.Get() : nullptr;
    if (ArmedWalkBlendSpace != BlendSpace) WalkProgress = 0.f;
    ArmedWalkBlendSpace = BlendSpace;

    const APawn* Pawn = PawnOwner.Get();
    const auto* Movement = Pawn ? Pawn->GetMovementComponent() : nullptr;
    const auto* Mesh = GetSkelMeshComponent();
    const auto* MainAnim = Mesh ? Mesh->GetAnimInstance() : nullptr;
    LockedWalkArmBlendSpace = ArmedGait ? ArmedGait->LockedWalkArmBlendSpace.Get() : nullptr;
    const bool bReadyArms = LockedWalkArmBlendSpace && ArmedGait->LockedWalkReadyArmWeight > 0.f;
    const bool bIdleArms = LockedWalkArmBlendSpace && ArmedGait->IdleForwardArmPhase >= 0.f;
    const bool bIdleLegs = ArmedGait && ArmedGait->ArmedIdleLegWeight > 0.f && !bFullBodyStance;
    const bool bHasWalkLayers = BlendSpace || bReadyArms || bIdleArms || bIdleLegs || LocomotionStopIdleSequence;
    const auto* Weapon = bHasWalkLayers && Pawn ? Pawn->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    const bool bLocomotionContext = LocomotionStopIdleSequence && Weapon && Weapon->HasLocomotionIdleContext();
    if (!bHasWalkLayers || !Movement || !Movement->IsMovingOnGround() || Movement->IsCrouching() || !MainAnim
        || (Weapon ? Weapon->HasBlockingMontage(*MainAnim, bLocomotionContext) : MainAnim->IsAnyMontagePlaying()))
    {
        LocomotionIdleContextBlend = LocomotionIdleContextProgress = 0.f;
        UpdateStandingPose(DeltaSeconds, 0.f, nullptr);
        ArmedWalkBlendWeight = WalkProgress = LockedWalkReadyArmBlend = 0.f;
        return;
    }

    const FVector Velocity = Pawn->GetVelocity();
    const float Speed = Velocity.Size2D();
    if (Speed > UE_KINDA_SMALL_NUMBER) ArmedWalkDirection = FacingRelativeDirection(*Pawn, Velocity);
    // Fade in the directional cycles as the equipped stance gives way to walking.
    const auto* Lock = bReadyArms ? Pawn->FindComponentByClass<UAMECombatLockOnComponent>() : nullptr;
    const float WalkAmount = FMath::SmoothStep(0.f, 150.f, Speed);
    const float Walk = WalkAmount * (1.f - JogBlendAtSpeed(Speed));
    if (bLocomotionContext)
    {
        const float Seconds = ArmedGait->IdleDepartureSeconds;
        LocomotionIdleContextProgress = Seconds > 0.f
            ? FMath::Min(1.f, LocomotionIdleContextProgress + DeltaSeconds / Seconds) : 1.f;
        LocomotionIdleContextBlend = FMath::SmoothStep(0.f, 1.f, LocomotionIdleContextProgress);
        LocomotionStopIdleBlend = (1.f - WalkAmount) * FMath::Clamp(ArmedGait->LocomotionStopIdleUpperBodyWeight, 0.f, 1.f);
    }
    else LocomotionIdleContextBlend = LocomotionIdleContextProgress = 0.f;
    // Follow the idle slot's real fade on draw and recovery. Hand control back by the slowest walk.
    const auto* IdleInstance = (bIdleArms || bIdleLegs) ? GetActiveInstanceForMontage(ArmedGait->ArmedMontage) : nullptr;
    const float Standing = IdleInstance ? (1.f - WalkAmount) * IdleInstance->GetWeight() : 0.f;
    UpdateStandingPose(DeltaSeconds, Standing, IdleInstance ? ArmedGait.Get() : nullptr);
    const float ReadyTarget = Lock && Lock->GetLockedTarget() ? Walk * ArmedGait->LockedWalkReadyArmWeight : 0.f;
    LockedWalkReadyArmBlend = FMath::FInterpTo(LockedWalkReadyArmBlend, ReadyTarget, DeltaSeconds, 12.f);
    if (!BlendSpace)
    {
        ArmedWalkBlendWeight = WalkProgress = 0.f;
        return;
    }
    // Backward GASP walk settles at 150 cm/s. Use the same upper pose range in all walking directions.
    // Ease into the layer without overshooting the speed envelope when stopping or entering jog.
    WalkProgress = FMath::Min(Walk, FMath::FInterpConstantTo(WalkProgress, Walk, DeltaSeconds, 1.f / BlendSeconds));
    ArmedWalkBlendWeight = WalkProgress * FMath::Clamp(ArmedGait->ArmedWalkBlendScale, 0.f, 1.f);
}

void UAMEWeaponArmsAnimInstance::UpdateArmedJog(float DeltaSeconds)
{
    const APawn* Pawn = PawnOwner.Get();
    const UPawnMovementComponent* Movement = Pawn ? Pawn->GetMovementComponent() : nullptr;
    float Target = 0.f;
    if (ArmedGait && ArmedGait->ArmedJogBlendSpace && Movement && Movement->IsMovingOnGround() && !Movement->IsCrouching())
    {
        ArmedJogBlendSpace = ArmedGait->ArmedJogBlendSpace;
        const FVector Velocity = Pawn->GetVelocity();
        const float Speed = Velocity.Size2D();
        if (Speed > UE_KINDA_SMALL_NUMBER)
            ArmedJogDirection = FacingRelativeDirection(*Pawn, Velocity);
        Target = JogBlendAtSpeed(Speed);
    }

    // Keep evaluating the last jog direction during the fade back to the incoming locomotion pose.
    constexpr float BlendSeconds = .18f;
    JogProgress = FMath::FInterpConstantTo(JogProgress, Target, DeltaSeconds, 1.f / BlendSeconds);
    ArmedJogBlendWeight = FMath::SmoothStep(0.f, 1.f, JogProgress);
    SyncForwardJog(DeltaSeconds, Target);
}

void UAMEWeaponArmsAnimInstance::SyncForwardJog(float DeltaSeconds, float JogWeight)
{
    ForwardJogPhaseError = -1.f;
    static const FName ForwardJogSpace(TEXT("BS_Engineer_ArmedJog"));
    if (!CVarForwardJogSync.GetValueOnGameThread() || JogWeight <= 0.f || !ArmedJogBlendSpace
        || ArmedJogBlendSpace->GetFName() != ForwardJogSpace) return;

    const float Strength = JogWeight * (1.f - FMath::SmoothStep(8.f, 25.f, FMath::Abs(ArmedJogDirection)));
    const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
    const UAnimInstance* Locomotion = Mesh ? Mesh->GetAnimInstance() : nullptr;
    const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(GetClass());
    if (Strength <= 0.f || !Locomotion || !AnimClass) return;

    // Both graphs belong to this mesh. Their previous update has completed before NativeUpdateAnimation.
    const TOptional<float> Phase = GetForwardJogFootPhase(*Locomotion);
    if (!Phase) return;

    for (const FStructProperty* Property : AnimClass->GetAnimNodeProperties())
    {
        if (Property->Struct != FAnimNode_BlendSpacePlayer::StaticStruct()) continue;
        auto* Player = Property->ContainerPtrToValuePtr<FAnimNode_BlendSpacePlayer>(this);
        if (Player->GetBlendSpace() != ArmedJogBlendSpace) continue;

        const float Current = Player->GetAccumulatedTime();
        const float Error = FMath::Frac(*Phase - Current + 1.5f) - .5f;
        ForwardJogPhaseError = FMath::Abs(Error);
        // Limit the correction so a motion-matching jump or a live toggle cannot snap the pose.
        const float Correction = FMath::Clamp(Error, -.75f * DeltaSeconds, 1.25f * DeltaSeconds) * Strength;
        Player->SetAccumulatedTime(FMath::Frac(1.f + Current + Correction));
        break;
    }
}
