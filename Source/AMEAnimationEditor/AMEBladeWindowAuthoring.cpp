#include "AMEBladeWindowAuthoring.h"

#include "Animation/AnimMontage.h"
#include "Core/AMEBladeWindowNotifyState.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "ScopedTransaction.h"

bool UAMEBladeWindowAuthoring::ConfigureBladeWindow(UAnimMontage* Montage)
{
    if (!Montage || !Montage->GetPathName().StartsWith(TEXT("/Game/AME/"))) return false;

    FAnimNotifyEvent* Window = nullptr;
    for (FAnimNotifyEvent& Event : Montage->Notifies)
    {
        if (!Event.NotifyStateClass || !Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>()) continue;
        if (Window) return false;
        Window = &Event;
    }
    if (!Window) return false;

    const FScopedTransaction Transaction(NSLOCTEXT("AMEBladeWindow", "Configure", "Configure the AME blade window"));
    Montage->Modify();
    Window->MontageTickType = EMontageNotifyTickType::Queued;
    Window->NotifyFilterType = ENotifyFilterType::NoFiltering;
    Window->bCanBeFilteredViaRequest = false;
    Window->bTriggerOnDedicatedServer = true;
    Window->bTriggerOnFollower = false;
    Window->TriggerWeightThreshold = ZERO_ANIMWEIGHT_THRESH;
    Montage->RefreshCacheData();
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
