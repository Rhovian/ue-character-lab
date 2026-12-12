#include "AMEWeaponStanceComponent.h"

#include "../Core/AMEBladeMotion.h"
#include "../Core/AMEBladeTraceComponent.h"
#include "AMEToggleWeaponStance.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "AMEWeaponStanceData.h"
#include "AMEWeaponArmsAnimInstance.h"
#include "AMEWeaponGripAnimInstance.h"
#include "Animation/AnimClassInterface.h"
#include "Engine/SkeletalMesh.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/ChildActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UAMEWeaponStanceComponent::UAMEWeaponStanceComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    SetIsReplicatedByDefault(true);
}

void UAMEWeaponStanceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMEWeaponStanceComponent, State);
}

double UAMEWeaponStanceComponent::ServerTime() const
{
    const AGameStateBase* GameState = GetWorld()->GetGameState();
    return GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

float UAMEWeaponStanceComponent::GetToggleDuration() const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority() || !Character->GetCharacterMovement()->IsMovingOnGround()
        || State.TransitionStart >= 0. || (MainAnim.IsValid() && MainAnim->IsAnyMontagePlaying())
        || !Stance || !Stance->DrawMontage || !Stance->StowMontage || !Stance->ArmedMontage || !Stance->WeaponMesh)
        return 0.f;

    return GetTransferDuration();
}

float UAMEWeaponStanceComponent::GetTransferDuration() const
{
    if (!Stance) return 0.f;
    const UAnimMontage* Montage = State.bArmed ? Stance->StowMontage : Stance->DrawMontage;
    return Montage && Montage->RateScale > 0.f ? Montage->GetPlayLength() / Montage->RateScale : 0.f;
}

float UAMEWeaponStanceComponent::GetEquippedRetargetWeight() const
{
    const float SettledWeight = State.bArmed ? 1.f : 0.f;
    if (State.TransitionStart < 0.) return SettledWeight;

    const float Duration = GetTransferDuration();
    if (Duration <= 0.f) return SettledWeight;
    // Use the same clock and duration as the montage so the wrist blend reaches its endpoint with the motion.
    const float Progress = FMath::SmoothStep(0., static_cast<double>(Duration), ServerTime() - State.TransitionStart);
    return FMath::Lerp(SettledWeight, 1.f - SettledWeight, Progress);
}

float UAMEWeaponStanceComponent::GetUnarmedIdleRetargetWeight() const
{
    const bool bTransferring = State.TransitionStart >= 0.;
    const bool bStowing = bTransferring && State.bArmed;
    const bool bUnarmed = !bTransferring && !State.bArmed;
    if (!bStowing && !bUnarmed) return 0.f;

    const UAnimInstance* Anim = ArmsAnim.Get();
    if (Anim && Stance && Stance->StowMontage)
    {
        // A stopped montage can still contribute while fading out, even after the weapon state settles.
        for (const FAnimMontageInstance* Instance : Anim->MontageInstances)
            if (Instance && Instance->Montage == Stance->StowMontage && Instance->IsStopped())
                return 1.f - Instance->GetWeight();
    }
    return bUnarmed ? 1.f : 0.f;
}

bool UAMEWeaponStanceComponent::CanRunWithWeaponsStowed(const AActor* Character)
{
    const auto* Weapon = Character ? Character->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    return !Weapon || (!Weapon->State.bArmed && Weapon->State.TransitionStart < 0.);
}

void UAMEWeaponStanceComponent::RequestStowForRun()
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !State.bArmed || State.TransitionStart >= 0.
        || !Character->GetCharacterMovement()->IsMovingOnGround()
        || (MainAnim.IsValid() && MainAnim->IsAnyMontagePlaying())) return;

    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < NextRunStowRequest) return;
    // Held input can retry after a blocked stow without sending an RPC every frame.
    NextRunStowRequest = Now + .25;
    ServerStowForRun();
}

void UAMEWeaponStanceComponent::ServerStowForRun_Implementation()
{
    if (State.bArmed) Toggle();
}

void UAMEWeaponStanceComponent::SeekArmed(bool bArmed)
{
    bSeekArmed = bArmed;
    StepSeek();
}

