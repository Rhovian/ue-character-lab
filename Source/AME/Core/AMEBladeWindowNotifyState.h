#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "AMEBladeWindowNotifyState.generated.h"

// Place directly on each attack montage. UE owns the queued notify-state lifecycle;
// ACF 4.6 ACMActivateCollisionANS lacks the project authority/hidden-mesh/GAS-session checks.
UCLASS(NotBlueprintable, meta = (DisplayName = "AME Blade Live Window"))
class AME_API UAMEBladeWindowNotifyState : public UAnimNotifyState
{
    GENERATED_BODY()

public:
    virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
    virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation,
        const FAnimNotifyEventReference& EventReference) override;

#if WITH_EDITOR
    virtual bool ShouldFireInEditor() override { return false; }
#endif
};
