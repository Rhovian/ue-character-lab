#include "AMEBladeTraceComponent.h"

#include "AMEAttackWindow.h"
#include "AMECombatDamageAdapter.h"
#include "ACMCollisionsMasterComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"

namespace
{
const FName BladeTraceName(TEXT("AME_M1_Blade"));
}

UAMEBladeTraceComponent::UAMEBladeTraceComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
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
    DamageAdapter = GetOwner()->FindComponentByClass<UAMECombatDamageAdapter>();
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        SetupCollisionManager(Character->GetMesh(), { ECC_Pawn });
        SetActorOwner(GetOwner());
    }
    OnCollisionDetected.AddDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
}

const FAMEAttackMove& UAMEBladeTraceComponent::GetMove(bool bHeavy) const
{
    check(Moveset);
    return bHeavy ? Moveset->Heavy : Moveset->Light;
}

bool UAMEBladeTraceComponent::CanBegin(UAbilitySystemComponent* ASC, bool bHeavy) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
    USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    return GetOwner()->HasAuthority() && !SwingAbility && Moveset && DamageAdapter && ASC
        && ASC->GetAvatarActor() == Character && ASC->AbilityActorInfo.IsValid()
        && ASC->AbilityActorInfo->SkeletalMeshComponent.Get() == Mesh
        && Mesh && Mesh->VisibilityBasedAnimTickOption == EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones
        && GameMode && GameMode->FindComponentByClass<UACMCollisionsMasterComponent>()
        && GetMove(bHeavy).IsValidFor(Mesh) && DamageAdapter->CanAttack(ASC);
}

bool UAMEBladeTraceComponent::BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy)
{
    if (!Ability || !CanBegin(ASC, bHeavy))
    {
        return false;
    }
    SwingAbility = Ability;
    SourceASC = ASC;
    Move = GetMove(bHeavy);
    bHeavySwing = bHeavy;
    bWindowOpened = false;
    bWindowClosed = false;
    // ACF 4.6 UpdateCollisions/StopSingleTrace already owns per-trace per-swing deduplication.
    // Use exactly one trace per exchange, and never reopen it on a timeline rewind.
    FTraceInfo Trace;
    Trace.StartSocket = Move.BladeStart;
    Trace.EndSocket = Move.BladeEnd;
    Trace.Radius = Move.TraceRadius;
    SetTraceConfig(BladeTraceName, Trace);
    // The lead's collision master must evaluate current pose and window state before tracing.
    USkeletalMeshComponent* Mesh = CastChecked<ACharacter>(GetOwner())->GetMesh();
    AddTickPrerequisiteComponent(Mesh);
    UACMCollisionsMasterComponent* Master = GetWorld()->GetAuthGameMode()
        ->FindComponentByClass<UACMCollisionsMasterComponent>();
    Master->AddTickPrerequisiteComponent(this);
    SetComponentTickEnabled(true);
    return true;
}

bool UAMEBladeTraceComponent::IsInActiveWindow() const
{
    if (!GetOwner()->HasAuthority() || !SwingAbility || !SourceASC || bWindowClosed
        || SourceASC->GetAnimatingAbility() != SwingAbility || SourceASC->GetCurrentMontage() != Move.Montage)
    {
        return false;
    }
    UAnimInstance* Anim = CastChecked<ACharacter>(GetOwner())->GetMesh()->GetAnimInstance();
    return Anim && !Anim->Montage_GetIsStopped(Move.Montage)
        && AMECombat::IsActive(Anim->Montage_GetPosition(Move.Montage), Move.StartupSeconds, Move.ActiveSeconds);
}

void UAMEBladeTraceComponent::TickComponent(float DeltaTime, ELevelTick TickType,
    FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (IsInActiveWindow())
    {
        if (!bWindowOpened)
        {
            bWindowOpened = true;
            StartSingleTrace(BladeTraceName);
        }
    }
    else if (bWindowOpened && !bWindowClosed)
    {
        CloseWindow();
    }
}

void UAMEBladeTraceComponent::HandleBladeHit(const FHitResult& Hit)
{
    if (IsInActiveWindow() && IsValid(Hit.GetActor()) && Hit.GetActor() != GetOwner()
        && IsValid(DamageAdapter) && DamageAdapter->CanAttack(SourceASC))
    {
        DamageAdapter->ApplyHit(SourceASC, Hit, Move.Damage, bHeavySwing);
    }
}

void UAMEBladeTraceComponent::CloseWindow()
{
    bWindowClosed = true;
    StopSingleTrace(BladeTraceName);
}

void UAMEBladeTraceComponent::FinishSwing(UGameplayAbility* Ability)
{
    if (SwingAbility != Ability)
    {
        return;
    }
    CloseWindow();
    SwingAbility = nullptr;
    SourceASC = nullptr;
    SetComponentTickEnabled(false);
}

void UAMEBladeTraceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    FinishSwing(SwingAbility);
    OnCollisionDetected.RemoveDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
    Super::EndPlay(Reason);
}