void UAMEWeaponStanceComponent::StepSeek()
{
    FTimerManager& Timers = GetWorld()->GetTimerManager();
    const bool bSettled = State.TransitionStart < 0.;
    if (bSettled && State.bArmed == bSeekArmed)
    {
        Timers.ClearTimer(SeekTimer);
        return;
    }
    if (bSettled) Toggle();
    if (!Timers.IsTimerActive(SeekTimer)) Timers.SetTimer(SeekTimer, this, &ThisClass::StepSeek, .1f, true);
}

void UAMEWeaponStanceComponent::Toggle()
{
    auto* ASC = GetToggleDuration() > 0.f ? UAMEAbilitySystemComponent::Find(GetOwner()) : nullptr;
    if (ASC) ASC->TryActivateAbilityByClass(UAMEToggleWeaponStance::StaticClass());
}

void UAMEWeaponStanceComponent::BeginToggle(UGameplayAbility* Ability)
{
    ClearLocomotionIdleContext();
    if (auto* Melee = UAMEMeleeComponent::Find(GetOwner())) Melee->CancelGuard();
    GetOwner()->FlushNetDormancy();
    ToggleAbility = Ability;
    State.TransitionStart = ServerTime();
    RefreshPresentation();
    GetOwner()->ForceNetUpdate();
}

void UAMEWeaponStanceComponent::FinishToggle(UGameplayAbility* Ability, bool bCompleted)
{
    if (ToggleAbility.Get() != Ability) return;
    ToggleAbility.Reset();
    GetOwner()->FlushNetDormancy();
    if (bCompleted) State.bArmed = !State.bArmed;
    State.TransitionStart = -1.;
    RefreshPresentation();
    GetOwner()->ForceNetUpdate();
}

void UAMEWeaponStanceComponent::BeginPlay()
{
    Super::BeginPlay();
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Stance) return;
    // The equipped stance chooses the moveset the blade swings and the guard the melee component runs.
    if (auto* Blade = Stance->CombatMoveset ? Character->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr)
        Blade->SetMoveset(Stance->CombatMoveset);
    if (auto* Melee = UAMEMeleeComponent::Find(Character))
        Melee->OnPresentationChanged.AddUObject(this, &ThisClass::RefreshPresentation);
    if (Character->HasAuthority() || Stance->LocomotionStopIdleSequence)
        Character->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::ControllerChanged);
    if (Stance->LocomotionStopIdleSequence)
        Character->OnCharacterMovementUpdated.AddUniqueDynamic(this, &ThisClass::LocomotionUpdated);
    GameplayMesh = Character->GetMesh();
    GameplayMesh->OnAnimInitialized.AddDynamic(this, &ThisClass::BindAnimation);
    BindAnimation();
    if (GetNetMode() == NM_DedicatedServer) return;

    for (int32 Side = 0; Side < 2; ++Side)
    {
        UStaticMeshComponent* Weapon = NewObject<UStaticMeshComponent>(Character,
            Side == 0 ? TEXT("StanceWeaponLeft") : TEXT("StanceWeaponRight"));
        Weapons[Side] = Weapon;
        Weapon->SetMobility(EComponentMobility::Movable);
        Weapon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Weapon->SetGenerateOverlapEvents(false);
        Weapon->SetCanEverAffectNavigation(false);
        Weapon->SetVisibility(false);
        Weapon->SetStaticMesh(Stance->WeaponMesh);
        Weapon->RegisterComponent();
    }
    // The GASP SCS slot owns creation/replacement of the visible child (UE 5.8 ChildActorComponent.cpp).
    VisualSlot = FindObjectFast<UChildActorComponent>(Character, TEXT("VisualOverride"));
    if (VisualSlot.IsValid())
    {
        VisualSlot->OnChildActorCreated().AddUObject(this, &ThisClass::SetVisual);
        SetVisual(VisualSlot->GetChildActor());
    }
}

void UAMEWeaponStanceComponent::ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
    ClearLocomotionIdleContext();
    if (Pawn->HasAuthority() && OldController && ToggleAbility.IsValid()) ToggleAbility->K2_CancelAbility();
}

bool UAMEWeaponStanceComponent::HasLocomotionIdleContext() const
{
    // Autonomous owners can select the pose on their first real stride. Observers use authority's decision.
    return GetOwner()->GetLocalRole() == ROLE_AutonomousProxy
        ? bLocalLocomotionIdleContext : State.bLocomotionIdleContext;
}

