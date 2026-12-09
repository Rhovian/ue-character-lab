#include "AMEStanceMontageAuthoring.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "ScopedTransaction.h"

bool UAMEStanceMontageAuthoring::AppendIdleLoop(UAnimMontage* Montage, UAnimSequence* IdleLoop)
{
    if (!Montage || !IdleLoop || Montage->GetSkeleton() != IdleLoop->GetSkeleton()
        || Montage->SlotAnimTracks.Num() != 1 || Montage->CompositeSections.Num() != 1
        || Montage->IsValidSectionName(TEXT("Loop")) || IdleLoop->GetPlayLength() <= 0.f)
    {
        return false;
    }

    FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;
    if (Track.AnimSegments.Num() != 1 || Track.AnimSegments[0].StartPos != 0.f
        || !FMath::IsNearlyEqual(Track.GetLength(), Montage->GetPlayLength()) || Track.GetLength() <= 0.f)
    {
        return false;
    }

    const FScopedTransaction Transaction(NSLOCTEXT("AMEStanceMontage", "AppendLoop", "Append stance idle loop"));
    Montage->Modify();
    const float LoopStart = Track.GetLength();
    FAnimSegment& Loop = Track.AnimSegments.AddDefaulted_GetRef();
    Loop.SetAnimReference(IdleLoop, true);
    Loop.StartPos = LoopStart;
    Montage->SetCompositeLength(Track.GetLength());
    const int32 Section = Montage->AddAnimCompositeSection(TEXT("Loop"), LoopStart);
    Montage->CompositeSections[0].NextSectionName = TEXT("Loop");
    Montage->CompositeSections[Section].NextSectionName = TEXT("Loop");
    Montage->RefreshCacheData();
    Montage->PostEditChange();
    return true;
}
