#include "AMEBladeMoveset.h"

#include "AMEBladeWindowNotifyState.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

UAnimMontage* FAMEBladeMove::GetMontage() const
{
    return Clip;
}

bool UAMEBladeMoveset::CanJoinLightStep(int32 Step) const
{
    return FAMEAttackChain::CanJoin(LightChain, Step);
}

bool UAMEBladeMoveset::IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly) const
{
    if (!Montage) return false;
    if (Montage == Heavy.Clip || Montage == MovingHeavyMontage)
        return !bAlignedLungeOnly || Heavy.bAlignLockedForwardMotion;
    return LightChain.ContainsByPredicate([Montage, bAlignedLungeOnly](const FAMEBladeMove& Move)
    {
        return Move.Clip == Montage && (!bAlignedLungeOnly || Move.bAlignLockedForwardMotion);
    });
}

const TCHAR* FAMEBladeMove::GetConfigurationError(USkeletalMeshComponent* Mesh) const
{
    if (const TCHAR* Error = AMEMelee::GetClipError(Clip, Mesh, EAMEClipUse::Swing)) return Error;
    const UAnimMontage* Montage = GetMontage();
    if (!Montage) return TEXT("A blade move needs a montage");
    // Damage and chip eligibility are validated by Core's damage path, not duplicated here.
    if (!FMath::IsFinite(TraceRadius) || TraceRadius <= 0.f) return TEXT("Blade radius must be finite and positive");
    if (!Mesh->DoesSocketExist(BladeStart)) return TEXT("Blade start socket missing on hidden mannequin");
    if (!Mesh->DoesSocketExist(BladeEnd)) return TEXT("Blade end socket missing on hidden mannequin");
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
    if (Windows != 1) return TEXT("Attack montage requires exactly one AME Blade Live Window notify state");
    return nullptr;
}