bool UAMEWeaponStanceComponent::AllowsGuard() const
{
    return Stance && AllowsSwing() && MainAnim.IsValid() && !HasBlockingMontage(*MainAnim);
}

bool UAMEWeaponStanceComponent::HasBlockingMontage(const UAnimInstance& Anim, bool bAllowFadingAttack) const
{
    const auto* Blade = GetOwner()->FindComponentByClass<UAMEBladeTraceComponent>();
    const auto* Melee = UAMEMeleeComponent::Find(GetOwner());
    const UAMEBladeMoveset* Moveset = Blade ? Blade->Moveset.Get() : nullptr;
    // UE 5.8 Terminate clears Montage before DispatchQueuedAnimEvents removes the instance.
    // A live instance can still be starting at zero weight, so use validity rather than weight.
    return Anim.MontageInstances.ContainsByPredicate([&](const FAnimMontageInstance* Instance)
    {
        return Instance && Instance->IsValid() && !(Melee && Melee->IsReleasedReaction(*Instance))
            && !(bAllowFadingAttack && Instance->IsStopped() && Moveset && Moveset->IsAttackMontage(Instance->Montage)
                && CanBlendThroughAttackFade(Instance->Montage));
    });
}

bool UAMEWeaponStanceComponent::CanBlendThroughAttackFade(const UAnimMontage* Montage) const
{
    // GAS can stop the replicated montage early on proxies. Use the authority's stride there.
    return NaturalMainMontageFade.Get() == Montage
        || (GetOwner()->GetLocalRole() == ROLE_SimulatedProxy && State.bLocomotionIdleContext);
}

void UAMEWeaponStanceComponent::ClearLocomotionIdleContext()
{
    bLocalLocomotionIdleContext = false;
    if (GetOwner()->HasAuthority() && State.bLocomotionIdleContext)
    {
        State.bLocomotionIdleContext = false;
        GetOwner()->ForceNetUpdate();
    }
}

void UAMEWeaponStanceComponent::LocomotionUpdated(float, FVector, FVector)
{
    const auto* Character = CastChecked<ACharacter>(GetOwner());
    if ((!Character->HasAuthority() && !Character->IsLocallyControlled()) || HasLocomotionIdleContext()
        || !Stance || !Stance->LocomotionStopIdleSequence || !State.bArmed || State.TransitionStart >= 0.
        || !MainAnim.IsValid()) return;

    const auto* Movement = Character->GetCharacterMovement();
    if (!Movement->IsMovingOnGround() || Movement->IsCrouching() || Character->IsPlayingRootMotion()
        || Movement->HasRootMotionSources()) return;
    // UE 5.8 CMC uses input acceleration for controlled moves, while proxy acceleration can be derived from velocity.
    const FVector Intent = Movement->GetCurrentAcceleration().GetSafeNormal2D();
    if (FVector::DotProduct(Intent, Movement->Velocity) < 5.) return;

    const auto* Blade = Character->FindComponentByClass<UAMEBladeTraceComponent>();
    if ((Blade && Blade->HoldsSwingMovement()) || HasBlockingMontage(*MainAnim, true))
        return;

    if (Character->HasAuthority())
    {
        State.bLocomotionIdleContext = true;
        GetOwner()->ForceNetUpdate();
    }
    else bLocalLocomotionIdleContext = true;
}

void UAMEWeaponStanceComponent::SetVisual(AActor* Child)
{
    USkeletalMeshComponent* Mesh = Child ? Child->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
    if (Mesh != VisualMesh.Get())
    {
        ReleaseVisual();
        VisualMesh = Mesh;
        if (Mesh)
        {
            Child->OnEndPlay.AddDynamic(this, &ThisClass::VisualEnded);
            Mesh->OnAnimInitialized.AddDynamic(this, &ThisClass::VisualInitialized);
            BladePoseFinalizedHandle = Mesh->RegisterOnBoneTransformsFinalizedDelegate(
                FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &ThisClass::UpdateBladeMotion));
        }
    }
    VisualInitialized();
}

