#pragma once

#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "../Core/AMEMeleeRecoil.h"
#include "AMEMeleeOpponent.generated.h"

class UAMEAbilitySystemComponent;
class UAnimMontage;
class UAnimSequence;
class UStateTreeComponent;
struct FAMEOpponentTask;
struct FOnAttributeChangeData;

UENUM()
enum class EAMEOpponentPose : uint8
{
    Idle,
    Walk,
    Attack,
    Hit,
    Defeated,
    Deflected
};

USTRUCT()
struct FAMEOpponentLightStep
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Light Swing")
    TObjectPtr<UAnimSequence> Animation;

    UPROPERTY(EditAnywhere, Category="Light Swing", meta=(ClampMin="0", Units="s"))
    float ContactTime = 0.f;

    // A positive source-clip position joins the next swing. Zero plays the full clip.
    UPROPERTY(EditAnywhere, Category="Light Swing", meta=(ClampMin="0", Units="s"))
    float JoinTime = 0.f;

    // Retained for already-authored combo assets.
    UPROPERTY()
    FVector LocalSwingDirection = FVector::ZeroVector;
};

USTRUCT()
struct FAMEOpponentDirectionalReactions
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Hit Reaction")
    TMap<EAMEMeleeRecoil, TObjectPtr<UAnimSequence>> Clips;
};

USTRUCT()
struct FAMEOpponentPresentation
{
    GENERATED_BODY()

    UPROPERTY()
    EAMEOpponentPose Pose = EAMEOpponentPose::Idle;

    UPROPERTY()
    uint8 Revision = 0;

    UPROPERTY()
    int32 Step = 0;

    UPROPERTY()
    TObjectPtr<UAnimSequence> HitReaction;

    UPROPERTY()
    double StartedAt = 0.;
};

UCLASS()
class AME_API AAMEMeleeOpponent : public ACharacter, public IAbilitySystemInterface
{
    GENERATED_BODY()

public:
    AAMEMeleeOpponent();
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend struct FAMEOpponentTask;

    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UAMEAbilitySystemComponent> AbilitySystem;

    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UStateTreeComponent> Behavior;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> IdleAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> WalkAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> AttackAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> HitAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TMap<EAMEMeleeRecoil, TObjectPtr<UAnimSequence>> DirectionalHitReactions;

    // Sparse directional overrides by response name, such as a stronger backward recoil.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TMap<FName, FAMEOpponentDirectionalReactions> DirectionalHitReactionOverrides;

    // Legacy reaction names for hits without directional recoil.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TMap<FName, TObjectPtr<UAnimSequence>> HitReactionsByName;

    // Legacy damage contexts can still carry the source montage.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TMap<TObjectPtr<UAnimMontage>, TObjectPtr<UAnimSequence>> HitReactionsByMontage;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> DefeatAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> DeflectAnimation;

    // Disable on a placed opponent to practice hits against a stationary target.
    UPROPERTY(EditInstanceOnly, Category="Enemy|Exchange")
    bool bEngagePlayers = true;

    UPROPERTY(EditInstanceOnly, Category="Enemy|Exchange")
    bool bPreventDefeat = false;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1", Units="cm"))
    float AcquisitionRadius = 650.f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1", Units="cm"))
    float ApproachDistance = 90.f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1", Units="cm"))
    float StrikeDistance = 100.f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="0.01", Units="s"))
    float StrikeTime = 0.76f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange")
    TArray<FAMEOpponentLightStep> LightCombo;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="0.1", Units="s"))
    float RecoveryTime = 1.25f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1"))
    float Damage = 15.f;

    UPROPERTY(ReplicatedUsing=OnRep_Presentation)
    FAMEOpponentPresentation Presentation;

    TWeakObjectPtr<APawn> Target;
    TWeakObjectPtr<AActor> RecoveryAttacker;
    double ImpactAt = 0.;
    double AnimationEndsAt = 0.;
    double ReadyAt = 0.;
    double HitTurnStartsAt = 0.;
    bool bAwaitingKnockbackTravel = false;
    bool bTurnOnImpact = false;

    bool Approach(double Now);
    bool BeginAttack(double Now, int32 Step = 0);
    bool AdvanceAttack(double Now);
    bool Recover(double Now);
    APawn* FindTarget(float Radius) const;
    bool IsLiveTarget(const APawn* Pawn) const;
    void StopApproach();
    void HealthChanged(const FOnAttributeChangeData& Data);
    bool IsInBulkKnockbackTravel();
    void TurnDuringHitRecovery(double Now, float DeltaSeconds);
    void Show(EAMEOpponentPose Pose, int32 Step = 0, UAnimSequence* HitReaction = nullptr);
    UFUNCTION() void OnRep_Presentation();
};
