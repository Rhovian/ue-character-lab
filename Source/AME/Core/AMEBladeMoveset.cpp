#include "AMEBladeMoveset.h"

#include "AMEBladeWindowNotifyState.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

UAnimMontage* FAMEBladeMove::GetMontage() const
{
    return Clip;
}

UAMEBladeMoveset* UAMEBladeMoveset::Resolve(UObject* Outer, int32 Depth)
{
    // The depth stops a loop of parents.
    if (!Parent || Depth > 8) return this;
    auto* Merged = DuplicateObject<UAMEBladeMoveset>(Parent->Resolve(Outer, Depth + 1), Outer);
    Merged->ClearFlags(RF_Public | RF_Standalone);
    Merged->SetFlags(RF_Transient);
    Merged->Parent = nullptr;
    const UObject* Defaults = GetClass()->GetDefaultObject();
    for (TFieldIterator<FProperty> It(StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
    {
        if (It->GetFName() != GET_MEMBER_NAME_CHECKED(UAMEBladeMoveset, Parent)
            && !It->Identical_InContainer(this, Defaults))
            It->CopyCompleteValue_InContainer(Merged, this);
    }
    return Merged;
}

bool UAMEBladeMoveset::IsAttackMontage(const UAnimMontage* Montage, bool bAlignedLungeOnly) const
{
    if (!Montage) return false;
    if (Montage == Windup.Clip && !LightChain.IsEmpty())
        return !bAlignedLungeOnly || LightChain[0].bAlignLockedForwardMotion;
    if (Montage == MovingHeavyMontage && !HeavyChain.IsEmpty())
        return !bAlignedLungeOnly || HeavyChain[0].bAlignLockedForwardMotion;
    const auto Matches = [Montage, bAlignedLungeOnly](const FAMEBladeMove& Move)
    {
        return Move.Clip == Montage && (!bAlignedLungeOnly || Move.bAlignLockedForwardMotion);
    };
    return LightChain.ContainsByPredicate(Matches) || HeavyChain.ContainsByPredicate(Matches);
}

const TCHAR* FAMEBladeMove::GetConfigurationError(USkeletalMeshComponent* Mesh) const
{
    if (const TCHAR* Error = AMEMelee::GetClipError(Clip, Mesh, EAMEClipUse::Swing)) return Error;
    const UAnimMontage* Montage = GetMontage();
    if (!Montage) return TEXT("A blade move needs a montage");
    // Damage and chip eligibility are validated by Core's damage path, not duplicated here.
    if (!FMath::IsFinite(PlayRate) || PlayRate <= 0.f) return TEXT("Play rate must be finite and positive");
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
            const auto* Strike = CastChecked<UAMEBladeWindowNotifyState>(Event.NotifyStateClass);
            if (Strike->TraceStart.IsNone() != Strike->TraceEnd.IsNone() || (!Strike->TraceStart.IsNone()
                && (!Mesh->DoesSocketExist(Strike->TraceStart) || !Mesh->DoesSocketExist(Strike->TraceEnd))))
                return TEXT("A strike's own trace needs both of its sockets on the mesh");
            if (Event.GetDuration() <= 0.f || Event.GetTriggerTime() < 0.f
                || Event.GetEndTriggerTime() >= Montage->GetPlayLength())
                return TEXT("Blade notify needs positive duration and recovery before montage end");
        }
    }
    if (Windows < 1) return TEXT("An attack montage needs an AME Blade Window notify state for each strike");
    return nullptr;
}