void UAMEWeaponStanceComponent::ReleaseVisual()
{
    USkeletalMeshComponent* Mesh = VisualMesh.Get();
    VisualMesh.Reset();
    UClass* Installed = InstalledGripClass.Get();
    InstalledGripClass.Reset();
    if (!Mesh) return;
    Mesh->UnregisterOnBoneTransformsFinalizedDelegate(BladePoseFinalizedHandle);
    BladePoseFinalizedHandle.Reset();
    BladeMotionInstanceId = INDEX_NONE;
    Mesh->OnAnimInitialized.RemoveDynamic(this, &ThisClass::VisualInitialized);
    Mesh->GetOwner()->OnEndPlay.RemoveDynamic(this, &ThisClass::VisualEnded);
    if (Installed && Mesh->OverridePostProcessAnimBP == Installed)
        Mesh->SetOverridePostProcessAnimBP(nullptr);
    else if (Stance && Stance->GripPostProcessClass == Mesh->GetPostProcessAnimBPClassToBeUsed())
    {
        if (auto* Grip = Cast<UAMEWeaponGripAnimInstance>(Mesh->GetPostProcessInstance()))
        {
            Grip->SetGrip(0, false);
            Grip->SetGrip(1, false);
        }
    }
}

void UAMEWeaponStanceComponent::VisualInitialized()
{
    USkeletalMeshComponent* Mesh = VisualMesh.Get();
    if (Mesh && Stance)
    {
        USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
        UClass* Desired = Stance->GripPostProcessClass.Get();
        const IAnimClassInterface* Graph = IAnimClassInterface::GetFromClass(Desired);
        // UE 5.8 NeedToSpawnPostPhysicsInstance accepts a different graph skeleton.
        // Only install this fitted pose on its authored skeleton, in an unused post-process slot.
        const bool bFits = Asset && Desired && Desired->IsChildOf(UAMEWeaponGripAnimInstance::StaticClass())
            && Graph && Graph->GetTargetSkeleton() && Graph->GetTargetSkeleton() == Asset->GetSkeleton()
            && !Asset->GetPostProcessAnimBlueprint();
        if (bFits && !Mesh->GetPostProcessAnimBPClassToBeUsed())
        {
            InstalledGripClass = Desired;
            Mesh->SetOverridePostProcessAnimBP(Desired);
        }
        else if (!bFits && InstalledGripClass.IsValid() && Mesh->OverridePostProcessAnimBP == InstalledGripClass.Get())
        {
            InstalledGripClass.Reset();
            Mesh->SetOverridePostProcessAnimBP(nullptr);
        }
    }
    RefreshPresentation();
}

void UAMEWeaponStanceComponent::VisualEnded(AActor* Child, EEndPlayReason::Type Reason)
{
    SetVisual(nullptr);
}

void UAMEWeaponStanceComponent::BindAnimation()
{
    if (MainAnim.IsValid())
    {
        MainAnim->OnMontageBlendingOut.RemoveDynamic(this, &ThisClass::MainMontageFading);
        MainAnim->OnMontageStarted.RemoveDynamic(this, &ThisClass::MainMontageStarted);
        MainAnim->OnAllMontageInstancesEnded.RemoveDynamic(this, &ThisClass::RefreshPresentation);
    }
    MainAnim = GameplayMesh->GetAnimInstance();
    NaturalMainMontageFade.Reset();
    if (MainAnim.IsValid())
    {
        MainAnim->OnMontageBlendingOut.AddDynamic(this, &ThisClass::MainMontageFading);
        MainAnim->OnMontageStarted.AddDynamic(this, &ThisClass::MainMontageStarted);
        MainAnim->OnAllMontageInstancesEnded.AddDynamic(this, &ThisClass::RefreshPresentation);
    }
    if (GetNetMode() != NM_DedicatedServer && ArmsAnim.Get() != GameplayMesh->GetPostProcessInstance())
    {
        PlayArmLayer(nullptr, 0.f);
        ArmsAnim = GameplayMesh->GetPostProcessInstance();
    }
    // Reinitialization can clear montage instances while retaining the same post-process object.
    if (ArmLayer.IsValid() && ArmsAnim.IsValid() && !ArmsAnim->Montage_IsActive(ArmLayer.Get())) ArmLayer.Reset();
    RefreshPresentation();
}

