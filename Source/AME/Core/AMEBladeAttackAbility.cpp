#include "AMEBladeAttackAbility.h"

#include "AMEBladeTraceComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "NativeGameplayTags.h"
#include "Templates/UnrealTemplate.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(ChainContinuation, "Event.Combat.Chain.Continue");
UE_DEFINE_GAMEPLAY_TAG_STATIC(HeavyFromHold, "Event.Combat.Heavy.FromHold");

UAMEBladeAttackAbility::UAMEBladeAttackAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    // ASC::OnRep_ReplicatedAnimMontage skips the owning client. ServerInitiated plays its
    // matching montage there so autonomous CMC moves carry the authored root motion.
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnlyTermination;
}

UAMEBladeLightAttack::UAMEBladeLightAttack()
{
    // Core submits the input on authority. Only GAS's server activation can launch owner playback.
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnly;
}

bool UAMEBladeAttackAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
    const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
    if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected by GAS activation checks"));
        return false;
    }
    const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
    const UAMEBladeTraceComponent* Trace = Avatar ? Avatar->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    if (!Avatar || !Trace)
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Attack requires an avatar with AMEBladeTraceComponent"));
        return false;
    }
    return Trace->CanBegin(ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack, bMovingHeavy, Trace->Chain.Step);
}

void UAMEBladeAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
    Blade = Avatar ? Avatar->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    if (Blade && !Avatar->HasAuthority())
    {
        // The server's chain says which position this is. The owner's copy is told by the event that starts it.
        Blade->Chain = {};
        if (TriggerEventData && TriggerEventData->EventTag == ChainContinuation)
        {
            const double Step = TriggerEventData->EventMagnitude;
            if (!Blade->Moveset || !(Step >= 1. && Step < Blade->Moveset->GetChain(bHeavyAttack).Num())
                || static_cast<int32>(Step) != Step)
            {
                EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
                return;
            }
            Blade->Chain.Step = static_cast<int32>(Step);
        }
    }
    const int32 Step = Blade ? Blade->Chain.Step : 0;
    if (!Blade || !Blade->BeginSwing(this, ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack, bMovingHeavy, Step))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Attack activation failed: missing blade/session prerequisites"));
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    if (Avatar->HasAuthority() && !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack commit rejected by GAS costs/cooldowns"));
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    if (!IsActive()) return; // A commit listener can end the ability.
    if (!IsValid(Blade))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    UAnimMontage* Montage = Blade->GetSwingMove().GetMontage();
    const FAMEAttackWindup* Windup = Blade->GetWindup();
    // The owner's own button is what the server is timing.
    const bool bHeld = !Avatar->HasAuthority() || Blade->Chain.HeldSince >= 0.;
    if (Windup && !bHeavyAttack && Step == 0 && bHeld)
    {
        // A button's first press on a moveset with a windup is not decided yet: a release makes it the light,
        // the end of the window the heavy.
        WindupStartedAt = GetWorld()->GetTimeSeconds();
        WindupTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this, NAME_None, Windup->Clip, Blade->GetSwingMove().PlayRate);
        WindupTask->OnInterrupted.AddDynamic(this, &UAMEBladeAttackAbility::Interrupted);
        WindupTask->OnCancelled.AddDynamic(this, &UAMEBladeAttackAbility::Interrupted);
        WindupTask->ReadyForActivation();
    }
    else if (bHeavyAttack && TriggerEventData && TriggerEventData->EventTag == HeavyFromHold)
    {
        const FAMEAttackWindup& Held = Blade->Moveset->Windup;
        PlaySwing(Montage, FMath::Min(Held.HeavyStartTime, Montage->GetPlayLength()), Held.HeavyBlendSeconds);
    }
    else
        PlaySwing(Montage);
}

void UAMEBladeAttackAbility::PlaySwing(UAnimMontage* Montage, float StartTime, float BlendSeconds)
{
    UAbilityTask_PlayMontageAndWait* Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
        this, NAME_None, Montage, Blade->GetSwingMove().PlayRate, NAME_None, true, 1.f, StartTime, true);
    // UE 5.8 FAnimMontageInstance::Advance extracts the final substep before dispatching
    // queued blend-out. A zero trigger puts this event at the authored section endpoint.
    if (Montage->HasRootMotion() && Montage->BlendOutTriggerTime == 0.f)
        Task->OnBlendOut.AddDynamic(this, &UAMEBladeAttackAbility::AuthoredMotionEnded);
    Task->OnCompleted.AddDynamic(this, &UAMEBladeAttackAbility::Completed);
    Task->OnInterrupted.AddDynamic(this, &UAMEBladeAttackAbility::Interrupted);
    Task->OnCancelled.AddDynamic(this, &UAMEBladeAttackAbility::Interrupted);
    // UE 5.8 UAbilitySystemComponent::PlayMontageInternal starts a montage with the asset's own blend-in and
    // blends the outgoing montage out over the same time. A move leaving the windup crossfades over its own
    // time for this one play.
    const float AssetBlend = Montage->BlendIn.GetBlendTime();
    if (BlendSeconds >= 0.f) Montage->BlendIn.SetBlendTime(BlendSeconds);
    Task->ReadyForActivation();
    Montage->BlendIn.SetBlendTime(AssetBlend);
    if (IsActive() && CurrentActorInfo && CurrentActorInfo->IsNetAuthority())
    {
        const auto* Anim = CurrentActorInfo->GetAnimInstance();
        const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        if (Instance) MontageInstanceID = Instance->GetInstanceID();
    }
}

