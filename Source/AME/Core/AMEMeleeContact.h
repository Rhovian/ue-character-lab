#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEMeleeRecoil.h"
#include "AMEMeleeContact.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UCurveFloat;
class UMaterialInterface;
class UNiagaraSystem;
class USkeletalMeshComponent;
class USoundBase;

USTRUCT(BlueprintType)
struct FAMEKnockbackProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Knockback",
        meta = (ClampMin = "0", ClampMax = "800", Units = "cm"))
    float DistanceCm = 16.f;

    // Retained for existing assets. Knockback now follows radial contact travel.
    UPROPERTY()
    float YawDegrees = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Knockback",
        meta = (ClampMin = "0.05", ClampMax = "3", Units = "s"))
    float DurationSeconds = .12f;

    // Normalized time to distance fraction, starting at (0,0). A decreasing tail settles back from the peak.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Knockback")
    TObjectPtr<UCurveFloat> TravelCurve;

};

UCLASS(BlueprintType)
class AME_API UAMEMeleeImpactResponse : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
    FAMEKnockbackProfile Knockback;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
    FName Reaction;

    // Lets the defender turn as the reaction begins, after direction is captured.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
    bool bTurnToAttackerOnImpact = false;
};

// What every melee attack is, whoever throws it and however its contact is found.
USTRUCT(BlueprintType)
struct FAMEMeleeMove
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    TObjectPtr<UAnimMontage> Clip;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
    float Damage = 20.f;

    // Applies against a target that blocks by tag alone. A guard uses its own chip fraction.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0", ClampMax = "1"))
    float BlockChipFraction = .05f;

    // Names the defender's reaction and brings this move's knockback.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    TObjectPtr<UAMEMeleeImpactResponse> ImpactResponse;

    // How fast the clip plays. Its contact window and join time are clip positions, so they keep their place in
    // the motion.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0.1", ClampMax = "3"))
    float PlayRate = 1.f;

    // Clip position at which the next move of a chain can take over. Zero plays the clip through.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0", Units = "s"))
    float JoinTime = 0.f;
};

// The press buffer every chain of moves runs on, for a player's button and an AI's intent alike. A chain is a run
// of positions, each with a light and a heavy move. A press during a move queues the light or the heavy of the
// next position, and that move starts once the outgoing one has reached its join time and its contact has
// resolved. Without a queued press the outgoing move plays through and the chain ends.
struct FAMEAttackChain
{
    // The position of the move in play.
    int32 Step = 0;
    // Presses waiting for their move, oldest first: true asks for the heavy.
    TArray<bool, TInlineAllocator<4>> Queued;
    // When a button still down was pressed. It is neither yet: its release makes it the light, the moveset's
    // window the heavy.
    double HeldSince = -1.;

    static AME_API bool CanJoin(const FAMEMeleeMove& Move, const FAMEMeleeMove& Next);
};

// What an attack press asks for. A player's button is not yet either weight.
enum class EAMEAttackPress : uint8 { Light, Heavy, Button };

USTRUCT(BlueprintType)
struct FAMEGuardTuning
{
    GENERATED_BODY()

    // A fresh guard deflects a contact that lands within this long of being raised. Zero never deflects.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard",
        meta = (ClampMin = "0", ClampMax = "0.5", Units = "s"))
    float DeflectWindow = .16f;

    // A guard press whose deflect window passes without a contact cannot deflect again for this long. Its guard
    // still blocks. A deflect ends the wait at once.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard",
        meta = (ClampMin = "0", ClampMax = "3", Units = "s"))
    float MissedDeflectLockout = .4f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
    float ChipFraction = .05f;

    // How long a deflected attacker stays open to the matching counter.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.1", ClampMax = "3", Units = "s"))
    float OpeningDuration = 1.25f;

    // The guard covers this far to either side of its owner's facing. 180 covers every side.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard",
        meta = (ClampMin = "0", ClampMax = "180", Units = "deg"))
    float HalfAngle = 90.f;
};

UENUM()
enum class EAMEGuardPhase : uint8 { None, Start, Loop, Hit, End };

