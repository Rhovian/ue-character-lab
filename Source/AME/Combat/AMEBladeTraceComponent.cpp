#include "AMEBladeTraceComponent.h"

#include "../Core/AMEGameplayLibrary.h"
#include "ACMCollisionsMasterComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Animation/AnimMontage.h"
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
        const AGameModeBase* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr;
        if (UACMCollisionsMasterComponent* Master = GameMode
            ? GameMode->FindComponentByClass<UACMCollisionsMasterComponent>() : nullptr)
        {
            // Non-physics meshes finish pose/queued notifies before sweeps. Physics blending
            // dispatches in EndPhysics instead, so that window may run one frame later.
            Master->AddTickPrerequisiteComponent(Character->GetMesh());
        }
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
    // ACF 4.6 UpdateCollisions/StopSingleTrace already owns per-trace per-swing deduplication.
    // Exactly one montage notify state owns this trace window; no per-frame restarts.
    FTraceInfo Trace;
    Trace.StartSocket = Move.BladeStart;
    Trace.EndSocket = Move.BladeEnd;
    Trace.Radius = Move.TraceRadius;
    SetTraceConfig(BladeTraceName, Trace);
    return true;
}

bool UAMEBladeTraceComponent::MatchesNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation) const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    return Character && Character->HasAuthority() && Mesh == Character->GetMesh()
        && SwingAbility && Animation == Move.Montage.Get();
}

bool UAMEBladeTraceComponent::IsSwingPlaying() const
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !SwingAbility || !SourceASC
        || SourceASC->GetAnimatingAbility() != SwingAbility || SourceASC->GetCurrentMontage() != Move.Montage)
    {
        return false;
    }
    return true;
}

void UAMEBladeTraceComponent::BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation)
{
    if (MatchesNotify(Mesh, Animation) && IsSwingPlaying())
    {
        // UE 5.8 AnimInstance::TriggerAnimNotifies begins each queued state once, including
        // intervals crossed within one update. ACF retains its per-swing ignore/crossframe state.
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade notify begin: %s"), *GetNameSafe(GetOwner()));
        StartSingleTrace(BladeTraceName);
    }
}

void UAMEBladeTraceComponent::EndBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation)
{
    if (MatchesNotify(Mesh, Animation))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade notify end: %s"), *GetNameSafe(GetOwner()));
        CloseWindow();
    }
}

void UAMEBladeTraceComponent::HandleBladeHit(const FHitResult& Hit)
{
    // ACF ignores the owner; Core owns target/team/live-state and damage/chip validation.
    if (IsSwingPlaying() && IsTraceActive(BladeTraceName)
        && !UAMEGameplayLibrary::ApplyDamage(SourceASC, Hit, Move.Damage, bHeavySwing, Move.BlockChipFraction))
    {
        UE_LOG(LogAMECombat, Verbose, TEXT("Blade hit rejected by Core damage eligibility/tuning: %s"),
            *GetNameSafe(Hit.GetActor()));
    }
}

void UAMEBladeTraceComponent::CloseWindow()
{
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
}

void UAMEBladeTraceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    FinishSwing(SwingAbility);
    OnCollisionDetected.RemoveDynamic(this, &UAMEBladeTraceComponent::HandleBladeHit);
    Super::EndPlay(Reason);
}