void UAMEWeaponStanceComponent::MainMontageStarted(UAnimMontage* Montage)
{
    NaturalMainMontageFade.Reset();
    ClearLocomotionIdleContext();
    if (ToggleAbility.IsValid())
        ToggleAbility->K2_CancelAbility();
    RefreshPresentation();
}

void UAMEWeaponStanceComponent::MainMontageFading(UAnimMontage* Montage, bool bInterrupted)
{
    if (!bInterrupted || NaturalMainMontageFade.Get() == Montage)
        NaturalMainMontageFade = bInterrupted ? nullptr : Montage;
    RefreshPresentation();
}

void UAMEWeaponStanceComponent::PlayArmLayer(UAnimMontage* Montage, float Position, bool bRecoveringAttack)
{
    const double Start = Montage && Montage != Stance->ArmedMontage ? State.TransitionStart : -1.;
    if (ArmLayer.Get() == Montage && (!Montage || LayerStart == Start)) return;
    if (UAnimInstance* Anim = ArmsAnim.Get())
    {
        if (ArmLayer.IsValid())
            Anim->Montage_Stop(ArmLayer->GetDefaultBlendOutTime(), ArmLayer.Get());
        ArmLayer.Reset();
        auto* Arms = Cast<UAMEWeaponArmsAnimInstance>(Anim);
        const bool bArmed = Montage && Montage == Stance->ArmedMontage;
        // UE 5.8 Montage_PlayInternal broadcasts OnMontageStarted before playback returns.
        if (Arms) Arms->SetArmedGait(bArmed ? Stance.Get() : nullptr);
        if (!Montage) return;
        const bool bStartFromEmpty = Arms && Arms->TorsoLayerWeight == 0.f;
        const bool bRecoverArmed = bArmed && bRecoveringAttack;
        FMontageBlendSettings BlendIn;
        BlendIn.Blend = Montage->BlendIn;
        BlendIn.BlendProfile = Montage->BlendProfileIn;
        BlendIn.BlendMode = bRecoverArmed ? EMontageBlendMode::Inertialization : Montage->BlendModeIn;
        if (bRecoverArmed) BlendIn.Blend.BlendTime = Stance->ArmedIdleReturnSeconds;
        if (Anim->Montage_PlayWithBlendSettings(Montage, BlendIn, 1.f, EMontagePlayReturnType::MontageLength, Position, false) > 0.f)
        {
            LayerStart = Start;
            ArmLayer = Montage;
            // UE 5.8 FAnimMontageInstance::Play sends the duration to the slot receiver and selects the new pose immediately.
            if (Arms) Arms->ArmLayerPlaying(Stance->bUseFullBodyArmedIdle, bRecoverArmed, bStartFromEmpty);
            if (bArmed && Montage->GetNumSections() > 0)
            {
                const FName First = Montage->GetSectionName(0);
                Anim->Montage_SetNextSection(First, First, Montage);
            }
        }
        else if (Arms) Arms->SetArmedGait(nullptr);
    }
    else ArmLayer.Reset();
}

void UAMEWeaponStanceComponent::AttachWeapon(int32 Side, bool bHand)
{
    UStaticMeshComponent* Weapon = Weapons[Side];
    if (!Weapon) return;
    USkeletalMeshComponent* Visual = VisualMesh.Get();
    const FAMEWeaponMount& Mount = Side == 0 ? Stance->Left : Stance->Right;
    const FName Socket = bHand ? Mount.HandSocket : Mount.StowSocket;
    const bool bAttached = Visual && Visual->DoesSocketExist(Socket)
        && Weapon->AttachToComponent(Visual, FAttachmentTransformRules::SnapToTargetIncludingScale, Socket);
    if (Visual && Stance->GripPostProcessClass
        && Visual->GetPostProcessAnimBPClassToBeUsed() == Stance->GripPostProcessClass)
    {
        if (auto* Grip = Cast<UAMEWeaponGripAnimInstance>(Visual->GetPostProcessInstance()))
            Grip->SetGrip(Side, bAttached && bHand);
    }
    if (!bAttached)
    {
        Weapon->SetVisibility(false);
        Weapon->DetachFromComponent(FDetachmentTransformRules::KeepWorldTransform);
        return;
    }
    Weapon->SetRelativeTransform(bHand ? Mount.GripTransform : Mount.StowTransform);
    Weapon->SetVisibility(true);
}

