#include "AMEOpponentAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"

struct FAMEOpponentAnimProxy : FAnimInstanceProxy
{
    using FAnimInstanceProxy::FAnimInstanceProxy;

    virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
    {
        FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
        const auto& Anim = *CastChecked<UAMEOpponentAnimInstance>(Instance);
        if (Serial == Anim.Serial) return;
        Serial = Anim.Serial;
        Clip = Anim.Clip;
        bLoop = Anim.bLoop;
        Time = Anim.StartPosition;
        BlendSeconds = Anim.BlendSeconds;
        BlendElapsed = 0.f;
        // The frozen base pose is the blend source, so interrupting a blend starts from where it got to.
        BlendFrom = LastPose;
    }

    virtual void UpdateAnimationNode(const FAnimationUpdateContext& Context) override
    {
        // The same bookkeeping an animation graph's slot node does (UE 5.8 AnimNode_Slot.cpp).
        if (!SlotCounter.IsSynchronized_Counter(GetSlotNodeInitializationCounter()))
        {
            SlotCounter.SynchronizeWith(GetSlotNodeInitializationCounter());
            RegisterSlotNodeWithAnimInstance(SlotName);
        }
        GetSlotWeight(SlotName, SlotWeight, SourceWeight, TotalWeight);
        UpdateSlotNodeWeight(SlotName, SlotWeight, Context.GetFinalBlendWeight());
        if (!Clip) return;
        const float Length = Clip->GetPlayLength();
        Time += Context.GetDeltaTime() * Clip->RateScale;
        Time = bLoop && Length > 0.f ? FMath::Fmod(Time, Length) : FMath::Min(Time, Length);
        BlendElapsed += Context.GetDeltaTime();
    }

    virtual bool Evaluate(FPoseContext& Output) override
    {
        if (!Clip) return false;
        FAnimationPoseData Pose(Output);
        Clip->GetAnimationPose(Pose, FAnimExtractContext(static_cast<double>(Time), false));

        const int32 Bones = Output.Pose.GetNumBones();
        if (BlendElapsed < BlendSeconds && BlendFrom.Num() == Bones)
        {
            const float Alpha = FMath::SmoothStep(0.f, 1.f, BlendElapsed / BlendSeconds);
            for (int32 Index = 0; Index < Bones; ++Index)
            {
                FTransform& Bone = Output.Pose[FCompactPoseBoneIndex(Index)];
                Bone.Blend(BlendFrom[Index], FTransform(Bone), Alpha);
            }
        }
        LastPose.SetNumUninitialized(Bones, EAllowShrinking::No);
        for (int32 Index = 0; Index < Bones; ++Index)
            LastPose[Index] = Output.Pose[FCompactPoseBoneIndex(Index)];

        if (SlotWeight > ZERO_ANIMWEIGHT_THRESH)
        {
            FPoseContext Source(Output);
            Source = Output;
            const FAnimationPoseData SourceData(Source);
            SlotEvaluatePose(SlotName, SourceData, SourceWeight, Pose, SlotWeight, TotalWeight);
        }
        return true;
    }

    const FName SlotName = TEXT("DefaultSlot");
    FGraphTraversalCounter SlotCounter;
    float SlotWeight = 0.f;
    float SourceWeight = 0.f;
    float TotalWeight = 0.f;
    const UAnimSequence* Clip = nullptr;
    TArray<FTransform> BlendFrom;
    TArray<FTransform> LastPose;
    float Time = 0.f;
    float BlendSeconds = 0.f;
    float BlendElapsed = 0.f;
    uint32 Serial = 0;
    bool bLoop = false;
};

void UAMEOpponentAnimInstance::Play(UAnimSequence* InClip, bool bInLoop, float InBlendSeconds, float InStartPosition)
{
    Clip = InClip;
    bLoop = bInLoop;
    BlendSeconds = InBlendSeconds;
    StartPosition = InStartPosition;
    ++Serial;
}

FAnimInstanceProxy* UAMEOpponentAnimInstance::CreateAnimInstanceProxy()
{
    return new FAMEOpponentAnimProxy(this);
}
