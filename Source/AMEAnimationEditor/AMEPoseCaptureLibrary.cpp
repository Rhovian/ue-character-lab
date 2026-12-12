#include "AMEPoseCaptureLibrary.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimNode_LinkedInputPose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/AMEMeleeComponent.h"

TMap<FName, FTransform> UAMEPoseCaptureLibrary::GetPostProcessInputBones(
    USkeletalMeshComponent* Mesh, const TArray<FName>& Bones)
{
    TMap<FName, FTransform> Result;
    if (!IsInGameThread() || !Mesh || Mesh->IsRunningParallelEvaluation()) return Result;
    UAnimInstance* Post = Mesh->GetPostProcessInstance();
    const auto* Input = Post ? Post->GetLinkedInputPoseNode() : nullptr;
    if (!Input || !Input->bIsCachedInputPoseInitialized) return Result;

    const auto& Pose = Input->CachedInputPose;
    const auto& Container = Pose.GetBoneContainer();
    for (const FName Name : Bones)
    {
        const int32 MeshIndex = Mesh->GetBoneIndex(Name);
        if (MeshIndex == INDEX_NONE) continue;
        auto Index = Container.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
        if (!Index.IsValid()) continue;
        FTransform Transform = Pose[Index];
        for (Index = Pose.GetParentBoneIndex(Index); Index.IsValid(); Index = Pose.GetParentBoneIndex(Index))
            Transform *= Pose[Index];
        Result.Add(Name, Transform);
    }
    return Result;
}

TMap<FName, float> UAMEPoseCaptureLibrary::GetMeleeState(const AActor* Actor)
{
    TMap<FName, float> Result;
    const auto* Melee = UAMEMeleeComponent::Find(Actor);
    if (!Melee) return Result;
    float Position = 0.f;
    double StartedAt = 0.;
    bool bLoop = false;
    Result.Add(TEXT("GuardPhase"), static_cast<float>(Melee->GetGuardPhase()));
    Result.Add(TEXT("GuardRaised"), Melee->IsGuardRaised());
    Result.Add(TEXT("Reacting"), Melee->IsReacting());
    Result.Add(TEXT("Committed"), Melee->IsCommitted());
    Result.Add(TEXT("GuardClipPosition"), Melee->GetGuardClip(Position, StartedAt, bLoop) ? Position : -1.f);
    return Result;
}
