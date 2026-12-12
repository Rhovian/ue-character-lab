#include "AMECombatTuningPanel.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Core/AMEMeleeContact.h"
#include "Editor.h"
#include "Enemy/AMEMeleeOpponent.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IDetailsView.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "WorkspaceMenuStructure.h"
#include "WorkspaceMenuStructureModule.h"

#define LOCTEXT_NAMESPACE "AMECombatTuning"

namespace
{
const FName TuningTabId(TEXT("AMECombatTuning"));
IConsoleCommand* OpenCommand = nullptr;

UWorld* GetPlayWorld()
{
    return GEditor ? GEditor->PlayWorld.Get() : nullptr;
}

// Runs one of the game's practice commands in the play session, as its key would.
FReply Run(const TCHAR* Command)
{
    if (UWorld* World = GetPlayWorld()) IConsoleManager::Get().ProcessUserConsoleInput(Command, *GLog, World);
    return FReply::Handled();
}

// Time and opponent switches over a play session, and the contact assets edited in place: a contact reads its
// weapon's sounds and effects and the contact rules as it lands, so a change shows on the next one.
class SCombatTuningPanel final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCombatTuningPanel) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        FDetailsViewArgs Args;
        Args.bHideSelectionTip = true;
        Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
        Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);

        TArray<FAssetData> Found;
        const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
        Registry.GetAssetsByClass(UAMEWeaponContact::StaticClass()->GetClassPathName(), Found);
        Registry.GetAssetsByClass(UAMEContactRules::StaticClass()->GetClassPathName(), Found);
        Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });
        const auto Assets = SNew(SWrapBox).UseAllottedSize(true);
        for (const FAssetData& Asset : Found)
        {
            Assets->AddSlot().Padding(0, 0, 4, 4)
                [SNew(SButton)
                    .Text_Lambda([this, Asset]
                    {
                        const bool bShown = Shown == Asset.GetSoftObjectPath();
                        return FText::FromString((bShown ? TEXT("▶ ") : TEXT("")) + Asset.AssetName.ToString());
                    })
                    .OnClicked_Lambda([this, Asset] { return Show(Asset); })];
        }
        if (!Found.IsEmpty()) Show(Found[0]);

        const auto Playing = [] { return GetPlayWorld() != nullptr; };
        const auto Command = [Playing](const FText& Label, const TCHAR* Line, const FText& Help)
        {
            return SNew(SButton).Text(Label).ToolTipText(Help).IsEnabled_Lambda(Playing)
                .OnClicked_Lambda([Line] { return Run(Line); });
        };
        const auto Row = [](std::initializer_list<TSharedRef<SWidget>> Buttons)
        {
            const auto Box = SNew(SWrapBox).UseAllottedSize(true);
            for (const TSharedRef<SWidget>& Button : Buttons) Box->AddSlot().Padding(0, 0, 4, 4)[Button];
            return Box;
        };
        const auto Heading = [](const FText& Text)
        {
            return SNew(STextBlock).Text(Text).Font(FAppStyle::GetFontStyle("BoldFont"));
        };

        ChildSlot
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 2)[Heading(LOCTEXT("Time", "Time"))]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 2)
            [Row({
                Command(LOCTEXT("Pause", "Pause / resume"), TEXT("AME.Tune.Pause"), LOCTEXT("PauseHelp", "Pause or resume the game. P during play.")),
                Command(LOCTEXT("Step", "Step a frame"), TEXT("AME.Tune.Step"), LOCTEXT("StepHelp", "While paused, run one frame.")),
                Command(LOCTEXT("Full", "1 x"), TEXT("AME.Tune.Speed 1"), LOCTEXT("SpeedHelp", "How fast the game runs. O during play steps through these.")),
                Command(LOCTEXT("Half", "0.5 x"), TEXT("AME.Tune.Speed 0.5"), LOCTEXT("SpeedHelp", "How fast the game runs. O during play steps through these.")),
                Command(LOCTEXT("Quarter", "0.25 x"), TEXT("AME.Tune.Speed 0.25"), LOCTEXT("SpeedHelp", "How fast the game runs. O during play steps through these.")),
                Command(LOCTEXT("Tenth", "0.1 x"), TEXT("AME.Tune.Speed 0.1"), LOCTEXT("SpeedHelp", "How fast the game runs. O during play steps through these.")),
            })]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
            [SNew(STextBlock).Text_Lambda([]
            {
                const UWorld* World = GetPlayWorld();
                if (!World) return LOCTEXT("NotPlaying", "Start a play session to use the time and opponent switches.");
                return FText::Format(LOCTEXT("TimeState", "{0}, speed {1} x. Press ; during play to free the mouse for this panel, and again to give it back."),
                    UGameplayStatics::IsGamePaused(World) ? LOCTEXT("Paused", "Paused") : LOCTEXT("Running", "Running"),
                    FText::AsNumber(UGameplayStatics::GetGlobalTimeDilation(World)));
            })]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 6, 8, 2)[Heading(LOCTEXT("Opponent", "Opponent"))]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 2)
            [Row({
                Command(LOCTEXT("Engage", "Attacks you"), TEXT("AME.Opponent.Engage"), LOCTEXT("EngageHelp", "Switch whether the opponent attacks. [ during play.")),
                Command(LOCTEXT("Attacks", "Attack type"), TEXT("AME.Opponent.Attacks"), LOCTEXT("AttacksHelp", "Step through lights, heavies and the mix. = during play.")),
                Command(LOCTEXT("Guard", "Guards"), TEXT("AME.Opponent.Guard"), LOCTEXT("GuardHelp", "Switch whether the opponent blocks every strike. ] during play.")),
                Command(LOCTEXT("Parry", "Parries"), TEXT("AME.Opponent.Parry"), LOCTEXT("ParryHelp", "Switch whether the opponent deflects every strike. ' during play.")),
                Command(LOCTEXT("NoDefeat", "Nobody defeated"), TEXT("AME.Combat.ToggleNoDefeat"), LOCTEXT("NoDefeatHelp", "Switch whether anyone can be defeated. \\ during play.")),
            })]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
            [SNew(STextBlock).AutoWrapText(true).Text_Lambda([]
            {
                return FText::FromString(AAMEMeleeOpponent::DescribeDrill(GetPlayWorld()));
            })]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 6, 8, 2)[Heading(LOCTEXT("Assets", "Sounds, effects and feel"))]
            + SVerticalBox::Slot().AutoHeight().Padding(8, 2)[Assets]
            + SVerticalBox::Slot().FillHeight(1.f).Padding(8, 2, 8, 8)[Details.ToSharedRef()]
        ];
    }

private:
    TSharedPtr<IDetailsView> Details;
    FSoftObjectPath Shown;

    FReply Show(const FAssetData& Asset)
    {
        Shown = Asset.GetSoftObjectPath();
        Details->SetObject(Asset.GetAsset());
        return FReply::Handled();
    }
};
}

void RegisterAMECombatTuningPanel()
{
    FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TuningTabId, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
        {
            return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SCombatTuningPanel)];
        }))
        .SetDisplayName(LOCTEXT("Title", "Combat Tuning"))
        .SetTooltipText(LOCTEXT("TitleHelp", "Pause, slow and step a play session, switch the opponent's practice modes, and edit contact sounds, effects and feel."))
        .SetGroup(WorkspaceMenu::GetMenuStructure().GetLevelEditorCategory());
    OpenCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("AME.Tune.Panel"), TEXT("Open the Combat Tuning panel."),
        FConsoleCommandDelegate::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(TuningTabId); }), ECVF_Default);
}

void UnregisterAMECombatTuningPanel()
{
    if (OpenCommand) IConsoleManager::Get().UnregisterConsoleObject(OpenCommand);
    OpenCommand = nullptr;
    FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TuningTabId);
}

#undef LOCTEXT_NAMESPACE