// The clips of one guard. The owner's rig reads the phase clip and shows it its own way: the engineer lays a
// montage's sequence over its arms, the opponent plays a sequence as its base pose. Without a start or end clip
// the rig's own blend raises and lowers the guard.
USTRUCT(BlueprintType)
struct FAMEGuardClips
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimSequenceBase> Start;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimSequenceBase> Loop;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimSequenceBase> Hit;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimSequenceBase> End;

    UAnimSequenceBase* Get(EAMEGuardPhase Phase) const
    {
        switch (Phase)
        {
        case EAMEGuardPhase::Start: return Start.Get();
        case EAMEGuardPhase::Loop: return Loop.Get();
        case EAMEGuardPhase::Hit: return Hit.Get();
        case EAMEGuardPhase::End: return End.Get();
        default: return nullptr;
        }
    }
};

USTRUCT(BlueprintType)
struct FAMEDirectionalClips
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TMap<EAMEMeleeRecoil, TObjectPtr<UAnimMontage>> Clips;
};

// The clips one body reacts with. The melee component plays these montages on the owner's mesh. How long a
// reaction commits and how it turns are the project's contact rules, so every body reacts the same way.
UCLASS(BlueprintType)
class AME_API UAMEHitReactionSet : public UDataAsset
{
    GENERATED_BODY()

public:
    // Plays when no directional clip fits, and sets how long a directional reaction commits.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TObjectPtr<UAnimMontage> Front;

    // By the travel of the hit in this body's frame. Each plays over the front clip's duration.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TMap<EAMEMeleeRecoil, TObjectPtr<UAnimMontage>> Directional;

    // By the impact response's reaction name. A named reaction commits for its own clip's length.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TMap<FName, FAMEDirectionalClips> Named;

    // Plays on this body when its own strike is deflected. Without one the front clip plays.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TObjectPtr<UAnimMontage> Deflected;
};

// What a clip is for decides what it must be. A pose holds or loops in place, a reaction plays in place and
// ends, a swing ends and may carry root motion, and a windup is a swing's start that holds its last frame.
enum class EAMEClipUse : uint8 { Pose, Reaction, Swing, Windup };

namespace AMEMelee
{
    // The one check of whether a mesh can play a clip: null, or what is wrong with it. A sequence needs this
    // mesh's skeleton and a positive length and rate. A montage also needs a single DefaultSlot track.
    AME_API const TCHAR* GetClipError(const UAnimSequenceBase* Clip, const USkeletalMeshComponent* Mesh, EAMEClipUse Use);
    // The sequence a pose clip plays, with the clip position turned into that sequence's time. A montage gives
    // its one segment's, so a rig that plays sequences can show the montages another rig layers.
    AME_API UAnimSequence* GetSequence(UAnimSequenceBase* Clip, float& Position);
    inline bool CanPlay(const UAnimSequenceBase* Clip, const USkeletalMeshComponent* Mesh,
        EAMEClipUse Use = EAMEClipUse::Pose)
    {
        return !GetClipError(Clip, Mesh, Use);
    }
}

// What a melee contact resolved to.
UENUM(BlueprintType)
enum class EAMEContactOutcome : uint8
{
    Clean,
    Blocked,
    Deflected
};

// The feel of one clean contact for a weight class. Nothing here belongs to a weapon.
USTRUCT(BlueprintType)
struct FAMEContactFeel
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "2"))
    float ShakeStrength = .65f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "2"))
    float EffectScale = .8f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "1"))
    float RumbleIntensity = .18f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "0.12", Units = "s"))
    float HitstopSeconds = .035f;

    // Used when the move brings no knockback profile of its own.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "60", Units = "cm"))
    float KnockbackDistance = 8.f;
};

// How one outcome departs from the clean contact. Unit scales keep the clean values.
USTRUCT(BlueprintType)
struct FAMEContactOutcomeScale
{
    GENERATED_BODY()

    // Applies to camera shake, the contact effect and rumble.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "2"))
    float FeedbackScale = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "2"))
    float HitstopScale = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "1"))
    float KnockbackScale = 1.f;

    // When positive, this outcome's freeze whatever the strike's weight, in place of the scaled one.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "0.12", Units = "s"))
    float HitstopSeconds = 0.f;

    // The slow stretch waits this long after the freeze, so the reaction is already moving when it begins.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "0.5", Units = "s"))
    float SlowDelay = 0.f;

    // The two characters animate at Slow Rate for this long. Nobody else slows.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "0.5", Units = "s"))
    float SlowSeconds = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0.05", ClampMax = "1"))
    float SlowRate = .25f;

    // How far each of the two slides from the other once the freeze ends.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "60", Units = "cm"))
    float SeparationDistance = 0.f;

    // How far the local camera's field of view closes on the contact before easing back.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact",
        meta = (ClampMin = "0", ClampMax = "10", Units = "deg"))
    float CameraPunch = 0.f;
};

