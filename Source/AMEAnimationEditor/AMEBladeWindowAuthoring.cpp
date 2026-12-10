#include "AMEBladeWindowAuthoring.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Core/AMEBladeWindowNotifyState.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "ScopedTransaction.h"

bool UAMEBladeWindowAuthoring::ConfigureBladeWindow(UAnimMontage* Montage)
{
    if (!Montage || !Montage->GetPathName().StartsWith(TEXT("/Game/AME/"))) return false;

    const auto IsWindow = [](const FAnimNotifyEvent& Event)
    {
        return Event.NotifyStateClass && Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>();
    };
    if (!Montage->Notifies.ContainsByPredicate(IsWindow)) return false;

    const FScopedTransaction Transaction(NSLOCTEXT("AMEBladeWindow", "Configure", "Configure the AME blade windows"));
    Montage->Modify();
    for (FAnimNotifyEvent& Window : Montage->Notifies)
    {
        if (!IsWindow(Window)) continue;
        Window.MontageTickType = EMontageNotifyTickType::Queued;
        Window.NotifyFilterType = ENotifyFilterType::NoFiltering;
        Window.bCanBeFilteredViaRequest = false;
        Window.bTriggerOnDedicatedServer = true;
        Window.bTriggerOnFollower = false;
        Window.TriggerWeightThreshold = ZERO_ANIMWEIGHT_THRESH;
    }
    Montage->RefreshCacheData();
    return true;
}

bool UAMEBladeWindowAuthoring::SetMontageClip(UAnimMontage* Montage, UAnimSequence* Clip)
{
    if (!Montage || !Clip || !Montage->GetPathName().StartsWith(TEXT("/Game/AME/"))
        || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1
        || Clip->GetSkeleton() != Montage->GetSkeleton())
        return false;

    Montage->Modify();
    FAnimSegment& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
    const float Rate = Segment.AnimPlayRate;
    Segment.SetAnimReference(Clip, true);
    Segment.AnimPlayRate = Rate;
    Montage->Notifies.Reset();
    Montage->SetCompositeLength(Montage->CalculateSequenceLength());
    Montage->RefreshCacheData();
    Montage->PostEditChange();
    return true;
}

bool UAMEBladeWindowAuthoring::SetMontageWindup(UAnimMontage* Montage, float WindupEnd, float WindupRate)
{
    if (!Montage || !Montage->GetPathName().StartsWith(TEXT("/Game/AME/")) || Montage->SlotAnimTracks.Num() != 1
        || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty() || !(WindupRate > 0.f))
        return false;
    TArray<FAnimSegment>& Segments = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments;
    // The last segment is the move at its own rate. A windup segment already before it is replaced.
    FAnimSegment Body = Segments.Last();
    const UAnimSequenceBase* Clip = Body.GetAnimReference();
    if (!Clip || !(WindupEnd > 0.f) || WindupEnd >= Clip->GetPlayLength()) return false;

    Montage->Modify();
    FAnimSegment Windup = Body;
    Windup.AnimStartTime = 0.f;
    Windup.AnimEndTime = WindupEnd;
    Windup.AnimPlayRate = WindupRate;
    Windup.StartPos = 0.f;
    Body.AnimStartTime = WindupEnd;
    Body.AnimEndTime = Clip->GetPlayLength();
    Body.StartPos = Windup.GetLength();
    Segments = { Windup, Body };
    Montage->Notifies.Reset();
    Montage->SetCompositeLength(Montage->CalculateSequenceLength());
    Montage->RefreshCacheData();
    Montage->PostEditChange();
    return true;
}

bool UAMEBladeWindowAuthoring::SetBladeSocket(USkeletalMesh* Mesh, FName Socket, FName Bone, FVector Location)
{
    if (!Mesh || !Mesh->GetPathName().StartsWith(TEXT("/Game/AME/")) || Socket.IsNone()
        || Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
        return false;

    Mesh->Modify();
    USkeletalMeshSocket* Found = nullptr;
    for (USkeletalMeshSocket* Existing : Mesh->GetMeshOnlySocketList())
    {
        if (Existing && Existing->SocketName == Socket) Found = Existing;
    }
    if (!Found)
    {
        Found = NewObject<USkeletalMeshSocket>(Mesh, NAME_None, RF_Transactional);
        Found->SocketName = Socket;
        Mesh->AddSocket(Found, false);
    }
    Found->BoneName = Bone;
    Found->RelativeLocation = Location;
    Found->RelativeRotation = FRotator::ZeroRotator;
    return Mesh->MarkPackageDirty();
}
