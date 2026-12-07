#include "AMEEngineerAttackAbility.h"

#include "AMEBladeTraceComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "NativeGameplayTags.h"
#include "Templates/UnrealTemplate.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(LightComboContinuation, "Event.Combat.LightCombo.Continue");

UAMEEngineerAttackAbility::UAMEEngineerAttackAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    // ASC::OnRep_ReplicatedAnimMontage skips the owning client. ServerInitiated plays its
    // matching montage there so autonomous CMC moves carry the authored root motion.
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerInitiated;
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnlyTermination;
}

UAMEEngineerLightAttack::UAMEEngineerLightAttack()
{
    // Core submits the input on authority. Only GAS's server activation can launch owner playback.
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnly;
}

bool UAMEEngineerAttackAbility::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
    return Trace->CanBegin(ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack, bMovingHeavy, PendingLightStep);
}

void UAMEEngineerAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
    Blade = Avatar ? Avatar->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    if (!bHeavyAttack)
    {
        LightStep = PendingLightStep;
        if (Avatar && !Avatar->HasAuthority() && TriggerEventData
            && TriggerEventData->EventTag == LightComboContinuation)
        {
            const double Step = TriggerEventData->EventMagnitude;
            if (!Blade || !Blade->Moveset || !(Step >= 1. && Step < Blade->Moveset->GetLightStepCount())
                || static_cast<int32>(Step) != Step
                || !Blade->HasLightFollowup(static_cast<int32>(Step) - 1))
            {
                EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
                return;
            }
            LightStep = static_cast<int32>(Step);
        }
    }
    if (!Blade || !Blade->BeginSwing(
        this, ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack, bMovingHeavy, LightStep))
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
    UAnimMontage* Montage = Blade->GetSwingMove().Montage;
    UAbilityTask_PlayMontageAndWait* Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
        this, NAME_None, Montage, 1.f, NAME_None, true, 1.f, 0.f, true);
    // UE 5.8 FAnimMontageInstance::Advance extracts the final substep before dispatching
    // queued blend-out. A zero trigger puts this event at the authored section endpoint.
    if (Montage->HasRootMotion() && Montage->BlendOutTriggerTime == 0.f)
        Task->OnBlendOut.AddDynamic(this, &UAMEEngineerAttackAbility::AuthoredMotionEnded);
    Task->OnCompleted.AddDynamic(this, &UAMEEngineerAttackAbility::Completed);
    Task->OnInterrupted.AddDynamic(this, &UAMEEngineerAttackAbility::Interrupted);
    Task->OnCancelled.AddDynamic(this, &UAMEEngineerAttackAbility::Interrupted);
    Task->ReadyForActivation();
    if (!bHeavyAttack && IsActive() && Avatar->HasAuthority())
    {
        const auto* Anim = ActorInfo->GetAnimInstance();
        const auto* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
        if (Instance) LightMontageInstanceID = Instance->GetInstanceID();
    }
}

bool UAMEEngineerAttackAbility::BufferLightFollowup()
{
    if (bHeavyAttack || !IsActive() || !IsValid(Blade)) return false;
    // Keep one press per remaining reachable swing, stopping at the first unauthored join.
    if (Blade->HasLightFollowup(LightStep + BufferedLightPresses)) ++BufferedLightPresses;
    if (BufferedLightPresses > 0)
    {
        TryAdvanceLightCombo();
    }
    return true;
}

void UAMEEngineerAttackAbility::TryAdvanceLightCombo()
{
    if (BufferedLightPresses <= 0 || !IsValid(Blade) || !CurrentActorInfo) return;
    auto* ASC = CurrentActorInfo->AbilitySystemComponent.Get();
    auto* Anim = CurrentActorInfo->GetAnimInstance();
    if (!ASC || ASC->GetAnimatingAbility() != this || !Anim) return;
    // UE 5.8's active montage lookup drops an instance at blend-out. Its ID remains valid through recovery.
    const auto* Instance = Anim->GetMontageInstanceForID(LightMontageInstanceID);
    if (!Instance || !Blade->IsLightJoinReady(LightStep, Instance->GetPosition())) return;

    const int32 NextStep = LightStep + 1;
    const int32 RemainingPresses = BufferedLightPresses - 1;
    const auto Handle = CurrentSpecHandle;
    EndAbility(Handle, CurrentActorInfo, CurrentActivationInfo, true, false);
    if (IsActive() || !ASC->FindAbilitySpecFromHandle(Handle)) return;

    // UE 5.8 sends a ServerInitiated activation's tagged event data to the owner before activating it locally.
    // Re-activate the same spec only after GAS ends the outgoing swing and sends its ordered end RPC.
    const TGuardValue<int32> NextStepScope(PendingLightStep, NextStep);
    FGameplayEventData Event;
    Event.EventTag = LightComboContinuation;
    Event.EventMagnitude = NextStep;
    if (ASC->InternalTryActivateAbility(Handle, FPredictionKey(), nullptr, nullptr, &Event)
        && IsActive() && LightStep == NextStep)
        BufferedLightPresses = RemainingPresses;
}

void UAMEEngineerAttackAbility::AuthoredMotionEnded()
{
    if (IsValid(Blade)) Blade->ReleaseMovement(this);
}

void UAMEEngineerAttackAbility::Completed()
{
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UAMEEngineerAttackAbility::Interrupted()
{
    EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

void UAMEEngineerAttackAbility::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility, bool bWasCancelled)
{
    BufferedLightPresses = 0;
    LightMontageInstanceID = INDEX_NONE;
    LightStep = 0;
    if (IsValid(Blade))
    {
        Blade->FinishSwing(this);
    }
    Blade = nullptr;
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