// The project's contact feel, shared by every weapon and character. An outcome without an entry plays the
// full clean contact, so a new outcome starts with every layer.
UCLASS(BlueprintType)
class AME_API UAMEContactRules : public UDataAsset
{
    GENERATED_BODY()

public:
    UAMEContactRules();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    FAMEContactFeel Light;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    FAMEContactFeel Heavy;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TMap<EAMEContactOutcome, FAMEContactOutcomeScale> Outcomes;

    // The advantage a landed hit buys: its defender cannot swing for this long, at most the reaction's length.
    // Zero keeps them for the whole reaction. A guard press ends the reaction at once and leaves the wait.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction", meta = (ClampMin = "0", Units = "s"))
    float LightReactionSeconds = .4f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction", meta = (ClampMin = "0", Units = "s"))
    float HeavyReactionSeconds = .6f;

    // How long a struck character's turn back to its attacker takes once it starts.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction",
        meta = (ClampMin = "0.05", ClampMax = "0.5", Units = "s"))
    float RecoveryTurnSeconds = .24f;
};

// One effect of a contact.
USTRUCT(BlueprintType)
struct FAMEContactEffect
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<UNiagaraSystem> Effect;

    // How large the effect is drawn, to fit the asset. The contact rules scale it further.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0.1", ClampMax = "20"))
    float Size = 1.f;

    // Turns the effect within the contact's frame, whose Z axis points off the struck surface: back along the
    // weapon toward its wielder for a hit on a body, and at the attacking blade for a block or a deflect.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    FRotator Rotation = FRotator::ZeroRotator;

    // The effect stops emitting after this long, for one that loops or runs on. Zero plays it through.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact", meta = (ClampMin = "0", ClampMax = "2.5", Units = "s"))
    float Seconds = 0.f;
};

USTRUCT(BlueprintType)
struct FAMEContactSounds
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<USoundBase> Light;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<USoundBase> Heavy;

    // This outcome's own contact effects, all played together. Empty plays the weapon's.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TArray<FAMEContactEffect> Effects;
};

// What one weapon sounds and looks like on contact. The feel comes from the contact rules.
UCLASS(BlueprintType)
class AME_API UAMEWeaponContact : public UDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    FAMEContactSounds Clean;

    // An outcome or weight without a sound here plays the clean sound.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TMap<EAMEContactOutcome, FAMEContactSounds> OutcomeSounds;

    // The effects of a contact, all played together, for an outcome that names none of its own.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TArray<FAMEContactEffect> ContactEffects;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TObjectPtr<USoundBase> SwingSound;

    // Draws the ribbon each blade leaves through a strike's live window. Empty leaves none. Its vertex alpha is
    // the ribbon's fade, and its first texture coordinate runs from new to old along it and from base to tip
    // across it.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail")
    TObjectPtr<UMaterialInterface> TrailMaterial;

    // How long a part of the ribbon lasts, and how solid it starts, for a light strike and a heavy one.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail", meta = (ClampMin = "0", ClampMax = "1", Units = "s"))
    float LightTrailSeconds = .18f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail", meta = (ClampMin = "0", ClampMax = "1"))
    float LightTrailOpacity = .55f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail", meta = (ClampMin = "0", ClampMax = "1", Units = "s"))
    float HeavyTrailSeconds = .3f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Trail", meta = (ClampMin = "0", ClampMax = "1"))
    float HeavyTrailOpacity = 1.f;

    // Leave empty to use the project's contact rules.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TObjectPtr<UAMEContactRules> RulesOverride;
};

// One contact with every layer resolved. A missing weapon still gets the full feel, without sound or effect.
struct FAMEResolvedContact
{
    USoundBase* Sound = nullptr;
    TArray<FAMEContactEffect> Effects;
    float ShakeStrength = 0.f;
    float EffectScale = 0.f;
    float RumbleIntensity = 0.f;
    float HitstopSeconds = 0.f;
    float KnockbackDistance = 0.f;
    float KnockbackScale = 1.f;
    float SlowDelay = 0.f;
    float SlowSeconds = 0.f;
    float SlowRate = 1.f;
    float SeparationDistance = 0.f;
    float CameraPunch = 0.f;

    // The animation time the freeze and the slow stretch take from both characters.
    float GetStall() const { return HitstopSeconds + SlowSeconds * (1.f - SlowRate); }

    static AME_API FAMEResolvedContact Resolve(const UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome, bool bHeavy);
};
