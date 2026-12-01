#include "AMEEngineerMoveset.h"

#include "AMEAttackWindow.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

bool FAMEAttackMove::IsValidFor(USkeletalMeshComponent* Mesh) const
{
    if (!Mesh || !Mesh->GetAnimInstance() || !Montage || !FMath::IsFinite(Damage) || Damage <= 0.f
        || !FMath::IsFinite(BlockChipFraction) || BlockChipFraction < 0.f || BlockChipFraction > 1.f
        || !FMath::IsFinite(TraceRadius) || TraceRadius <= 0.f
        || !Mesh->DoesSocketExist(BladeStart) || !Mesh->DoesSocketExist(BladeEnd)
        || !AMECombat::ValidWindow(StartupSeconds, ActiveSeconds, MinimumRecoverySeconds, Montage->GetPlayLength())
        || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("DefaultSlot")
        || !FMath::IsNearlyEqual(Montage->RateScale, 1.f) || Montage->HasRootMotion())
    {
        return false;
    }
    // M1 is one linear exchange; sections may label time but must not loop or jump.
    for (const FCompositeSection& Section : Montage->CompositeSections)
    {
        if (!Section.NextSectionName.IsNone())
        {
            return false;
        }
    }
    return true;
}
