#include "AMEToggleWeaponStance.h"

#include "AMEWeaponStanceComponent.h"
#include "../Core/AMEGameplayLibrary.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"

UAMEToggleWeaponStance::UAMEToggleWeaponStance()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnlyTermination;
}

void UAMEToggleWeaponStance::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData)
{
    AActor* Avatar = ActorInfo->AvatarActor.Get();
    UAMEWeaponStanceComponent* Component = Avatar ? Avatar->FindComponentByClass<UAMEWeaponStanceComponent>() : nullptr;
    const float Duration = Component ? Component->GetToggleDuration() : 0.f;
    if (Duration <= 0.f || !UAMEGameplayLibrary::CanAttack(ActorInfo->AbilitySystemComponent.Get())
        || !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
        return;
    }
    if (!IsActive()) return;
    ActiveStance = Component;
    Component->BeginToggle(this);
    UAbilityTask_WaitDelay* Delay = UAbilityTask_WaitDelay::WaitDelay(this, Duration);
    Delay->OnFinish.AddDynamic(this, &ThisClass::K2_EndAbility);
    Delay->ReadyForActivation();
}

void UAMEToggleWeaponStance::EndAbility(const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility, bool bWasCancelled)
{
    if (UAMEWeaponStanceComponent* Component = ActiveStance.Get())
    {
        Component->FinishToggle(this, !bWasCancelled);
        ActiveStance.Reset();
    }
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
