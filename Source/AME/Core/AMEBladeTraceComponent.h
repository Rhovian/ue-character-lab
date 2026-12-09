#pragma once

#include "CoreMinimal.h"
#include "ACMCollisionManagerComponent.h"
#include "AMEBladeMoveset.h"
#include "AMECombatControls.h"
#include "AMEMeleeComponent.h"
#include "AMEBladeTraceComponent.generated.h"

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
    bool TryBufferLightAttack();
    bool CanBegin(UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy, int32 LightStep = 0) const;
    bool BeginSwing(UGameplayAbility* Ability, UAbilitySystemComponent* ASC, bool bHeavy, bool bMovingHeavy,
        int32 LightStep = 0);
    void ReleaseMovement(UGameplayAbility* Ability);
    void FinishSwing(UGameplayAbility* Ability);
    const FAMEBladeMove& GetSwingMove() const { return Move; }
    virtual bool HandleAttack(bool bHeavy, TSubclassOf<UGameplayAbility>& Ability) override;
    virtual bool AllowsGuard() const override { return Moveset && !SwingAbility; }
    virtual bool InterruptForReaction() override;

    // What an owner's presentation layers read.
    bool IsSwinging() const { return SwingAbility != nullptr; }
    bool HoldsSwingMovement() const { return SwingMovement.IsValid(); }
    // From the start of a move until its blade window opens.
    bool IsWindingUp() const { return SwingAbility && !bWindowOpened; }
    // The target and line a chain committed to when it began.
    AActor* GetComboLock(FVector& OutDirection) const;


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
    TWeakObjectPtr<UCharacterMovementComponent> SwingMovement;
    uint16 HoldSourceID = 0;
    double SavedYawRate = 0;
    bool bSavedControllerYaw = false;

    FAMEBladeMove GetMove(bool bHeavy, bool bMovingHeavy, int32 LightStep) const;
    const TCHAR* GetConfigurationError(UAbilitySystemComponent* ASC, const FAMEBladeMove& Attack) const;
    friend class UAMEBladeAttackAbility;
    bool HasLightFollowup(int32 LightStep) const;
    bool IsContactResolved(float Position);
    friend class UAMEBladeWindowNotifyState;
    bool MatchesNotify(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation) const;
    bool IsSwingPlaying() const;
    void BeginBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation);
    void EndBladeWindow(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Animation);
    void CloseWindow();
    UFUNCTION()
    void HandleBladeHit(const FHitResult& Hit);
    bool ApplyBladeHit(const FHitResult& Hit);
    TWeakObjectPtr<AActor> ComboLockTarget;
    FVector ComboLockDirection = FVector::ZeroVector;

    // The shared melee core resolves this pawn's contacts, guard and hit reactions.
    UPROPERTY(Transient)
    TObjectPtr<UAMEMeleeComponent> Melee;
    TWeakObjectPtr<AActor> ConfirmedRiposteHit;

    UAMEAbilitySystemComponent* GetMatchingOpenedAttacker(bool bHeavy) const;
    void ClearOpening();
    void TryConfirmedRiposte();
};
