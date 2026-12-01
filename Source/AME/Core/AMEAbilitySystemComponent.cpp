#include "AMEAbilitySystemComponent.h"

#include "AMEAttributeSet.h"
#include "AMEGameplayTags.h"
#include "Abilities/GameplayAbility.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Net/UnrealNetwork.h"

UAMEAbilitySystemComponent::UAMEAbilitySystemComponent()
{
    SetIsReplicatedByDefault(true);
    SetReplicationMode(EGameplayEffectReplicationMode::Full);
}

void UAMEAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
    Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);
    // UE 5.8 GameplayAbilityTypes.cpp picks the first skeletal component. Explicitly use CMC's montage mesh.
    if (auto* Character = Cast<ACharacter>(InAvatarActor))
        AbilityActorInfo->SkeletalMeshComponent = Character->GetMesh();
}

UAMEAbilitySystemComponent* UAMEAbilitySystemComponent::Find(const AActor* Actor)
{
    return IsValid(Actor) ? Actor->FindComponentByClass<UAMEAbilitySystemComponent>() : nullptr;
}

void UAMEAbilitySystemComponent::BeginPlay()
{
    Super::BeginPlay();
    // UE 5.8 AttributeSet.cpp GetOwningActor casts the immediate Outer to AActor.
    // ASC SpawnedAttributes replication owns transport; never nest the attribute set under this component.
    if (GetOwner()->HasAuthority())
        AddAttributeSetSubobject(NewObject<UAMEAttributeSet>(GetOwner(), TEXT("AMEVitals")));
    InitAbilityActorInfo(GetOwner(), GetOwner());
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
        Pawn->ReceiveControllerChangedDelegate.AddDynamic(this, &UAMEAbilitySystemComponent::ControllerChanged);
    if (!GetOwner()->HasAuthority()) return;
    const float HealthMax = FMath::IsFinite(InitialMaxHealth) ? FMath::Max(1.f, InitialMaxHealth) : 100.f;
    const float EnergyMax = FMath::IsFinite(InitialMaxEnergy) ? FMath::Max(1.f, InitialMaxEnergy) : 100.f;
    SetNumericAttributeBase(UAMEAttributeSet::GetMaxHealthAttribute(), HealthMax);
    SetNumericAttributeBase(UAMEAttributeSet::GetHealthAttribute(), HealthMax);
    SetNumericAttributeBase(UAMEAttributeSet::GetMaxEnergyAttribute(), EnergyMax);
    SetNumericAttributeBase(UAMEAttributeSet::GetEnergyAttribute(), EnergyMax);
    GetGameplayAttributeValueChangeDelegate(UAMEAttributeSet::GetHealthAttribute())
        .AddUObject(this, &UAMEAbilitySystemComponent::HealthChanged);
    for (const auto& Ability : StartupAbilities)
        if (Ability) GiveAbility(FGameplayAbilitySpec(Ability, 1, INDEX_NONE, GetOwner()));
}

void UAMEAbilitySystemComponent::ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
    // UE 5.8 Pawn.h ReceiveControllerChangedDelegate covers authority and owning-client OnRep_Controller.
    InitAbilityActorInfo(GetOwner(), GetOwner());
}

UAMEAttributeSet* UAMEAbilitySystemComponent::GetVitals() const
{
    return const_cast<UAMEAttributeSet*>(GetSet<UAMEAttributeSet>());
}

bool UAMEAbilitySystemComponent::IsDefeated() const
{
    const auto* Vitals = GetVitals();
    return Defeat.IsDefeated() || HasMatchingGameplayTag(AMETags::Defeated)
        || (Vitals && Vitals->GetHealth() <= 0);
}

bool UAMEAbilitySystemComponent::CanAct() const
{
    return GetVitals() && !IsDefeated() && !HasMatchingGameplayTag(AMETags::Disabled);
}

void UAMEAbilitySystemComponent::HealthChanged(const FOnAttributeChangeData& Data)
{
    if (!Defeat.Update(GetOwner()->HasAuthority(), Data.NewValue)) return;
    // UE 5.8 ASC::SetLooseGameplayTagCount(Tag, Count, TagRepState) replicates to owner and proxies.
    SetLooseGameplayTagCount(AMETags::Defeated, 1, EGameplayTagReplicationState::TagAndCountToAll);
    CancelAllAbilities();
    OnDefeated.Broadcast(GetAvatarActor());
}

void UAMEAbilitySystemComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (APawn* Pawn = Cast<APawn>(GetOwner()))
        Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &UAMEAbilitySystemComponent::ControllerChanged);
    GetGameplayAttributeValueChangeDelegate(UAMEAttributeSet::GetHealthAttribute()).RemoveAll(this);
    Super::EndPlay(Reason);
}

void UAMEAbilitySystemComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMEAbilitySystemComponent, TeamId);
}