void UAMEWeaponStanceComponent::UpdateBladeMotion()
{
    if (!Stance) return;
    const FAnimMontageInstance* Motion = nullptr;
    const UAMEBladeMotion* Metadata = nullptr;
    if (const UAnimInstance* Anim = MainAnim.Get())
    {
        for (const FAnimMontageInstance* Instance : Anim->MontageInstances)
        {
            if (!Instance || !Instance->Montage || Instance->GetWeight() <= ZERO_ANIMWEIGHT_THRESH
                || (Motion && Instance->GetWeight() <= Motion->GetWeight())) continue;
            if (const auto* Candidate = Instance->Montage->FindMetaDataByClass<UAMEBladeMotion>())
            {
                Motion = Instance;
                Metadata = Candidate;
            }
        }
    }

    const FAnimTrack* Track = Motion ? Motion->Montage->GetAnimationData(TEXT("DefaultSlot")) : nullptr;
    const FAnimSegment* Segment = Track && Track->AnimSegments.Num() == 1 ? &Track->AnimSegments[0] : nullptr;
    float SampleTime = 0.f;
    const auto* Clip = Segment ? Cast<UAnimSequence>(Segment->GetAnimationData(Motion->GetPosition(), SampleTime)) : nullptr;
    const int32 NextId = Clip ? Motion->GetInstanceID() : INDEX_NONE;
    if (NextId == INDEX_NONE && BladeMotionInstanceId == INDEX_NONE) return;
    if (NextId != BladeMotionInstanceId)
    {
        BladeMotionInstanceId = NextId;
        PreviousBladeDeltas[0] = PreviousBladeDeltas[1] = FQuat::Identity;
    }

    for (int32 Side = 0; Side < 2; ++Side)
    {
        UStaticMeshComponent* Weapon = Weapons[Side];
        const FAMEWeaponMount& Mount = Side == 0 ? Stance->Left : Stance->Right;
        if (!Weapon || Weapon->GetAttachSocketName() != Mount.HandSocket) continue;

        FTransform Delta = FTransform::Identity;
        if (Clip && Clip->GetSkeleton() && Metadata)
        {
            const FName TrackName = Side == 0 ? Metadata->LeftWeaponTrack : Metadata->RightWeaponTrack;
            const int32 Bone = TrackName.IsNone() ? INDEX_NONE
                : Clip->GetSkeleton()->GetReferenceSkeleton().FindBoneIndex(TrackName);
            if (Bone != INDEX_NONE)
            {
                FTransform Rest, Current;
                Clip->GetBoneTransform(Rest, FSkeletonPoseBoneIndex(Bone),
                    FAnimExtractContext(Segment->ConvertTrackPosToAnimPos(Segment->StartPos)), false);
                Clip->GetBoneTransform(Current, FSkeletonPoseBoneIndex(Bone), FAnimExtractContext(SampleTime), false);
                Delta = Current.GetRelativeTransform(Rest);
                FQuat Rotation = Delta.GetRotation();
                Rotation.EnforceShortestArcWith(PreviousBladeDeltas[Side]);
                PreviousBladeDeltas[Side] = Rotation;
                // Preserve the authored rotation direction through a 180-degree regrip.
                Delta.SetRotation(FQuat::SlerpFullPath(FQuat::Identity, Rotation, Motion->GetWeight()));
                Delta.ScaleTranslation(Motion->GetWeight());
            }
        }
        Weapon->SetRelativeTransform(Delta * Mount.GripTransform);
    }
}

