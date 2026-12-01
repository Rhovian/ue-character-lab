#include "AMEEngineerAttackAbility.h"

#include "AMEBladeTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"

UAMEEngineerAttackAbility::UAMEEngineerAttackAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    // UE 5.8 GAS accepts activation requests, executes on authority, and replicates ASC montages.
    // No client target data or hit/damage RPC exists in A10.
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnlyTermination;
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
    // UE 5.8 TryActivateAbility calls CanActivateAbility locally before forwarding a ServerOnly request.
    // Clients have no authoritative game mode/Core state; validation runs again on the server.
    if (!Avatar || !Trace)
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Attack requires an avatar with AMEBladeTraceComponent"));
        return false;
    }
    return !Avatar->HasAuthority() || Trace->CanBegin(ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack);
}

void UAMEEngineerAttackAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    const AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
    Blade = Avatar ? Avatar->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
    if (!Blade || !Blade->BeginSwing(this, ActorInfo->AbilitySystemComponent.Get(), bHeavyAttack))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("Attack activation failed: missing blade/session prerequisites"));
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack commit rejected by GAS costs/cooldowns"));
        EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
        return;
    }
    // UE 5.8 AbilityTask_PlayMontageAndWait owns playback, cancellation and root-motion-scale restoration.
    // Translation scale zero bounds M1 attacks in place; no new movement/warp implementation.
    UAbilityTask_PlayMontageAndWait* Task = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
        this, NAME_None, Blade->GetSwingMove().Montage, 1.f, NAME_None, true, 0.f, 0.f, true);
    Task->OnCompleted.AddDynamic(this, &UAMEEngineerAttackAbility::Completed);
    Task->OnInterrupted.AddDynamic(this, &UAMEEngineerAttackAbility::Interrupted);
    Task->OnCancelled.AddDynamic(this, &UAMEEngineerAttackAbility::Interrupted);
    Task->ReadyForActivation();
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
    if (Blade)
    {
        Blade->FinishSwing(this);
        Blade = nullptr;
    }
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
