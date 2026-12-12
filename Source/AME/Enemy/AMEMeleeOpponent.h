#pragma once

#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "../Core/AMECombatControls.h"
#include "AMEMeleeOpponent.generated.h"

class UAMEAbilitySystemComponent;
class UAMEBladeTraceComponent;
class UAMEMeleeComponent;
class UAnimSequence;
class UAnimSequenceBase;
class UGameplayAbility;
class UStaticMeshComponent;
class UStateTreeComponent;
struct FAMEMeleeContact;
struct FAMEOpponentTask;

// The base pose under the opponent's montages. Attacks, hit reactions and guard phases come from the shared
// blade and melee components.
UENUM()
enum class EAMEOpponentPose : uint8
{
    Idle,
    Walk,
    Defeated
};

// The practice switches, placed on an opponent and switchable for every opponent during play.
enum class EAMEOpponentDrill : uint8 { Engage, Guard, Parry, Count };

// Which weight its attack presses are.
UENUM()
enum class EAMEOpponentAttacks : uint8
{
    Lights,
    Heavies,
    Mix
};

// An AI on the same combat components as the engineer. It decides where to walk, when to press attack and when
// to hold guard, and owns nothing of how a swing, a contact, a guard or a hit reaction works.
UCLASS()
class AME_API AAMEMeleeOpponent : public ACharacter, public IAbilitySystemInterface, public IAMECombatControls
{
    GENERATED_BODY()

public:
    AAMEMeleeOpponent();
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual bool InterruptForReaction() override;
    virtual AActor* GetLockedTarget() const override { return FindPlayer(AcquisitionRadius); }
    static void SwitchDrill(UWorld* World, EAMEOpponentDrill Switch, const TArray<FString>& Args);
    static void SwitchAttacks(UWorld* World, const TArray<FString>& Args);
    // The practice switches as the screen shows them, or nothing without an opponent in the world.
    static FString DescribeDrill(UWorld* World);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
    friend struct FAMEOpponentTask;

    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UAMEAbilitySystemComponent> AbilitySystem;

    // The shared melee core. This opponent's hit reactions are set on it.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy", meta=(AllowPrivateAccess="true"))
    TObjectPtr<UAMEMeleeComponent> Melee;

    // The shared attack driver. Its moveset gives this opponent's attacks, guard and weapon.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy", meta=(AllowPrivateAccess="true"))
    TObjectPtr<UAMEBladeTraceComponent> Blade;

    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UStateTreeComponent> Behavior;

    // The daggers on show, one in each hand of the body. The blade trace reads the body's own sockets.
    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> DaggerRight;

    UPROPERTY(VisibleAnywhere, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> DaggerLeft;

    // The ability an attack press activates, as the player's light input does.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange")
    TSubclassOf<UGameplayAbility> LightAbility;

    // The ability a heavy press activates, as the player's heavy input does.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange")
    TSubclassOf<UGameplayAbility> HeavyAbility;

    // The starting choice of attack weights. During play, = or the AME.Opponent.Attacks console command steps
    // every opponent through lights, heavies and the mix.
    UPROPERTY(EditAnywhere, Category="Enemy|Exchange")
    EAMEOpponentAttacks Attacks = EAMEOpponentAttacks::Mix;

    // In the mix, how often a press is the heavy of its chain position, at any position.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="0", ClampMax="1"))
    float HeavyChance = .4f;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> IdleAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> WalkAnimation;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> DefeatAnimation;

    // Looping poses settle in over this long from whatever pose is on screen.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation", meta=(ClampMin="0", ClampMax="1", Units="s"))
    float PoseBlendSeconds = .2f;

    // Guard phases and the defeat take over this quickly.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Animation", meta=(ClampMin="0", ClampMax="1", Units="s"))
    float ActionBlendSeconds = .07f;

    // The starting practice switches. During play, [ ] and ' or the AME.Opponent.Engage, Guard and Parry console
    // commands switch them for every opponent, and the choice lasts until the editor closes.
    // Off leaves a stationary target to practice hits against.
    UPROPERTY(EditAnywhere, Category="Enemy|Exchange")
    bool bEngagePlayers = true;

    // Holds guard except while swinging, reacting or opened to a counter. Guarded hits deal chip only.
    UPROPERTY(EditAnywhere, Category="Enemy|Exchange")
    bool bGuardEverything = false;

    // Holds guard the same way and deflects every strike it guards, whenever the guard went up.
    UPROPERTY(EditAnywhere, Category="Enemy|Exchange")
    bool bParryEverything = false;

    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1", Units="cm"))
    float AcquisitionRadius = 650.f;

    // It starts its chain once this close. The blade's own reach decides what connects.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="1", Units="cm"))
    float ApproachDistance = 90.f;

    // How long it waits after a chain before it attacks again.
    UPROPERTY(EditDefaultsOnly, Category="Enemy|Exchange", meta=(ClampMin="0.1", Units="s"))
    float RecoveryTime = 1.25f;

    UPROPERTY(ReplicatedUsing=RefreshAnimation)
    EAMEOpponentPose Pose = EAMEOpponentPose::Idle;

    double ReadyAt = 0.;
    // The clip on screen and the start it was played for, so a refresh never restarts it.
    TWeakObjectPtr<const UAnimSequenceBase> ShownClip;
    double ShownStartedAt = 0.;

    void PressAttack();
    bool Approach(double Now);
    bool BeginAttack(double Now);
    bool AdvanceAttack(double Now, float DeltaSeconds);
    bool Recover(double Now);
    APawn* FindPlayer(float Radius) const;
    // The player it attacks: none unless it is set to engage.
    APawn* FindTarget(float Radius) const;
    bool IsLiveTarget(const APawn* Pawn) const;
    void StopApproach();
    bool IsOpened() const;
    bool IsDrill(EAMEOpponentDrill Switch) const;
    EAMEOpponentAttacks GetAttacks() const;
    void ShowDrill() const;
    void HoldGuard();
    void Struck(const FAMEMeleeContact& Contact);
    UFUNCTION() void Defeated(AActor* Avatar);
    void Show(EAMEOpponentPose InPose);
    UFUNCTION() void RefreshAnimation();
};