void UAMEWeaponStanceComponent::RefreshPresentation()
{
    if (!HasBegunPlay() || !Stance || GetNetMode() == NM_DedicatedServer) return;
    if (!State.bArmed || State.TransitionStart >= 0.) bLocalLocomotionIdleContext = false;
    const auto* Blade = GetOwner()->FindComponentByClass<UAMEBladeTraceComponent>();
    const bool bFullBody = MainAnim.IsValid()
        && HasBlockingMontage(*MainAnim);
    const bool bTransfer = !bFullBody && State.TransitionStart >= 0.;
    const float Elapsed = bTransfer ? FMath::Max(0., ServerTime() - State.TransitionStart) : 0.f;
    UAnimMontage* Transfer = State.bArmed ? Stance->StowMontage : Stance->DrawMontage;
    const float Position = bTransfer && Transfer ? Elapsed * Transfer->RateScale : 0.f;
    const bool bPlayTransfer = bTransfer && Transfer && Position < Transfer->GetPlayLength();
    const bool bArmed = bTransfer && !bPlayTransfer ? !State.bArmed : State.bArmed;
    UAnimMontage* Layer = bPlayTransfer ? Transfer : (bArmed ? Stance->ArmedMontage.Get() : nullptr);
    bool bAttack = false;
    bool bSuppressLayer = false;
    if (bFullBody)
    {
        const UAMEBladeMoveset* Moveset = Blade ? Blade->Moveset.Get() : nullptr;
        const auto* Melee = UAMEMeleeComponent::Find(GetOwner());
        for (const FAnimMontageInstance* Instance : MainAnim->MontageInstances)
        {
            if (!Instance || !Instance->Montage || (Melee && Melee->IsReleasedReaction(*Instance)))
                continue;
            const bool bSwing = Moveset && Moveset->IsAttackMontage(Instance->Montage);
            bAttack |= bSwing;
            if (!bSwing)
            {
                // Traversal can take over the legs while CMC still reports walking.
                if (auto* Arms = Cast<UAMEWeaponArmsAnimInstance>(ArmsAnim.Get())) Arms->FullBodyIdleBlend = 0.f;
            }
            // UE 5.8 FAnimMontageInstance::Stop targets zero weight before broadcasting blend-out.
            // Keep the weapon in hand through the tail while the armed layer blends in.
            bSuppressLayer |= !bSwing || !Instance->IsStopped();
        }
    }
    PlayArmLayer(bSuppressLayer ? nullptr : Layer, bPlayTransfer ? Position : 0.f, bAttack);
    for (int32 Side = 0; Side < 2; ++Side)
    {
        auto& Timers = GetWorld()->GetTimerManager();
        Timers.ClearTimer(TransferTimers[Side]);
        const FAMEWeaponMount& Mount = Side == 0 ? Stance->Left : Stance->Right;
        const float Remaining = (State.bArmed ? Mount.StowTransferTime : Mount.DrawTransferTime) - Elapsed;
        AttachWeapon(Side, bAttack || (bPlayTransfer && Remaining <= 0.f ? !State.bArmed : bArmed));
        if (bPlayTransfer && Remaining > 0.f)
        {
            Timers.SetTimer(TransferTimers[Side], FTimerDelegate::CreateUObject(
                this, &ThisClass::AttachWeapon, Side, !State.bArmed), Remaining, false);
        }
    }
}

void UAMEWeaponStanceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* Melee = UAMEMeleeComponent::Find(GetOwner())) Melee->OnPresentationChanged.RemoveAll(this);
    if (auto* Character = Cast<ACharacter>(GetOwner()))
    {
        Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::ControllerChanged);
        Character->OnCharacterMovementUpdated.RemoveDynamic(this, &ThisClass::LocomotionUpdated);
    }
    if (VisualSlot.IsValid()) VisualSlot->OnChildActorCreated().RemoveAll(this);
    if (GameplayMesh.IsValid()) GameplayMesh->OnAnimInitialized.RemoveDynamic(this, &ThisClass::BindAnimation);
    if (MainAnim.IsValid())
    {
        MainAnim->OnMontageBlendingOut.RemoveDynamic(this, &ThisClass::MainMontageFading);
        MainAnim->OnMontageStarted.RemoveDynamic(this, &ThisClass::MainMontageStarted);
        MainAnim->OnAllMontageInstancesEnded.RemoveDynamic(this, &ThisClass::RefreshPresentation);
    }
    ReleaseVisual();
    if (ToggleAbility.IsValid()) ToggleAbility->K2_CancelAbility();
    GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
    PlayArmLayer(nullptr, 0.f);
    for (auto& Weapon : Weapons)
    {
        if (IsValid(Weapon)) Weapon->DestroyComponent();
        Weapon = nullptr;
    }
    Super::EndPlay(Reason);
}
