#pragma once

#include "CoreMinimal.h"
#include "ACMCollisionManagerComponent.h"
#include "AMEBladeMoveset.h"
#include "AMECombatControls.h"
#include "AMEMeleeComponent.h"
#include "AMEBladeTraceComponent.generated.h"

class UAMEBladeWindowNotifyState;
class UAbilitySystemComponent;
class UAMEAbilitySystemComponent;
class ACharacter;
class UAnimInstance;
class UGameplayAbility;
class UAnimSequenceBase;
class UCharacterMovementComponent;
class USkeletalMeshComponent;

// The attack driver every blade-wielding character shares: movement commitment and the authority's blade trace
// for one GAS swing, from a moveset whose guard and weapon it hands to the melee component.
UCLASS(ClassGroup = "AME", meta = (BlueprintSpawnableComponent))
class AME_API UAMEBladeTraceComponent : public UACMCollisionManagerComponent, public IAMECombatControls
{
    GENERATED_BODY()

public:
    UAMEBladeTraceComponent();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AME|Combat")
    TObjectPtr<UAMEBladeMoveset> Moveset;
    // For an owner that chooses its moveset at play, such as an equipped weapon stance.
    void SetMoveset(UAMEBladeMoveset* InMoveset);

    bool CanUseMovingHeavy() const;
    bool CanBegin(UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy, int32 Step = 0) const;
    bool BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy,
        int32 Step = 0);
    void ReleaseMovement(UGameplayAbility* Ability);
    void FinishSwing(UGameplayAbility* Ability);
    const FAMEBladeMove& GetSwingMove() const { return Move; }
    // The moveset's windup when it has both a windup clip and a heavy to branch into.
    const FAMEAttackWindup* GetWindup() const;
    virtual bool HandleAttack(EAMEAttackPress Press, TSubclassOf<UGameplayAbility>& Ability) override;
    virtual void ReleaseAttack() override;
    virtual bool AllowsGuard() const override { return Moveset && !SwingAbility; }
    virtual bool InterruptForReaction() override;

    // What an owner's presentation layers read.
    bool IsSwinging() const { return SwingAbility != nullptr; }
    bool HoldsSwingMovement() const { return SwingMovement.IsValid(); }
    // From the start of a move until its blade window opens.
    bool IsWindingUp() const { return SwingAbility && !bWindowOpened; }
    // The target and line a chain committed to when it began.
    AActor* GetComboLock(FVector& OutDirection) const;
    // An attack clip's root motion for this frame, without the part that would carry the owner inside the
    // moveset's strike distance of Target.
    FTransform LimitAdvance(const FTransform& Motion, const AActor* Target) const;


protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;

private:
    UPROPERTY(Transient)
    TObjectPtr<UGameplayAbility> SwingAbility;
    UPROPERTY(Transient)
    TObjectPtr<UAbilitySystemComponent> SourceASC;
    UPROPERTY(Transient)
    FAMEBladeMove Move;
    bool bHeavySwing = false;
    bool bWindowOpened = false;
    // The blades this swing traces, and whether a strike's window is open now.
    TArray<FAMEBlade> SwingBlades;
    bool bWindowLive = false;
    // The open window's own contact, when its strike names one.
    UPROPERTY(Transient)
    TObjectPtr<UAMEWeaponContact> StrikeContact;
    // The opening time of the last window whose swing has sounded.
    float SwingSoundedTo = -1.f;
    // Who this strike has hit, by any blade. Each of a move's windows is a strike of its own.
    TSet<TWeakObjectPtr<AActor>> StruckThisStrike;
    TArray<FAMEBlade> GetBlades(const UAnimMontage* Montage) const;
    friend class UAMEBladeTrailComponent;
    TWeakObjectPtr<UCharacterMovementComponent> SwingMovement;
    uint16 HoldSourceID = 0;
    double SavedYawRate = 0;
    bool bSavedControllerYaw = false;

    FAMEBladeMove GetMove(bool bHeavy, bool bMovingHeavy, int32 Step) const;
    // The chain this pawn is in, on the server. The owner's copy follows each move it is told to start.
    FAMEAttackChain Chain;
    // Set while the chain hands over from one move's ability to the next.
    bool bJoining = false;
    // Queues the light or the heavy of the next free position when the move before it can be joined.
    void QueuePress(EAMEAttackPress Press);
    void QueueMove(bool bHeavy);
    void DecideHeldPress(bool bHeavy);
    // Starts the chain a button held at rest turned out to ask for.
    void StartHeldPress(bool bHeavy);
    // The position to start now and its weight, spending the oldest queued press, or INDEX_NONE.
    int32 TakeJoin(float Position, bool& bOutHeavy);
    const TCHAR* GetConfigurationError(UAbilitySystemComponent* ASC, const FAMEBladeMove& Attack) const;
    friend class UAMEBladeAttackAbility;
    bool IsContactResolved(float Position);
    friend class UAMEBladeWindowNotifyState;
    bool MatchesNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation) const;
    bool IsSwingPlaying() const;
    void BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation,
        const UAMEBladeWindowNotifyState& Window);
    void EndBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation);
    void CloseWindow();
    // Plays the swing sound of each strike whose window is about to open, and of Opened if it has not sounded.
    void SoundSwing(const UAMEBladeWindowNotifyState* Opened = nullptr);
    // The root-motion step of an owner with nothing else shaping its swings.
    FTransform ConvertSwingMotion(const FTransform& Motion, UCharacterMovementComponent* Movement, float DeltaSeconds);
    UFUNCTION()
    void HandleBladeHit(const FHitResult& Hit);
    bool ApplyBladeHit(const FHitResult& Hit);
    TWeakObjectPtr<AActor> ComboLockTarget;
    FVector ComboLockDirection = FVector::ZeroVector;

    // The shared melee core resolves this pawn's contacts, guard and hit reactions.
    UPROPERTY(Transient)
    TObjectPtr<UAMEMeleeComponent> Melee;

    UAMEAbilitySystemComponent* GetMatchingOpenedAttacker(bool bHeavy) const;
    void ClearOpening();
};
