#if WITH_EDITOR

#include "AMEOpponentTask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StateTreeComponentSchema.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "StateTree.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeFactory.h"
#include "StateTreeState.h"
#include "UObject/Package.h"

namespace
{
void BuildOpponentTree()
{
    constexpr TCHAR PackageName[] = TEXT("/Game/AME/Enemy/ST_MeleeOpponent");
    constexpr TCHAR Path[] = TEXT("/Game/AME/Enemy/ST_MeleeOpponent.ST_MeleeOpponent");
    UObject* Asset = FindObject<UObject>(nullptr, Path);
    if (!Asset && FPackageName::DoesPackageExist(PackageName))
    {
        Asset = LoadObject<UObject>(nullptr, Path);
        if (!Asset)
        {
            UE_LOG(LogTemp, Error, TEXT("Opponent StateTree package exists but %s failed to load"), Path);
            return;
        }
    }
    if (!Asset)
    {
        UPackage* Package = CreatePackage(PackageName);
        auto* Factory = NewObject<UStateTreeFactory>();
        Factory->SetSchemaClass(UStateTreeComponentSchema::StaticClass());
        Asset = Factory->FactoryCreateNew(UStateTree::StaticClass(), Package, TEXT("ST_MeleeOpponent"),
            RF_Public | RF_Standalone | RF_Transactional, nullptr, nullptr);
        if (!Asset)
        {
            UE_LOG(LogTemp, Error, TEXT("Opponent StateTree factory could not create %s"), Path);
            return;
        }
        FAssetRegistryModule::AssetCreated(Asset);
    }

    auto* Tree = Cast<UStateTree>(Asset);
    auto* Data = Tree ? Cast<UStateTreeEditorData>(Tree->EditorData) : nullptr;
    auto* Schema = Data ? Cast<UStateTreeComponentSchema>(Data->Schema) : nullptr;
    UStateTreeState* Root = Data && Data->SubTrees.Num() == 1 ? Data->SubTrees[0].Get() : nullptr;
    if (!Schema || Schema->GetContextActorClass() != AActor::StaticClass() || !Root
        || !Root->Children.IsEmpty() || !Root->Tasks.IsEmpty() || !Root->Transitions.IsEmpty()
        || !Data->GlobalTasks.IsEmpty() || !Data->Evaluators.IsEmpty())
    {
        UE_LOG(LogTemp, Error, TEXT("Expected a blank StateTree Component asset (Actor context) at %s"), Path);
        return;
    }

    auto& Approach = Root->AddChildState(TEXT("Approach"));
    auto& Attack = Root->AddChildState(TEXT("Attack"));
    auto& Recover = Root->AddChildState(TEXT("Recover"));
    Approach.AddTask<FAMEOpponentTask>().GetInstanceData().Phase = EAMEOpponentPhase::Approach;
    Attack.AddTask<FAMEOpponentTask>().GetInstanceData().Phase = EAMEOpponentPhase::Attack;
    Recover.AddTask<FAMEOpponentTask>().GetInstanceData().Phase = EAMEOpponentPhase::Recover;

    constexpr auto Completed = EStateTreeTransitionTrigger::OnStateSucceeded;
    constexpr auto GoTo = EStateTreeTransitionType::GotoState;
    Approach.AddTransition(Completed, GoTo, &Attack);
    Attack.AddTransition(Completed, GoTo, &Recover);
    Recover.AddTransition(Completed, GoTo, &Approach);

    // Use the same synchronous compile path as UE 5.8 StateTreeFactory.
    FStateTreeCompilerLog Log;
    if (!UStateTreeEditingSubsystem::CompileStateTree(Tree, Log))
    {
        Log.DumpToLog(Tree, LogTemp);
        Root->Children.Reset();
        UE_LOG(LogTemp, Error, TEXT("Opponent StateTree compile failed for %s"), Path);
        return;
    }

    Tree->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("Opponent StateTree compiled. Save %s"), Path);
}

FAutoConsoleCommand BuildOpponentTreeCommand(
    TEXT("AME.Opponent.BuildTree"),
    TEXT("Create, populate and compile the melee opponent StateTree."),
    FConsoleCommandDelegate::CreateStatic(&BuildOpponentTree));
}

#endif
