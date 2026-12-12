#pragma once

#include "ActiveGameplayEffectHandle.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "Engine/NetSerialization.h"
#include "Engine/TimerHandle.h"
#include "AMEMeleeContact.h"
#include "AMEMeleeComponent.generated.h"

class AController;
class ACharacter;
class APawn;
class UAMEAbilitySystemComponent;
struct FAnimMontageInstance;

DECLARE_LOG_CATEGORY_EXTERN(LogAMECombat, Log, All);

// One server-observed melee contact: a move, where it landed and its weight.
struct FAMEMeleeStrike
{
    FAMEMeleeStrike(const FAMEMeleeMove& Move, const FHitResult& InHit, bool bInHeavy)
        : Hit(InHit), Damage(Move.Damage), bHeavy(bInHeavy), BlockChipFraction(Move.BlockChipFraction),
          Response(Move.ImpactResponse)
    {
    }

    FHitResult Hit;
    float Damage = 0.f;
    bool bHeavy = false;
    // Applies to a target that blocks by tag alone. A guard uses its own chip fraction.
    float BlockChipFraction = .05f;
    // Names the defender's reaction and brings this move's knockback in place of the contact rules' distance.
    const UAMEMeleeImpactResponse* Response = nullptr;
    // Replaces the attacker's default weapon for this move.
    UAMEWeaponContact* Weapon = nullptr;
};

// What both sides of a resolved contact are told.
struct FAMEMeleeContact
{
    EAMEContactOutcome Outcome = EAMEContactOutcome::Clean;
    bool bHeavy = false;
    // Horizontal travel in the defender's frame and in the world, and the defender's facing, all at contact.
    EAMEMeleeRecoil Recoil = EAMEMeleeRecoil::Backward;
    FVector Travel = FVector::ZeroVector;
    float ContactYaw = 0.f;
    AActor* Attacker = nullptr;
    AActor* Defender = nullptr;
    const UAMEMeleeImpactResponse* Response = nullptr;
};

USTRUCT()
struct FAMEGuardPresentation
{
    GENERATED_BODY()

    UPROPERTY()
    EAMEGuardPhase Phase = EAMEGuardPhase::None;

    UPROPERTY()
    double StartedAt = 0.;
};

USTRUCT()
struct FAMEHitReactionState
{
    GENERATED_BODY()

    UPROPERTY()
    double StartedAt = -1.;

    // How long the clip plays.
    UPROPERTY()
    float Duration = 0.f;

    // How long the reaction holds its owner. After it the clip only plays out, until its owner acts.
    UPROPERTY()
    float Commit = 0.f;

    UPROPERTY()
    bool bHeavy = false;

    UPROPERTY()
    bool bTurnOnImpact = false;

    UPROPERTY()
    float FacingYaw = 0.f;

    UPROPERTY()
    TObjectPtr<UAnimMontage> Clip;

    UPROPERTY()
    TObjectPtr<AActor> Attacker;

    UPROPERTY()
    float PlayRate = 1.f;
};

