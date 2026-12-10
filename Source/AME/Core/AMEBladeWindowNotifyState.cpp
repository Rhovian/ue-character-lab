#include "AMEBladeWindowNotifyState.h"

#include "AMEBladeTraceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

namespace
{
UAMEBladeTraceComponent* FindBlade(USkeletalMeshComponent* Mesh)
{
    AActor* Owner = Mesh ? Mesh->GetOwner() : nullptr;
    return Owner ? Owner->FindComponentByClass<UAMEBladeTraceComponent>() : nullptr;
}
}

void UAMEBladeWindowNotifyState::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
    if (UAMEBladeTraceComponent* Blade = FindBlade(MeshComp))
    {
        Blade->BeginBladeWindow(MeshComp, Animation, *this);
    }
}

void UAMEBladeWindowNotifyState::NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
    const FAnimNotifyEventReference& EventReference)
{
    if (UAMEBladeTraceComponent* Blade = FindBlade(MeshComp))
    {
        Blade->EndBladeWindow(MeshComp, Animation);
    }
}
