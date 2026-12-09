#pragma once

#include "StateTreeTaskBase.h"
#include "AMEOpponentTask.generated.h"

UENUM()
enum class EAMEOpponentPhase : uint8
{
    Approach,
    Attack,
    Recover
};

USTRUCT()
struct FAMEOpponentTaskInstanceData
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category="Parameter")
    EAMEOpponentPhase Phase = EAMEOpponentPhase::Approach;
};

USTRUCT(meta=(DisplayName="AME Opponent Phase"))
struct AME_API FAMEOpponentTask : public FStateTreeTaskCommonBase
{
    GENERATED_BODY()

    using FInstanceDataType = FAMEOpponentTaskInstanceData;
    virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }

    virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context,
        const FStateTreeTransitionResult& Transition) const override;
    virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};
