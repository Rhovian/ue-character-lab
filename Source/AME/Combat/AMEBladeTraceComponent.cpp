#include "AMEBladeTraceComponent.h"

#include "AMEAttackWindow.h"
#include "Core/AMEGameplayLibrary.h"
#include "ACMCollisionsMasterComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"

DEFINE_LOG_CATEGORY(LogAMECombat);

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

const TCHAR* UAMEBladeTraceComponent::GetConfigurationError(UAbilitySystemComponent* ASC, bool bHeavy) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    const UWorld* World = GetWorld();
    const AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
    if (!Character || !Mesh) return TEXT("Blade component requires a character with a hidden mannequin mesh");
    if (!Moveset) return TEXT("Assign Moveset on the blade component template");
    if (!ASC) return TEXT("Shared ASC missing");
    if (ASC->GetAvatarActor() != Character) return TEXT("ASC avatar must be the engineer");
    if (!ASC->AbilityActorInfo.IsValid() || ASC->AbilityActorInfo->SkeletalMeshComponent.Get() != Mesh)
        return TEXT("ASC actor info must use the hidden mannequin mesh");
    if (Mesh->VisibilityBasedAnimTickOption != EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones)
        return TEXT("Hidden mannequin must always tick pose and refresh bones");
    if (Mesh->bEnableUpdateRateOptimizations) return TEXT("Disable update-rate optimizations on hidden mannequin");
    if (!GameMode || !GameMode->FindComponentByClass<UACMCollisionsMasterComponent>())
        return TEXT("Authoritative game mode requires ACF collision master");
    return GetMove(bHeavy).GetConfigurationError(Mesh);
}

bool UAMEBladeTraceComponent::CanBegin(UAbilitySystemComponent* ASC, bool bHeavy) const
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || SwingAbility)
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected: no authority or another swing is active"));
        return false;
    }
    if (const TCHAR* Error = GetConfigurationError(ASC, bHeavy))
    {
        UE_LOG(LogAMECombat, Warning, TEXT("%s %s attack rejected: %s"), *GetNameSafe(GetOwner()),
            bHeavy ? TEXT("heavy") : TEXT("light"), Error);
        return false;
    }
    if (!UAMEGameplayLibrary::CanAttack(ASC))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Attack rejected by Core live/disabled/defeated check"));
        return false;
    }
    return true;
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
    // ACF ignores the owner; Core owns target/team/live-state and damage/chip validation.
    if (IsInActiveWindow()
        && !UAMEGameplayLibrary::ApplyDamage(SourceASC, Hit, Move.Damage, bHeavySwing, Move.BlockChipFraction))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade hit rejected by Core damage eligibility/tuning: %s"),
            *GetNameSafe(Hit.GetActor()));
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
