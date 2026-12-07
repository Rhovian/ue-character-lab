#pragma once

#include "CoreMinimal.h"
#include "ACMCollisionManagerComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "Engine/NetSerialization.h"
#include "Engine/TimerHandle.h"
#include "AMEEngineerMoveset.h"
#include "AMEBladeTraceComponent.generated.h"

class UAbilitySystemComponent;
class UAMEAbilitySystemComponent;
class ACharacter;
class UAnimInstance;
struct FAnimMontageInstance;
class UGameplayAbility;
class UAnimSequenceBase;
class UCharacterMovementComponent;
class USkeletalMeshComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogAMECombat, Log, All);

enum class EAMEGuardImpact : uint8 { None, Blocked, Deflected };

UENUM()
enum class EAMEDaggerCue : uint8 { LightImpact, HeavyImpact, Swing, Guard, Deflect };

UENUM()
enum class EAMEGuardPhase : uint8 { None, Start, Loop, Hit, End };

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

    UPROPERTY()
    float Duration = 0.f;

    UPROPERTY()
    bool bHeavy = false;

    UPROPERTY()
    float FacingYaw = 0.f;

    UPROPERTY()
    TObjectPtr<UAnimMontage> Montage;

    UPROPERTY()
    TObjectPtr<AActor> Attacker;

    UPROPERTY()
    float PlayRate = 1.f;
};

// Owns movement commitment and the authority's blade trace for one GAS swing.
UCLASS(ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMEBladeTraceComponent : public UACMCollisionManagerComponent
{
    GENERATED_BODY()

public:
    UAMEBladeTraceComponent();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AME|Combat")
    TObjectPtr<UAMEEngineerMoveset> Moveset;

    bool CanUseMovingHeavy() const;
    bool TryBufferLightAttack();
    bool CanBegin(UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy, int32 LightStep = 0) const;
    bool BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy,
        int32 LightStep = 0);
    void ReleaseMovement(UGameplayAbility* Ability);
    void FinishSwing(UGameplayAbility* Ability);
    const FAMEAttackMove& GetSwingMove() const { return Move; }

    // Only the owning controller's trusted server input/impact paths call these.
    void SetGuardHeld(bool bHeld);
    EAMEGuardImpact ResolveGuardImpact(UAMEAbilitySystemComponent* Attacker, bool bHeavy, float& OutChipFraction);
    void PlayHitReaction(bool bHeavy, EAMEMeleeRecoil Recoil, float ContactYaw, AActor* Attacker);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    UPROPERTY(Transient)
    TObjectPtr<UGameplayAbility> SwingAbility;
    UPROPERTY(Transient)
    TObjectPtr<UAbilitySystemComponent> SourceASC;
    UPROPERTY(Transient)
    FAMEAttackMove Move;
    bool bHeavySwing = false;
    TWeakObjectPtr<UCharacterMovementComponent> SwingMovement;
    uint16 HoldSourceID = 0;
    double SavedYawRate = 0;
    bool bSavedControllerYaw = false;

    FAMEAttackMove GetMove(bool bHeavy, bool bMovingHeavy, int32 LightStep) const;
    const TCHAR* GetConfigurationError(UAbilitySystemComponent* ASC, const FAMEAttackMove& Attack) const;
    friend class UAMEEngineerAttackAbility;
    bool HasLightFollowup(int32 LightStep) const;
    bool IsLightJoinReady(int32 LightStep, float Position);
    friend class UAMEBladeWindowNotifyState;
    bool MatchesNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation) const;
    bool IsSwingPlaying() const;
    void BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation);
    void EndBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation);
    void CloseWindow();
    UFUNCTION()
    void HandleBladeHit(const FHitResult& Hit);
    bool ApplyDaggerHit(const FHitResult& Hit);
    TWeakObjectPtr<AActor> ComboLockTarget;
    FVector ComboLockDirection = FVector::ZeroVector;
    UFUNCTION(NetMulticast, Reliable)
    void MulticastDaggerHitstop(ACharacter* Target, float Seconds);
    uint32 DaggerFeedbackSerial = 0;
    void EmitDaggerFeedback(EAMEDaggerCue Cue, const FVector& Location, const FVector& Normal = FVector::ZeroVector);
    UFUNCTION(NetMulticast, Reliable)
    void MulticastDaggerFeedback(
        EAMEDaggerCue Cue, FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, uint32 EventId);

    friend class UAMEWeaponStanceComponent;
    friend class UAMECombatLockOnComponent;
    friend class UAMEWeaponArmsAnimInstance;
    UPROPERTY(ReplicatedUsing = OnRep_GuardPresentation)
    FAMEGuardPresentation GuardPresentation;
    bool bGuardHeld = false;
    bool bDeflectAvailable = false;
    double GuardRaisedAt = 0.;
    double BufferedGuardPressedAt = -1.;
    TWeakObjectPtr<UAMEAbilitySystemComponent> OpenedAttacker;
    FActiveGameplayEffectHandle OpeningHandle;
    bool bOpeningRequiresHeavy = false;
    TWeakObjectPtr<AActor> ConfirmedRiposteHit;

    void BindGuard(ACharacter& Character);
    void UnbindGuard();
    bool CanHoldGuard() const;
    void TryRaiseGuard(double PressedAt);
    void CancelGuard(bool bPlayEnd = false);
    void UpdateGuard();
    void SetGuardPhase(EAMEGuardPhase Phase);
    UAnimMontage* GetGuardMontage(EAMEGuardPhase Phase) const;
    UAnimMontage* GetGuardPresentation(float& Position, double& StartedAt, bool& bLoop) const;
    bool OpenAttacker(UAMEAbilitySystemComponent& Defender, UAMEAbilitySystemComponent& Attacker, bool bHeavy);
    UAMEAbilitySystemComponent* GetMatchingOpenedAttacker(bool bHeavy) const;
    void ClearOpening();
    void TryConfirmedRiposte();
    UFUNCTION()
    void OnRep_GuardPresentation();
    UFUNCTION()
    void GuardControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
    UFUNCTION()
    void GuardOwnerDefeated(AActor* Avatar);

    UPROPERTY(ReplicatedUsing = OnRep_HitReaction)
    FAMEHitReactionState HitReaction;
    FTimerHandle HitReactionTimer;
    int32 PlayedHitReactionID = INDEX_NONE;
    int32 ReleasedLightReactionID = INDEX_NONE;
    bool bPlayedLightReaction = false;
    uint16 HitReactionHoldID = 0;
    TWeakObjectPtr<AActor> RecoveryAttacker;
    double RecoveryTurnStart = 0.;
    float RecoveryTurnDuration = 0.f;
    float RecoveryTurnAlpha = 0.f;
    float RecoveryFacingYaw = 0.f;
    UFUNCTION()
    void OnRep_HitReaction();
    double HitReactionTime() const;
    UFUNCTION()
    void MaintainHitFacing(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);
    void StopHitRecoveryFacing();
    void StopHitReactionPresentation();
    void EndHitReaction(bool bKeepFacing = false);
    void FinishHitReaction();
    void FinishLightHitReactionIfDue();
    bool IsReleasedLightReaction(const FAnimMontageInstance& Instance) const;
    bool HasStanceBlockingMontage(const UAnimInstance& Anim, bool bAllowFadingAttack = false) const;
};