// The melee core every combatant shares. One contact path resolves the guard, applies damage, plays the
// project's contact rules, and runs the defender's hit reaction or guard phase with its movement hold and its
// turn back to the attacker. Owners add only what is theirs: how a strike is detected, when they want to guard,
// and the clips.
UCLASS(ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMEMeleeComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UAMEMeleeComponent();
    static UAMEMeleeComponent* Find(const AActor* Actor);

    // The sound and effect of what this character strikes with.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AME|Melee")
    TObjectPtr<UAMEWeaponContact> WeaponContact;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AME|Melee")
    FAMEGuardTuning Guard;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AME|Melee")
    FAMEGuardClips GuardClips;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AME|Melee")
    TObjectPtr<UAMEHitReactionSet> Reactions;

    static const FName KnockbackSourceName;
    static const FName ReactionHoldName;

    // Attacker, authority only. True when damage was applied. A deflected strike applies none.
    bool Strike(const FAMEMeleeStrike& Strike);
    void EmitSwing(const FVector& Location);

    // Authority only. A player's input or an AI's intent to guard. A press during a light reaction follows it.
    void SetGuardHeld(bool bHeld);
    // A practice switch: this guard deflects every contact it covers, however long it has been up.
    void SetDeflectsEverything(bool bDeflects) { bDeflectsEverything = bDeflects; }
    void CancelGuard(bool bPlayEnd = false);
    bool IsGuardRaised() const { return bGuardRaised; }
    bool GuardCovers(const AActor* Attacker) const;
    // The attacker this guard deflected, while it is still open to a light or heavy counter.
    UAMEAbilitySystemComponent* GetOpenedAttacker(bool bHeavy) const;
    void ClearOpening();
    // Ends the reaction, the guard and any opening, as on defeat or a change of controller.
    void ResetCombatState();
    // Turns a server-driven character to a target with the same bounded turn a hit recovery uses.
    void TurnToFace(AActor* Target, float Seconds);
    void StopRecoveryFacing();

    // Every machine. A reaction montage plays on the owner's mesh. The owner's rig shows the guard phase clip
    // its own way and reads it when OnPresentationChanged fires.
    bool IsReacting() const { return HitReaction.StartedAt >= 0.; }
    // The part of a reaction that holds its owner. The rest of the clip gives way to a guard, a swing or a step.
    bool IsCommitted() const
    {
        return IsReacting() && GetPresentationTime() < HitReaction.StartedAt + HitReaction.Commit;
    }
    // Authority. A reaction's hold, or the rest of it after a guard press ended the reaction.
    bool IsRecoveringFromHit() const;
    // Ends a reaction that is only playing out, for an owner about to act.
    void ReleaseReaction() { if (IsReacting() && !IsCommitted()) EndHitReaction(); }
    bool IsRecoveringFacing() const { return RecoveryAttacker.IsValid(); }
    EAMEGuardPhase GetGuardPhase() const { return GuardPresentation.Phase; }
    UAnimSequenceBase* GetGuardClip(float& Position, double& StartedAt, bool& bLoop) const;
    // For rigs that layer other poses around a reaction montage.
    int32 GetReactionMontageID() const { return PlayedReactionID; }
    bool IsReleasedReaction(const FAnimMontageInstance& Instance) const;
    double GetPresentationTime() const;
    double GetRecoveryTurnStart() const { return RecoveryTurnStart; }
    float GetRecoveryFacingYaw() const { return RecoveryFacingYaw; }

    // Every machine, when the reaction or the guard phase changes.
    FSimpleMulticastDelegate OnPresentationChanged;
    // Authority, on the defender and on the attacker, once the contact has resolved.
    TMulticastDelegate<void(const FAMEMeleeContact&)> OnStruck;
    TMulticastDelegate<void(const FAMEMeleeContact&)> OnStrikeResolved;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    bool bGuardRaised = false;
    bool bDeflectAvailable = false;
    bool bDeflectsEverything = false;
    bool bReportedGuardClips = false;
    double GuardRaisedAt = 0.;
    // When a guard press can next deflect.
    double DeflectReadyAt = 0.;
    // A reaction to a hit ends on a guard press. A deflected swing's recoil does not.
    bool bGuardEndsReaction = false;
    double SwingReadyAt = 0.;
    TWeakObjectPtr<UAMEAbilitySystemComponent> OpenedAttacker;
    FActiveGameplayEffectHandle OpeningHandle;
    bool bOpeningRequiresHeavy = false;
    uint32 FeedbackSerial = 0;

    UPROPERTY(ReplicatedUsing = OnRep_GuardPresentation)
    FAMEGuardPresentation GuardPresentation;
    UPROPERTY(ReplicatedUsing = OnRep_HitReaction)
    FAMEHitReactionState HitReaction;
    FTimerHandle HitReactionTimer;
    int32 PlayedReactionID = INDEX_NONE;
    int32 ReleasedReactionID = INDEX_NONE;
    bool bReactionShown = false;
    bool bAwaitingKnockbackTravel = false;
    uint16 HitReactionHoldID = 0;
    TWeakObjectPtr<AActor> RecoveryAttacker;
    double RecoveryTurnStart = 0.;
    float RecoveryTurnDuration = 0.f;
    float RecoveryTurnAlpha = 0.f;
    float RecoveryFacingYaw = 0.f;

    void PlayContact(const FAMEMeleeContact& Contact, const FAMEMeleeStrike& Strike);
    // Where a contact shows and sounds: on the defender's guarding blade when the guard took the strike, and
    // otherwise on the defender's body where the blade came nearest. The sweep's own impact point is on the
    // capsule, well outside both. OutNormal points from there back at the blade.
    static FVector FindContactPoint(const FAMEMeleeContact& Contact, const FHitResult& Hit, FVector& OutNormal);
    void Struck(const FAMEMeleeContact& Contact);

    bool CanHoldGuard() const;
    void TryRaiseGuard(double PressedAt);
    void LowerGuard();
    void SetGuardPhase(EAMEGuardPhase Phase);
    // How far into its clip the current guard phase is.
    double GetGuardElapsed() const;
    EAMEContactOutcome ResolveGuard(UAMEAbilitySystemComponent& Attacker, bool bHeavy, float& OutChipFraction);
    bool OpenAttacker(UAMEAbilitySystemComponent& Defender, UAMEAbilitySystemComponent& Attacker, bool bHeavy);

    // Stall is the animation time a freeze takes from the clip, which the reaction then lasts longer by.
    bool BeginReaction(UAnimMontage* Clip, bool bOwnLength, bool bHeavy, bool bTurnOnImpact, float FacingYaw,
        AActor* Attacker, float Stall = 0.f);
    void PresentReaction(ACharacter& Character, UAnimMontage& Montage);
    bool StopReactionPresentation();
    void EndHitReaction(bool bKeepFacing = false);
    void FinishHitReaction();
    void FinishReactionIfDue();
    void RefreshTick();

    UFUNCTION()
    void OnRep_GuardPresentation();
    UFUNCTION()
    void OnRep_HitReaction();
    UFUNCTION()
    void MaintainHitFacing(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);
    UFUNCTION()
    void OwnerDefeated(AActor* Avatar);
    UFUNCTION()
    void ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastHitstop(ACharacter* Target, float Seconds, float SlowDelay, float SlowSeconds, float SlowRate);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastContact(UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome, bool bHeavy,
        FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, AActor* Defender, uint32 EventId);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastSwing(UAMEWeaponContact* Weapon, FVector_NetQuantize Location);
};
