#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEMeleeContact.h"
#include "AMEBladeMoveset.generated.h"

class UAnimMontage;
class USkeletalMeshComponent;

// One edge a moveset's strikes are traced along, between two sockets of the driving mesh.
USTRUCT(BlueprintType)
struct FAMEBlade
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName Start = TEXT("dagger_base");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName End = TEXT("dagger_tip");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade", meta = (ClampMin = "0.1"))
    float Radius = 4.f;
};

// A melee move whose contact blade traces find. Its clip is a montage with a blade window for each strike: every
// window traces all of the moveset's blades, hits each target once, and deals the move's damage and reaction.
USTRUCT(BlueprintType)
struct FAMEBladeMove : public FAMEMeleeMove
{
    GENERATED_BODY()

    // For forward lunges. Keep the authored forward and vertical root components on a frontal lock.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    bool bAlignLockedForwardMotion = false;

    UAnimMontage* GetMontage() const;
    const TCHAR* GetConfigurationError(USkeletalMeshComponent* Mesh) const;
};

// How one button gives both weights. A press is not yet either: released inside the window it is the light, still
// held when the window ends it is the heavy. Later presses of a chain are timed by the same window while the move
// before them plays.
USTRUCT(BlueprintType)
struct FAMEAttackWindup
{
    GENERATED_BODY()

    // What a first press shows while it is undecided. Empty leaves the pawn as it is: a tap then starts the light
    // from its beginning on release. A clip plays at once, and a tap joins the light where the clip has reached;
    // it holds its last frame, so its Enable Auto Blend Out is off and it has no blade window.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Windup")
    TObjectPtr<UAnimMontage> Clip;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Windup", meta = (ClampMin = "0.05", Units = "s"))
    float Window = .2f;

    // Where the heavy joins its clip when the window ends. Equal to the window, the heavy's blade is live as long
    // after the press as its clip authors it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Windup", meta = (ClampMin = "0", Units = "s"))
    float HeavyStartTime = .2f;

    // How long the heavy takes to blend in from the pose the hold ended in.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Windup", meta = (ClampMin = "0", Units = "s"))
    float HeavyBlendSeconds = .1f;
};

// What one weapon stance does in melee: its attacks, its guard and its weapon's contact.
UCLASS(BlueprintType)
class AME_API UAMEBladeMoveset : public UDataAsset
{
    GENERATED_BODY()

public:
    // A moveset that names a parent is that moveset with this one's changes on top: every setting here left at
    // its default is the parent's. A wielder of the same weapon inherits its attacks, guard and contact this way.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moveset")
    TObjectPtr<UAMEBladeMoveset> Parent;

    // Scales every move's damage, for a wielder that hits softer or harder with the same moves.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Moveset", meta = (ClampMin = "0"))
    float DamageScale = 1.f;

    // This moveset with its parents' settings filled in, made under Outer. Without a parent it is itself.
    UAMEBladeMoveset* Resolve(UObject* Outer, int32 Depth = 0);

    // The light and the heavy of each chain position, in order. A chain can take either at every position, so a
    // light can follow a heavy and a heavy a light. Each move's Join Time is where the next queued move can take
    // over.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TArray<FAMEBladeMove> LightChain;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TArray<FAMEBladeMove> HeavyChain;

    // Replaces the first heavy's montage when it starts from a forward jog.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TObjectPtr<UAnimMontage> MovingHeavyMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    FAMEAttackWindup Windup;

    const TArray<FAMEBladeMove>& GetChain(bool bHeavy) const { return bHeavy ? HeavyChain : LightChain; }

    // How close a strike's own advance brings its wielder to the target it is locked on, centre to centre, so the
    // blade arrives at the body and not past it. Zero leaves every advance as authored.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks", meta = (ClampMin = "0", Units = "cm"))
    float StrikeDistance = 0.f;

    // Every edge this stance cuts with, such as each of a pair of daggers. Every strike traces all of them.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attacks")
    TArray<FAMEBlade> Blades;
    bool IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly = false) const;

    // This stance's guard: its clips, and its deflect window, chip, opening and arc. The shared melee
    // component runs it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    FAMEGuardClips GuardClips;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    FAMEGuardTuning Guard;

    // Arm overlay weight at walk speed and above. The remaining weight keeps the equipped gait.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
    float GuardOverlayMovingWeight = 0.68f;

    // The sound and effect of this stance's weapon. The contact's feel comes from the project's contact rules.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<UAMEWeaponContact> WeaponContact;
};
