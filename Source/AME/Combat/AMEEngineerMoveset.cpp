#include "AMEEngineerMoveset.h"

#include "AMEBladeWindowNotifyState.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

int32 UAMEEngineerMoveset::GetLightStepCount() const
{
    return LightChain.IsEmpty() ? 1 + LightFollowups.Num() : LightChain.Num();
}

FAMEAttackMove UAMEEngineerMoveset::GetLightMove(int32 Step) const
{
    if (!LightChain.IsEmpty())
        return LightChain.IsValidIndex(Step) ? LightChain[Step].Move : FAMEAttackMove{};
    if (Step == 0) return Light;
    if (Step < 1 || !LightFollowups.IsValidIndex(Step - 1)) return {};

    FAMEAttackMove Followup = Light;
    Followup.Montage = LightFollowups[Step - 1];
    return Followup;
}

float UAMEEngineerMoveset::GetLightJoinTime(int32 Step) const
{
    if (LightChain.IsEmpty()) return Step == 0 ? LightStepOneJoinTime : LightStepTwoJoinTime;
    return LightChain[Step].JoinTime;
}

bool UAMEEngineerMoveset::CanJoinLightStep(int32 Step) const
{
    if (Step < 0 || Step >= GetLightStepCount() - 1) return false;
    const auto Current = GetLightMove(Step).Montage;
    const auto Next = GetLightMove(Step + 1).Montage;
    const float JoinTime = GetLightJoinTime(Step);
    return Current && Next && JoinTime >= 0.f && JoinTime < Current->GetPlayLength()
        && (!LightChain.IsEmpty() || (Next != Light.Montage && Next != Current));
}

bool UAMEEngineerMoveset::IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly) const
{
    if (!Montage) return false;
    if (Montage == Heavy.Montage || Montage == MovingHeavyMontage)
        return !bAlignedLungeOnly || Heavy.bAlignLockedForwardMotion;
    if (LightChain.IsEmpty()) return (!bAlignedLungeOnly || Light.bAlignLockedForwardMotion)
        && (Montage == Light.Montage || LightFollowups.Contains(Montage));
    return LightChain.ContainsByPredicate([Montage, bAlignedLungeOnly](const FAMELightComboStep& Step)
    {
        return Step.Move.Montage == Montage && (!bAlignedLungeOnly || Step.Move.bAlignLockedForwardMotion);
    });
}

const TCHAR* FAMEAttackMove::GetConfigurationError(USkeletalMeshComponent* Mesh) const
{
    if (!Mesh || !Mesh->GetAnimInstance()) return TEXT("Hidden mannequin mesh/anim instance missing");
    if (!Montage) return TEXT("Attack montage missing");
    // Damage and chip eligibility are validated by Core's ApplyDamage, not duplicated here.
    if (!FMath::IsFinite(TraceRadius) || TraceRadius <= 0.f) return TEXT("Blade radius must be finite and positive");
    if (!Mesh->DoesSocketExist(BladeStart)) return TEXT("Blade start socket missing on hidden mannequin");
    if (!Mesh->DoesSocketExist(BladeEnd)) return TEXT("Blade end socket missing on hidden mannequin");
    if (Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("DefaultSlot"))
        return TEXT("Attack montage must have exactly one DefaultSlot track");
    if (!FMath::IsNearlyEqual(Montage->RateScale, 1.f)) return TEXT("Attack montage RateScale must be 1");
    if (!Montage->bEnableAutoBlendOut) return TEXT("Attack montage must blend out on completion");
    if (Montage->HasRootMotion() && Mesh->GetAnimInstance()->RootMotionMode != ERootMotionMode::RootMotionFromMontagesOnly)
        return TEXT("Root-motion attacks require Root Motion From Montages Only on the hidden mesh");
    for (const FCompositeSection& Section : Montage->CompositeSections)
    {
        if (!Section.NextSectionName.IsNone()) return TEXT("M1 montage sections must not link/loop");
    }
    int32 Windows = 0;
    for (const FAnimNotifyEvent& Event : Montage->Notifies)
    {
        if (Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>())
        {
            ++Windows;
            if (Event.MontageTickType != EMontageNotifyTickType::Queued || !Event.bTriggerOnDedicatedServer
                || Event.bTriggerOnFollower || Event.NotifyFilterType != ENotifyFilterType::NoFiltering)
                return TEXT("Blade window must be queued, unfiltered, server-enabled, follower-disabled");
            if (Event.bCanBeFilteredViaRequest) return TEXT("Blade window: disable Can Be Filtered Via Request");
            if (!(Event.TriggerWeightThreshold >= 0.f && Event.TriggerWeightThreshold <= ZERO_ANIMWEIGHT_THRESH))
                return TEXT("Blade window Trigger Weight Threshold must be between 0 and ZERO_ANIMWEIGHT_THRESH");
            if (Event.GetDuration() <= 0.f || Event.GetTriggerTime() < 0.f
                || Event.GetEndTriggerTime() >= Montage->GetPlayLength())
                return TEXT("Blade notify needs positive duration and recovery before montage end");
        }
    }
    if (Windows != 1) return TEXT("M1 montage requires exactly one AME Blade Live Window notify state");
    return nullptr;
}
