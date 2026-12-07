#include "AMEMechanicGirlRetargetAnimInstance.h"

#include "AMEWeaponStanceComponent.h"
#include "AMEWeaponStanceData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Retargeter/RetargetOps/AlignPoleVectorOp.h"
#include "Retargeter/RetargetOps/OffsetGoalsOp.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"

namespace
{
    const FName LeftArm(TEXT("LeftArm"));
    const FName RightArm(TEXT("RightArm"));

    bool IsArm(FName Name)
    {
        return Name == LeftArm || Name == RightArm;
    }

    template <typename T, typename BlendFunction>
    void BlendArms(TArray<T>& Output, const TArray<T>& Idle, float Weight, BlendFunction Blend)
    {
        for (T& Chain : Output)
        {
            if (!IsArm(Chain.TargetChainName)) continue;
            const T* IdleChain = Idle.FindByPredicate([&Chain](const T& Candidate)
            {
                return Candidate.TargetChainName == Chain.TargetChainName;
            });
            if (IdleChain) Blend(Chain, *IdleChain, Weight);
        }
    }

    double GetFacingYawInRetargetSpace(const USkeletalMeshComponent& SourceMesh)
    {
        const USkeletalMesh* Mesh = SourceMesh.GetSkeletalMeshAsset();
        if (!Mesh || SourceMesh.GetNumBones() == 0) return 0.;

        // GASP can turn the root inside component space while the mesh follows the pawn.
        const FQuat Root = SourceMesh.GetSocketTransform(SourceMesh.GetBoneName(0), RTS_Component).GetRotation();
        const FQuat RefRoot = Mesh->GetRefSkeleton().GetRefBonePose()[0].GetRotation();
        return (Root * RefRoot.Inverse()).Rotator().Yaw;
    }

    bool CanUseStandingRetarget(const ACharacter& Character)
    {
        const UCharacterMovementComponent* Movement = Character.GetCharacterMovement();
        const UAnimInstance* SourceAnim = Character.GetMesh()->GetAnimInstance();
        constexpr float IdleSpeed = 5.f;
        return Movement->IsMovingOnGround() && !Movement->IsCrouching()
            && Character.GetVelocity().SizeSquared2D() <= FMath::Square(IdleSpeed)
            && Movement->GetCurrentAcceleration().IsNearlyZero()
            && (!SourceAnim || !SourceAnim->IsAnyMontagePlaying());
    }
}

void UAMEMechanicGirlRetargetAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    EquippedRetargeter = GetClass()->GetDefaultObject<UAMEMechanicGirlRetargetAnimInstance>()->DefaultEquippedRetargeter;
    bInitializedWeight = false;
    UnarmedIdleWeight = 0.f;
    EquippedRetargetWeight = 0.f;
    LastFacingYaw = 0.;
    ArmRetargetProfile = {};
    BaselineSettings = {};
    if (CharacterRetargeter) BaselineSettings.FillProfileWithAssetSettings(CharacterRetargeter);
}

void UAMEMechanicGirlRetargetAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);
    const AActor* Owner = GetOwningActor();
    const ACharacter* Character = Owner ? Cast<ACharacter>(Owner->GetAttachParentActor()) : nullptr;
    if (!Character) return;

    constexpr float BlendSeconds = .15f;
    const auto* Weapon = Character->FindComponentByClass<UAMEWeaponStanceComponent>();
    // AnimBlueprint instances may be instantiated from a serialized component template.
    // Resolve rig configuration on the class that owns the authored defaults.
    const auto* Defaults = GetClass()->GetDefaultObject<UAMEMechanicGirlRetargetAnimInstance>();
    const FName Profile = Weapon && Weapon->Stance ? Weapon->Stance->EquippedPoseProfile : NAME_None;
    const auto* Override = Profile.IsNone() ? nullptr : Defaults->EquippedRetargeterByProfile.Find(Profile);
    EquippedRetargeter = Override && *Override ? *Override : Defaults->DefaultEquippedRetargeter;
    const float EquippedTarget = Weapon ? Weapon->GetEquippedRetargetWeight() : 0.f;
    // Normal transitions follow the montage. Limit the rate if a transition is interrupted.
    EquippedRetargetWeight = bInitializedWeight
        ? FMath::FInterpConstantTo(EquippedRetargetWeight, EquippedTarget, DeltaSeconds, 1.f / BlendSeconds)
        : EquippedTarget;

    const float Target = CanUseStandingRetarget(*Character)
        ? (Weapon ? Weapon->GetUnarmedIdleRetargetWeight() : 1.f) : 0.f;
    const float Weight = bInitializedWeight
        ? FMath::FInterpConstantTo(UnarmedIdleWeight, Target, DeltaSeconds, 1.f / BlendSeconds) : Target;
    const double FacingYaw = Weight > 0.f ? GetFacingYawInRetargetSpace(*Character->GetMesh()) : 0.;
    const bool bFacingChanged = FMath::Abs(FMath::FindDeltaAngleDegrees(LastFacingYaw, FacingYaw)) > .05;
    if (bInitializedWeight && Weight == UnarmedIdleWeight && !bFacingChanged) return;
    bInitializedWeight = true;
    LastFacingYaw = FacingYaw;
    UnarmedIdleWeight = Weight;
    ArmRetargetProfile = {};
    if (Weight == 0.f) return;

    const FQuat FacingRotation = FRotator(0., FacingYaw, 0.).Quaternion();
    for (const FRetargetOpProfile& Base : BaselineSettings.RetargetOpProfiles)
    {
        const FRetargetOpProfile* Idle = UnarmedIdleSettings.RetargetOpProfiles.FindByPredicate(
            [&Base](const FRetargetOpProfile& Candidate) { return Candidate.OpToApplySettingsTo == Base.OpToApplySettingsTo; });
        if (!Idle) continue;

        FRetargetOpProfile& Output = ArmRetargetProfile.RetargetOpProfiles.Add_GetRef(Base);
        if (const auto* Settings = Idle->SettingsToApply.GetPtr<FIKRetargetOffsetGoalsOpSettings>())
        {
            BlendArms(Output.SettingsToApply.GetMutable<FIKRetargetOffsetGoalsOpSettings>().Chains, Settings->Chains,
                Weight, [&FacingRotation](FIKRetargetOffsetGoalsChainSettings& Chain, const FIKRetargetOffsetGoalsChainSettings& IdleChain, float Alpha)
                {
                    Chain.Alpha = FMath::Lerp(Chain.Alpha, IdleChain.Alpha, Alpha);
                    Chain.GlobalTranslationOffset = FacingRotation.RotateVector(IdleChain.GlobalTranslationOffset);
                    Chain.LocalRotationOffset = IdleChain.LocalRotationOffset;
                });
        }
        else if (const auto* Run = Idle->SettingsToApply.GetPtr<FIKRetargetRunIKRigOpSettings>())
        {
            BlendArms(Output.SettingsToApply.GetMutable<FIKRetargetRunIKRigOpSettings>().Chains, Run->Chains,
                Weight, [](FIKRetargetRunIKRigChainSettings& Chain, const FIKRetargetRunIKRigChainSettings& IdleChain, float Alpha)
                {
                    Chain.ChainPositionAlpha = FMath::Lerp(Chain.ChainPositionAlpha, IdleChain.ChainPositionAlpha, Alpha);
                });
        }
        else if (const auto* Pole = Idle->SettingsToApply.GetPtr<FIKRetargetAlignPoleVectorOpSettings>())
        {
            BlendArms(Output.SettingsToApply.GetMutable<FIKRetargetAlignPoleVectorOpSettings>().ChainsToAlign, Pole->ChainsToAlign,
                Weight, [](FRetargetPoleVectorSettings& Chain, const FRetargetPoleVectorSettings& IdleChain, float Alpha)
                {
                    Chain.AlignAlpha = FMath::Lerp(Chain.AlignAlpha, IdleChain.AlignAlpha, Alpha);
                });
        }
    }
}