void UAMEBladeAttackAbility::ReleaseWindup()
{
    const FAMEAttackWindup* Windup = WindupTask && IsActive() && IsValid(Blade) ? Blade->GetWindup() : nullptr;
    if (!Windup || !CurrentActorInfo) return;
    const auto* Anim = CurrentActorInfo->GetAnimInstance();
    const float Position = Anim ? Anim->Montage_GetPosition(Windup->Clip) : 0.f;
    // Ended first, so the light taking the slot is not this ability being interrupted.
    WindupTask->EndTask();
    WindupTask = nullptr;
    PlaySwing(Blade->GetSwingMove().GetMontage(), Position);
}

void UAMEBladeAttackAbility::AdvanceWindup()
{
    const FAMEAttackWindup* Windup = WindupTask && IsValid(Blade) ? Blade->GetWindup() : nullptr;
    if (!Windup || !CurrentActorInfo || !CurrentActorInfo->IsNetAuthority()
        || GetWorld()->GetTimeSeconds() - WindupStartedAt < Windup->Window)
        return;
    auto* ASC = CurrentActorInfo->AbilitySystemComponent.Get();
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
    if (!IsActive()) StartHeavyFromHold(ASC);
}

void UAMEBladeAttackAbility::StartHeavyFromHold(UAbilitySystemComponent* ASC)
{
    const auto* Heavy = ASC ? ASC->FindAbilitySpecFromClass(UAMEBladeHeavyAttack::StaticClass()) : nullptr;
    if (!Heavy) return;
    // The owner starts its own copy of a server-initiated ability from this event, as a chain step does.
    FGameplayEventData Event;
    Event.EventTag = HeavyFromHold;
    ASC->InternalTryActivateAbility(Heavy->Handle, FPredictionKey(), nullptr, nullptr, &Event);
}

void UAMEBladeAttackAbility::TryAdvanceChain()
{
    if (WindupTask || !IsValid(Blade) || !CurrentActorInfo || !CurrentActorInfo->IsNetAuthority()) return;
    auto* ASC = CurrentActorInfo->AbilitySystemComponent.Get();
    auto* Anim = CurrentActorInfo->GetAnimInstance();
    if (!ASC || ASC->GetAnimatingAbility() != this || !Anim) return;
    // UE 5.8's active montage lookup drops an instance at blend-out. Its ID remains valid through recovery.
    const auto* Instance = Anim->GetMontageInstanceForID(MontageInstanceID);
    if (!Instance) return;
    UAMEBladeTraceComponent* Trace = Blade;
    bool bNextHeavy = false;
    const int32 NextStep = Trace->TakeJoin(Instance->GetPosition(), bNextHeavy);
    if (NextStep == INDEX_NONE) return;
    const TSubclassOf<UGameplayAbility> NextClass = bNextHeavy
        ? UAMEBladeHeavyAttack::StaticClass() : UAMEBladeLightAttack::StaticClass();
    const auto* Next = ASC->FindAbilitySpecFromClass(NextClass);
    const auto NextHandle = Next ? Next->Handle : FGameplayAbilitySpecHandle();

    // UE 5.8 sends a ServerInitiated activation's tagged event data to the owner before activating it locally.
    // The next move's ability starts only after GAS ends this one and sends its ordered end RPC. The chain
    // survives the handover and ends with it when the next move does not start.
    Trace->bJoining = true;
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
    FGameplayEventData Event;
    Event.EventTag = ChainContinuation;
    Event.EventMagnitude = NextStep;
    if (!IsActive() && NextHandle.IsValid())
        ASC->InternalTryActivateAbility(NextHandle, FPredictionKey(), nullptr, nullptr, &Event);
    Trace->bJoining = false;
    if (!Trace->IsSwinging()) Trace->Chain = {};
}

void UAMEBladeAttackAbility::AuthoredMotionEnded()
{
    if (IsValid(Blade)) Blade->ReleaseMovement(this);
}

void UAMEBladeAttackAbility::Completed()
{
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UAMEBladeAttackAbility::Interrupted()
{
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

void UAMEBladeAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility, bool bWasCancelled)
{
    MontageInstanceID = INDEX_NONE;
    WindupTask = nullptr;
    if (IsValid(Blade))
    {
        Blade->FinishSwing(this);
    }
    Blade = nullptr;
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
