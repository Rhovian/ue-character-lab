#include "AMEPoseCaptureLibrary.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimNode_LinkedInputPose.h"
#include "Components/SkeletalMeshComponent.h"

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
