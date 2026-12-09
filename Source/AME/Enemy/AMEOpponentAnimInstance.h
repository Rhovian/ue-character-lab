#pragma once

#include "Animation/AnimInstance.h"
#include "AMEOpponentAnimInstance.generated.h"

class UAnimSequence;

// A graph in code for a character without an animation Blueprint: one base clip at a time, crossfaded from the
// pose on screen at every change so none can pop, under a DefaultSlot that plays montages over it. Attacks and
// hit reactions arrive as montages through the same paths the engineer's do.
UCLASS(Transient, NotBlueprintable)
class UAMEOpponentAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

public:
    void Play(UAnimSequence* InClip, bool bInLoop, float InBlendSeconds, float InStartPosition = 0.f);

protected:
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
    friend struct FAMEOpponentAnimProxy;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> Clip;

    bool bLoop = false;
    float BlendSeconds = 0.f;
    float StartPosition = 0.f;
    uint32 Serial = 0;
};
