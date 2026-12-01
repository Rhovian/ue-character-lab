#include "AMEEngineerMoveset.h"

#include "AMEAttackWindow.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"

const TCHAR* FAMEAttackMove::GetConfigurationError(USkeletalMeshComponent* Mesh) const
{
    if (!Mesh || !Mesh->GetAnimInstance()) return TEXT("Hidden mannequin mesh/anim instance missing");
    if (!Montage) return TEXT("Attack montage missing");
    // Damage and chip eligibility are validated by Core's ApplyDamage, not duplicated here.
    if (!FMath::IsFinite(TraceRadius) || TraceRadius <= 0.f) return TEXT("Blade radius must be finite and positive");
    if (!Mesh->DoesSocketExist(BladeStart)) return TEXT("Blade start socket missing on hidden mannequin");
    if (!Mesh->DoesSocketExist(BladeEnd)) return TEXT("Blade end socket missing on hidden mannequin");
    if (!AMECombat::ValidWindow(*this, Montage->GetPlayLength())) return TEXT("Invalid startup/active/recovery or montage too short");
    if (Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("DefaultSlot"))
        return TEXT("Attack montage must have exactly one DefaultSlot track");
    if (!FMath::IsNearlyEqual(Montage->RateScale, 1.f)) return TEXT("Attack montage RateScale must be 1");
    // Translation scale zero does not suppress root rotation. M1 requires fully in-place clips.
    if (Montage->HasRootMotion()) return TEXT("M1 montage must not contain root motion, including rotation");
    for (const FCompositeSection& Section : Montage->CompositeSections)
    {
        if (!Section.NextSectionName.IsNone()) return TEXT("M1 montage sections must not link/loop");
    }
    return nullptr;
}
