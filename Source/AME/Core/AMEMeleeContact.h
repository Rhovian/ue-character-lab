#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AMEMeleeRecoil.h"
#include "AMEMeleeContact.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UCurveFloat;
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

    // Clip position at which the next move of a chain can take over. Zero plays the clip through.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0", Units = "s"))
    float JoinTime = 0.f;
};

// The press buffer every chain of moves runs on, for a player's button and an AI's intent alike. A press during
// a move queues the next one, and that move starts once the outgoing one has reached its join time and its
// contact has resolved. Without a queued press the outgoing move plays through and the chain ends.
struct FAMEAttackChain
{
    int32 Step = 0;
    int32 Buffered = 0;

    static AME_API bool CanJoin(const FAMEMeleeMove& Move, const FAMEMeleeMove& Next);

    template <typename MoveType>
    static bool CanJoin(const TArray<MoveType>& Moves, int32 From)
    {
        return Moves.IsValidIndex(From) && Moves.IsValidIndex(From + 1) && CanJoin(Moves[From], Moves[From + 1]);
    }

    // Keeps one press per remaining move that can be joined, stopping at the first that cannot.
    template <typename MoveType>
    void Press(const TArray<MoveType>& Moves)
    {
        if (CanJoin(Moves, Step + Buffered)) ++Buffered;
    }

    // The move to start now, spending one press, or INDEX_NONE.
    template <typename MoveType>
    int32 TakeJoin(const TArray<MoveType>& Moves, float ClipPosition, bool bContactResolved)
    {
        if (Buffered <= 0 || !bContactResolved || !CanJoin(Moves, Step) || ClipPosition < Moves[Step].JoinTime)
            return INDEX_NONE;
        --Buffered;
        return ++Step;
    }
};

USTRUCT(BlueprintType)
struct FAMEGuardTuning
{
    GENERATED_BODY()

    // A fresh guard deflects a contact that lands within this long of being raised. Zero never deflects.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard",
        meta = (ClampMin = "0", ClampMax = "0.5", Units = "s"))
    float DeflectWindow = .16f;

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
// ends, and a swing ends and may carry root motion.
enum class EAMEClipUse : uint8 { Pose, Reaction, Swing };

namespace AMEMelee
{
    // The one check of whether a mesh can play a clip: null, or what is wrong with it. A sequence needs this
    // mesh's skeleton and a positive length and rate. A montage also needs a single DefaultSlot track.
    AME_API const TCHAR* GetClipError(const UAnimSequenceBase* Clip, const USkeletalMeshComponent* Mesh, EAMEClipUse Use);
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

    // A light hit commits its defender for at most this long. Zero commits for the whole reaction, which the
    // authored recoil shoves are timed to.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction", meta = (ClampMin = "0", Units = "s"))
    float LightReactionSeconds = 0.f;

    // How long a struck character's turn back to its attacker takes once it starts.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction",
        meta = (ClampMin = "0.05", ClampMax = "0.5", Units = "s"))
    float RecoveryTurnSeconds = .24f;
};

USTRUCT(BlueprintType)
struct FAMEContactSounds
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<USoundBase> Light;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Contact")
    TObjectPtr<USoundBase> Heavy;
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

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TObjectPtr<UNiagaraSystem> ContactEffect;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TObjectPtr<USoundBase> SwingSound;

    // Leave empty to use the project's contact rules.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Weapon")
    TObjectPtr<UAMEContactRules> RulesOverride;
};

// One contact with every layer resolved. A missing weapon still gets the full feel, without sound or effect.
struct FAMEResolvedContact
{
    USoundBase* Sound = nullptr;
    UNiagaraSystem* Effect = nullptr;
    float ShakeStrength = 0.f;
    float EffectScale = 0.f;
    float RumbleIntensity = 0.f;
    float HitstopSeconds = 0.f;
    float KnockbackDistance = 0.f;
    float KnockbackScale = 1.f;

    static AME_API FAMEResolvedContact Resolve(const UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome, bool bHeavy);
};
