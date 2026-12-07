#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "../Core/AMEMeleeRecoil.h"
#include "AMEEngineerMoveset.generated.h"

class UAnimMontage;
class UAMEMeleeImpactResponse;
class UCurveFloat;
class UNiagaraSystem;
class USoundBase;

USTRUCT(BlueprintType)
struct FAMEAttackMove
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    TObjectPtr<UAnimMontage> Montage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0"))
    float Damage = 20.f;

    // Server-authored outgoing chip fraction; Core applies it only to blocking targets.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack", meta = (ClampMin = "0", ClampMax = "1"))
    float BlockChipFraction = 0.05f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeStart = TEXT("dagger_base");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade")
    FName BladeEnd = TEXT("dagger_tip");

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blade", meta = (ClampMin = "0.1"))
    float TraceRadius = 4.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    TObjectPtr<UAMEMeleeImpactResponse> ImpactResponse;

    // For forward lunges. Keep the authored forward and vertical root components on a frontal lock.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attack")
    bool bAlignLockedForwardMotion = false;

    // Retained for existing assets. Contact direction now comes from attacker and defender positions.
    UPROPERTY()
    FVector LocalSwingDirection = FVector::ZeroVector;

    const TCHAR* GetConfigurationError(class USkeletalMeshComponent* Mesh) const;
};

USTRUCT(BlueprintType)
struct FAMEDaggerKnockbackProfile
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
    FAMEDaggerKnockbackProfile Knockback;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
    FName Reaction;

    // Lets the defender turn as the reaction begins, after direction is captured.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Impact")
    bool bTurnToAttackerOnImpact = false;
};

USTRUCT(BlueprintType)
struct FAMELightComboStep
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo")
    FAMEAttackMove Move;

    // Montage position in seconds at which this step can join into the next.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo", meta = (ClampMin = "0", Units = "s"))
    float JoinTime = 0.f;
};

UCLASS(BlueprintType)
class AME_API UAMEEngineerMoveset : public UDataAsset
{
    GENERATED_BODY()

public:
    // A configured chain selects all light moves, including the first.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo")
    TArray<FAMELightComboStep> LightChain;

    int32 GetLightStepCount() const;
    FAMEAttackMove GetLightMove(int32 Step) const;
    float GetLightJoinTime(int32 Step) const;
    bool CanJoinLightStep(int32 Step) const;
    bool IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly = false) const;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "M1")
    FAMEAttackMove Light;

    // Follow-ups are the separately authored light swings 2 and 3, in order.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo")
    TArray<TObjectPtr<UAnimMontage>> LightFollowups;

    // Montage positions, after accounting for the animation segment's play rate.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo", meta = (ClampMin = "0", Units = "s"))
    float LightStepOneJoinTime = 0.2593f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light Combo", meta = (ClampMin = "0", Units = "s"))
    float LightStepTwoJoinTime = 0.3333f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "M1")
    FAMEAttackMove Heavy;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "M1")
    TObjectPtr<UAnimMontage> MovingHeavyMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimMontage> GuardStartMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimMontage> GuardLoopMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimMontage> GuardEndMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard")
    TObjectPtr<UAnimMontage> GuardHitMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.01", ClampMax = "0.5"))
    float GuardDeflectWindow = 0.16f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
    float GuardChipFraction = 0.05f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0.1", ClampMax = "3"))
    float GuardOpeningDuration = 1.25f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "1", ClampMax = "180"))
    float GuardRiposteRange = 130.f;

    // Arm overlay weight at walk speed and above. The remaining weight keeps the equipped gait.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Guard", meta = (ClampMin = "0", ClampMax = "1"))
    float GuardOverlayMovingWeight = 0.68f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TObjectPtr<UAnimMontage> FrontHitReactionMontage;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction")
    TMap<EAMEMeleeRecoil, TObjectPtr<UAnimMontage>> DirectionalHitReactionMontages;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction", meta = (ClampMin = "0.05", ClampMax = "0.5", Units = "s"))
    float HitRecoveryTurnSeconds = .24f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hit Reaction", meta = (ClampMin = "0.01", Units = "s"))
    float LightHitRecoverySeconds = 0.10f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact",
        meta = (ClampMin = "0", ClampMax = "0.12", Units = "s"))
    float LightHitstopSeconds = 0.035f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact",
        meta = (ClampMin = "0", ClampMax = "0.12", Units = "s"))
    float HeavyHitstopSeconds = 0.065f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact",
        meta = (ClampMin = "0", ClampMax = "60", Units = "cm"))
    float LightKnockbackDistance = 8.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact",
        meta = (ClampMin = "0", ClampMax = "60", Units = "cm"))
    float HeavyKnockbackDistance = 26.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact")
    TMap<TObjectPtr<UAnimMontage>, FAMEDaggerKnockbackProfile> KnockbackOverrides;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact")
    TObjectPtr<USoundBase> LightImpactSound;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact")
    TObjectPtr<USoundBase> HeavyImpactSound;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact", meta = (ClampMin = "0", ClampMax = "2"))
    float LightImpactShakeStrength = 0.65f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact", meta = (ClampMin = "0", ClampMax = "2"))
    float HeavyImpactShakeStrength = 1.2f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Audio")
    TObjectPtr<USoundBase> DaggerSwingSound;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Audio")
    TObjectPtr<USoundBase> GuardImpactSound;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Audio")
    TObjectPtr<USoundBase> DeflectImpactSound;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact")
    TObjectPtr<UNiagaraSystem> DaggerImpactVFX;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact", meta = (ClampMin = "0", ClampMax = "2"))
    float LightImpactVFXScale = .8f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Impact", meta = (ClampMin = "0", ClampMax = "2"))
    float HeavyImpactVFXScale = 1.2f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Rumble", meta = (ClampMin = "0", ClampMax = "1"))
    float LightImpactRumbleIntensity = .18f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Rumble", meta = (ClampMin = "0", ClampMax = "1"))
    float HeavyImpactRumbleIntensity = .32f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Rumble", meta = (ClampMin = "0", ClampMax = "1"))
    float GuardRumbleIntensity = .12f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Dagger Rumble", meta = (ClampMin = "0", ClampMax = "1"))
    float DeflectRumbleIntensity = .24f;
};
