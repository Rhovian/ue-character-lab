#include "AbilitySystemComponent.h"
#include "AMECombatTuningPanel.h"
#include "AMEEquippedGripPanel.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/AMEToggleWeaponStance.h"
#include "Combat/AMEWeaponStanceComponent.h"
#include "Combat/AMEWeaponStanceData.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "LevelEditor.h"
#include "Modules/ModuleManager.h"
#include "PlayInEditorDataTypes.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "ToolMenus.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AMETransitionWorkbench"

namespace
{
const FName TabName(TEXT("AMEAnimationTransitions"));
const TCHAR* StancePath = TEXT("/Game/AME/Engineer/Data/DA_EngineerWeaponStance.DA_EngineerWeaponStance");

enum class ETransition : uint8 { Draw, Stow };
enum class ETakeStage : uint8 { Idle, Opening, Settling, Equipping, Playing, Finished };

struct FBlendSettings
{
    float Duration = .14f;
    float Lead = .18f;
    EAlphaBlendOption Curve = EAlphaBlendOption::HermiteCubic;
};

struct FTake
{
    ETransition Transition;
    FBlendSettings Blend;
    bool bDraft;
    bool bInspect;
};

FBlendSettings ReadBlend(const UAMEWeaponStanceData& Data, ETransition Transition)
{
    if (Transition == ETransition::Draw)
        return {Data.ArmedMontage->BlendIn.GetBlendTime(), 0.f, Data.ArmedMontage->BlendIn.GetBlendOption()};
    return {Data.StowMontage->BlendOut.GetBlendTime(), Data.StowMontage->BlendOutTriggerTime,
            Data.StowMontage->BlendOut.GetBlendOption()};
}

void WriteBlend(UAMEWeaponStanceData& Data, ETransition Transition, const FBlendSettings& Settings)
{
    if (Transition == ETransition::Draw)
    {
        Data.DrawMontage->BlendOut.SetBlendTime(Settings.Duration);
        Data.DrawMontage->BlendOut.SetBlendOption(Settings.Curve);
        Data.ArmedMontage->BlendIn.SetBlendTime(Settings.Duration);
        Data.ArmedMontage->BlendIn.SetBlendOption(Settings.Curve);
        return;
    }
    Data.StowMontage->BlendOut.SetBlendTime(Settings.Duration);
    Data.StowMontage->BlendOut.SetBlendOption(Settings.Curve);
    Data.StowMontage->BlendOutTriggerTime = Settings.Lead;
}

class STransitionWorkbench final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(STransitionWorkbench) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&)
    {
        Asset.Reset(LoadObject<UAMEWeaponStanceData>(nullptr, StancePath));
        if (IsReady())
        {
            ReloadDraft();
            Status = LOCTEXT("Ready", "Choose a transition. Each take starts from a fresh L_Greybox play session.");
        }
        else
        {
            Status = LOCTEXT("Missing", "Choose a stance with draw, stow and armed idle montages.");
        }

        ChildSlot
        [
            SNew(SBorder).Padding(12)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SObjectPropertyEntryBox)
                    .AllowedClass(UAMEWeaponStanceData::StaticClass())
                    .AllowClear(false)
                    .IsEnabled_Lambda([this] { return !Pending.IsSet() && !bOwnsPIE; })
                    .ObjectPath_Lambda([this] { return Asset ? Asset->GetPathName() : FString(); })
                    .OnObjectChanged_Lambda([this](const FAssetData& Choice)
                    {
                        Asset.Reset(Cast<UAMEWeaponStanceData>(Choice.GetAsset()));
                        if (IsReady()) ReloadDraft();
                        Status = IsReady() ? LOCTEXT("SetReady", "Ready to preview the selected pawn stance.")
                            : LOCTEXT("Incomplete", "Assign draw, stow and armed idle montages to this stance.");
                    })
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [ Button(LOCTEXT("Draw", "Draw"), [this] { Selected = ETransition::Draw; },
                             [this] { return Selected != ETransition::Draw; }) ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [ Button(LOCTEXT("Stow", "Stow"), [this] { Selected = ETransition::Stow; },
                             [this] { return Selected != ETransition::Stow; }) ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [ NumberRow(LOCTEXT("BlendTime", "Blend duration (s)"), &FBlendSettings::Duration, false) ]
                + SVerticalBox::Slot().AutoHeight()
                [ NumberRow(LOCTEXT("BlendLead", "Start before clip end (s)"), &FBlendSettings::Lead, true) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 8)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [ SNew(STextBlock).Text(LOCTEXT("Curve", "Blend curve")) ]
                    + SHorizontalBox::Slot().FillWidth(1.f)
                    [
                        SNew(SComboButton)
                        .OnGetMenuContent(this, &STransitionWorkbench::CurveMenu)
                        .ButtonContent()
                        [ SNew(STextBlock).Text_Lambda([this] { return CurveLabel(Draft().Curve); }) ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [ Button(LOCTEXT("PlayDraft", "Play Draft"), [this] { PlayDraft(); }) ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [ Button(LOCTEXT("PlaySaved", "Play Saved"), [this] { QueueTake(false); }) ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [
                        SNew(SComboButton)
                        .OnGetMenuContent(this, &STransitionWorkbench::InspectMenu)
                        .ButtonContent()
                        [ SNew(STextBlock).Text(LOCTEXT("Inspect", "Inspect Handoff")) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [ Button(LOCTEXT("ResetDraft", "Reset Draft"), [this] { Draft() = ReadBlend(*Asset, Selected); }, [this] { return IsReady(); }) ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 5)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [ Button(LOCTEXT("Pause", "Pause / Resume"), [this] { TogglePause(); }, [this] { return GetWorld() != nullptr; }) ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
                    [ Button(LOCTEXT("Step", "Step Frame"), [this] { StepFrame(); }, [this] { return GetWorld() && GetWorld()->bDebugPauseExecution; }) ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [ Button(LOCTEXT("Stop", "Stop"), [this] { StopTake(); }, [this] { return bOwnsPIE || Pending.IsSet(); }) ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [ Check(LOCTEXT("Half", "Half speed"), bHalfSpeed, [this] { UpdateSpeed(); }) ]
                    + SVerticalBox::Slot().AutoHeight()
                    [ Check(LOCTEXT("Side", "Side camera"), bSideCamera, [this] { UpdateCamera(); }) ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
                [ Button(LOCTEXT("Save", "Save Blend to Montages"), [this] { SaveBlend(); }) ]
                + SVerticalBox::Slot().AutoHeight()
                [ SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return Status; }) ]
                + SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
                [ SNew(STextBlock).Text_Lambda([this] { return TakeTime(); }) ]
            ]
        ];
        Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &STransitionWorkbench::TickTake));
    }

    void PlayDraft() { QueueTake(true); }

    ~STransitionWorkbench() override
    {
        FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
        StopTake();
    }

private:
    TStrongObjectPtr<UAMEWeaponStanceData> Asset;
    TStrongObjectPtr<ULevelEditorPlaySettings> PlaySettings;
    TWeakObjectPtr<UAMEWeaponStanceComponent> Stance;
    TWeakObjectPtr<APawn> Pawn;
    TWeakObjectPtr<ACameraActor> SideCamera;
    FTSTicker::FDelegateHandle Ticker;
    FBlendSettings DrawDraft;
    FBlendSettings StowDraft;
    TOptional<FTake> Pending;
    TOptional<FTake> Active;
    ETransition Selected = ETransition::Stow;
    ETakeStage Stage = ETakeStage::Idle;
    FText Status;
    float ReadyAt = 0.f;
    float TransferStartedAt = 0.f;
    float PauseAt = 0.f;
    float FinishAt = 0.f;
    double BootDeadline = 0.;
    bool bOwnsPIE = false;
    TOptional<bool> PreviousBackgroundThrottle;
    bool bHalfSpeed = false;
    bool bSideCamera = false;
    bool bPauseAtHandoff = false;

    bool IsReady() const
    {
        return Asset && Asset->DrawMontage && Asset->StowMontage && Asset->ArmedMontage;
    }

    FBlendSettings& Draft() { return Selected == ETransition::Draw ? DrawDraft : StowDraft; }

    void ReloadDraft()
    {
        DrawDraft = ReadBlend(*Asset, ETransition::Draw);
        StowDraft = ReadBlend(*Asset, ETransition::Stow);
    }

    static TSharedRef<SButton> Button(const FText& Label, TFunction<void()> Click,
                                     TFunction<bool()> Enabled = [] { return true; })
    {
        return SNew(SButton).Text(Label).IsEnabled_Lambda(MoveTemp(Enabled))
            .OnClicked_Lambda([Click = MoveTemp(Click)] { Click(); return FReply::Handled(); });
    }

    static TSharedRef<SCheckBox> Check(const FText& Label, bool& Value, TFunction<void()> Changed = {})
    {
        return SNew(SCheckBox)
            .IsChecked_Lambda([&Value] { return Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
            .OnCheckStateChanged_Lambda([&Value, Changed = MoveTemp(Changed)](ECheckBoxState State)
            {
                Value = State == ECheckBoxState::Checked;
                if (Changed) Changed();
            })
            [ SNew(STextBlock).Text(Label) ];
    }

    TSharedRef<SWidget> NumberRow(const FText& Label, float FBlendSettings::* Member, bool bStowOnly)
    {
        const auto SetValue = [this, Member](float Value) { Draft().*Member = FMath::Clamp(Value, 0.f, MaxValue(Member)); };
        return SNew(SHorizontalBox)
            .Visibility_Lambda([this, bStowOnly]
            {
                return !bStowOnly || Selected == ETransition::Stow ? EVisibility::Visible : EVisibility::Collapsed;
            })
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [ SNew(STextBlock).Text(Label) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 2)
            [
                SNew(SNumericEntryBox<float>)
                .Value_Lambda([this, Member]() -> TOptional<float> { return Draft().*Member; })
                .MinValue(0.f)
                .MaxValue_Lambda([this, Member]() -> TOptional<float> { return MaxValue(Member); })
                .AllowSpin(true)
                .Delta(.01f)
                .OnValueChanged_Lambda(SetValue)
                .OnValueCommitted_Lambda([SetValue](float Value, ETextCommit::Type) { SetValue(Value); })
            ];
    }

    float MaxValue(float FBlendSettings::* Member) const
    {
        return Member == &FBlendSettings::Lead && IsReady() ? Asset->StowMontage->GetPlayLength() : 2.f;
    }

    static FText CurveLabel(EAlphaBlendOption Option)
    {
        return StaticEnum<EAlphaBlendOption>()->GetDisplayNameTextByValue(static_cast<int64>(Option));
    }

    TSharedRef<SWidget> CurveMenu()
    {
        FMenuBuilder Menu(true, nullptr);
        for (const auto Curve : {EAlphaBlendOption::Linear, EAlphaBlendOption::HermiteCubic,
                                 EAlphaBlendOption::Sinusoidal, EAlphaBlendOption::Cubic,
                                 EAlphaBlendOption::ExpInOut})
        {
            Menu.AddMenuEntry(CurveLabel(Curve), FText::GetEmpty(), FSlateIcon(),
                              FUIAction(FExecuteAction::CreateLambda([this, Curve] { Draft().Curve = Curve; })));
        }
        return Menu.MakeWidget();
    }

    UWorld* GetWorld() const { return bOwnsPIE && GEditor ? GEditor->PlayWorld.Get() : nullptr; }

    TSharedRef<SWidget> InspectMenu()
    {
        FMenuBuilder Menu(true, nullptr);
        Menu.AddMenuEntry(LOCTEXT("InspectDraft", "Inspect Draft"), FText::GetEmpty(), FSlateIcon(),
                          FUIAction(FExecuteAction::CreateLambda([this] { QueueTake(true, true); })));
        Menu.AddMenuEntry(LOCTEXT("InspectSaved", "Inspect Saved"), FText::GetEmpty(), FSlateIcon(),
                          FUIAction(FExecuteAction::CreateLambda([this] { QueueTake(false, true); })));
        return Menu.MakeWidget();
    }

    void QueueTake(bool bDraft, bool bInspect = false)
    {
        if (!GEditor || !IsReady()) return;
        if (!bOwnsPIE && GEditor->IsPlaySessionInProgress())
        {
            Status = LOCTEXT("OtherPIE", "Stop the current Play session before starting a workbench take.");
            return;
        }
        const FBlendSettings Blend = bDraft ? Draft() : ReadBlend(*Asset, Selected);
        Pending = FTake{Selected, Blend, bDraft, bInspect};
        if (bOwnsPIE)
        {
            if (GEditor->PlayWorld) GEditor->RequestEndPlayMap();
            else if (GEditor->IsPlaySessionRequestQueued()) GEditor->CancelRequestPlaySession();
        }
        Status = LOCTEXT("Queued", "Starting a fresh take…");
    }

    void StopTake()
    {
        Pending.Reset();
        Active.Reset();
        if (bOwnsPIE && GEditor)
        {
            if (GEditor->PlayWorld) GEditor->RequestEndPlayMap();
            else if (GEditor->IsPlaySessionRequestQueued()) GEditor->CancelRequestPlaySession();
        }
        bOwnsPIE = false;
        Stage = ETakeStage::Idle;
        Pawn.Reset();
        Stance.Reset();
        SideCamera.Reset();
        RestoreBackgroundThrottle();
        Status = LOCTEXT("Stopped", "Take stopped.");
    }

    void StartTake()
    {
        Active = Pending;
        Pending.Reset();
        Pawn.Reset();
        Stance.Reset();
        SideCamera.Reset();
        PlaySettings.Reset(DuplicateObject(GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage()));
        PlaySettings->SetPlayNetMode(PIE_Standalone);
        PlaySettings->SetRunUnderOneProcess(true);
        PlaySettings->SetPlayNumberOfClients(1);
        PlaySettings->bLaunchSeparateServer = false;

        FRequestPlaySessionParams Params;
        Params.EditorPlaySettings = PlaySettings.Get();
        Params.bAllowOnlineSubsystem = false;
        Params.GlobalMapOverride = TEXT("/Game/AME/Test/L_Greybox");
        auto& LevelEditor = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
        if (const auto Viewport = LevelEditor.GetFirstActiveViewport()) Params.DestinationSlateViewport = Viewport;
        auto* Performance = GetMutableDefault<UEditorPerformanceSettings>();
        if (!PreviousBackgroundThrottle.IsSet()) PreviousBackgroundThrottle = Performance->bThrottleCPUWhenNotForeground;
        Performance->bThrottleCPUWhenNotForeground = false;
        GEditor->RequestPlaySession(Params);
        bOwnsPIE = true;
        Stage = ETakeStage::Opening;
        BootDeadline = FPlatformTime::Seconds() + 30.;
    }

    void RestoreBackgroundThrottle()
    {
        if (PreviousBackgroundThrottle.IsSet())
        {
            GetMutableDefault<UEditorPerformanceSettings>()->bThrottleCPUWhenNotForeground = *PreviousBackgroundThrottle;
            PreviousBackgroundThrottle.Reset();
        }
    }

    void Fail(const FText& Message)
    {
        StopTake();
        Status = Message;
    }

    bool TickTake(float)
    {
        if (!GEditor) return true;
        if (Pending.IsSet())
        {
            if (!GEditor->IsPlaySessionInProgress()) StartTake();
            return true;
        }
        if (!bOwnsPIE) return true;
        UWorld* World = GetWorld();
        if (Stage == ETakeStage::Opening)
        {
            APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
            APawn* PlayerPawn = Controller ? Controller->GetPawn() : nullptr;
            if (PlayerPawn)
            {
                auto* Component = PlayerPawn->FindComponentByClass<UAMEWeaponStanceComponent>();
                if (!Component || Component->Stance != Asset.Get() || World->GetNetMode() != NM_Standalone)
                {
                    Fail(LOCTEXT("Prerequisites", "Assign the selected stance to the preview pawn’s Weapon Stance component and run standalone PIE."));
                    return true;
                }
                Pawn = PlayerPawn;
                Stance = Component;
                Controller->SetIgnoreMoveInput(true);
                Controller->SetIgnoreLookInput(true);
                if (Active->bDraft)
                {
                    auto* DraftData = DuplicateObject(Component->Stance.Get(), Component);
                    DraftData->DrawMontage = DuplicateObject(Asset->DrawMontage.Get(), DraftData);
                    DraftData->StowMontage = DuplicateObject(Asset->StowMontage.Get(), DraftData);
                    DraftData->ArmedMontage = DuplicateObject(Asset->ArmedMontage.Get(), DraftData);
                    WriteBlend(*DraftData, Active->Transition, Active->Blend);
                    Component->Stance = DraftData;
                }
                UpdateSpeed();
                UpdateCamera();
                ReadyAt = World->GetTimeSeconds() + .9f;
                Stage = ETakeStage::Settling;
            }
            else if (FPlatformTime::Seconds() >= BootDeadline)
            {
                Fail(LOCTEXT("Timeout", "Unreal did not start the play session."));
            }
            return true;
        }

        if (!World || !Pawn.IsValid() || !Stance.IsValid())
        {
            StopTake();
            return true;
        }
        const float Now = World->GetTimeSeconds();
        if (Stage == ETakeStage::Settling && Now >= ReadyAt)
        {
            if (Active->Transition == ETransition::Draw) BeginTransfer(Now);
            else if (ToggleStance())
            {
                ReadyAt = Now + ClipSeconds(*Stance->Stance->DrawMontage) + .30f;
                Stage = ETakeStage::Equipping;
            }
            else Fail(LOCTEXT("CouldNotEquip", "The native stance ability declined the preparatory draw."));
        }
        else if (Stage == ETakeStage::Equipping && Now >= ReadyAt)
        {
            if (Stance->State.bArmed && Stance->State.TransitionStart < 0.) BeginTransfer(Now);
            else Fail(LOCTEXT("EquipIncomplete", "The engineer did not reach armed idle."));
        }
        else if (Stage == ETakeStage::Playing)
        {
            if (bPauseAtHandoff && Now >= PauseAt)
            {
                bPauseAtHandoff = false;
                Pause(true);
                Status = LOCTEXT("InspectPaused", "Paused before the handoff. Step Frame or resume.");
            }
            if (Now >= FinishAt)
            {
                Stage = ETakeStage::Finished;
                const bool bCompleted = Stance->State.bArmed == (Active->Transition == ETransition::Draw)
                    && Stance->State.TransitionStart < 0.;
                Status = bCompleted ? LOCTEXT("Finished", "Take complete. Replay Draft or Saved to compare.")
                                    : LOCTEXT("Interrupted", "The native transition was interrupted.");
                Pause(true);
                RestoreBackgroundThrottle();
            }
        }
        return true;
    }

    static float ClipSeconds(const UAnimMontage& Montage) { return Montage.GetPlayLength() / Montage.RateScale; }

    bool ToggleStance() const
    {
        auto* ASC = Pawn->FindComponentByClass<UAbilitySystemComponent>();
        return ASC && ASC->TryActivateAbilityByClass(UAMEToggleWeaponStance::StaticClass());
    }

    void BeginTransfer(float Now)
    {
        if (!ToggleStance())
        {
            Fail(LOCTEXT("Rejected", "The native stance ability declined this take."));
            return;
        }
        const bool bStow = Active->Transition == ETransition::Stow;
        const UAnimMontage& Montage = *(bStow ? Stance->Stance->StowMontage : Stance->Stance->DrawMontage);
        const float Length = ClipSeconds(Montage);
        const float Lead = bStow ? Active->Blend.Lead / Montage.RateScale : 0.f;
        PauseAt = Now + FMath::Max(.05f, Length - Lead - .12f);
        FinishAt = Now + Length + FMath::Max(.45f, Active->Blend.Duration + .10f);
        TransferStartedAt = Now;
        bPauseAtHandoff = Active->bInspect;
        Stage = ETakeStage::Playing;
        ShowPlayingStatus();
    }

    void ShowPlayingStatus()
    {
        Status = Active->bDraft ? LOCTEXT("DraftTake", "Playing Draft.") : LOCTEXT("SavedTake", "Playing Saved.");
    }

    FText TakeTime() const
    {
        if (const UWorld* World = GetWorld(); World && (Stage == ETakeStage::Playing || Stage == ETakeStage::Finished))
            return FText::Format(LOCTEXT("TakeSeconds", "{0} s into transition"),
                                 FText::AsNumber(World->GetTimeSeconds() - TransferStartedAt, &TimeFormat));
        return FText::GetEmpty();
    }

    static inline const FNumberFormattingOptions TimeFormat =
        FNumberFormattingOptions().SetMinimumFractionalDigits(2).SetMaximumFractionalDigits(2);

    void Pause(bool bPaused)
    {
        if (GetWorld() && GEditor->SetPIEWorldsPaused(bPaused))
        {
            if (bPaused) GEditor->PlaySessionPaused();
            else GEditor->PlaySessionResumed();
        }
    }

    void TogglePause()
    {
        if (UWorld* World = GetWorld())
        {
            const bool bPaused = !World->bDebugPauseExecution;
            Pause(bPaused);
            if (Stage == ETakeStage::Playing)
            {
                if (bPaused) Status = LOCTEXT("ManuallyPaused", "Take paused.");
                else ShowPlayingStatus();
            }
        }
    }

    void StepFrame()
    {
        if (UWorld* World = GetWorld(); World && World->bDebugPauseExecution)
        {
            World->bDebugFrameStepExecution = true;
            GEditor->SetPIEWorldsPaused(false);
            GEditor->PlaySessionSingleStepped();
        }
    }

    void UpdateSpeed()
    {
        if (UWorld* World = GetWorld()) World->GetWorldSettings()->SetTimeDilation(bHalfSpeed ? .5f : 1.f);
    }

    void UpdateCamera()
    {
        UWorld* World = GetWorld();
        APawn* PlayerPawn = Pawn.Get();
        auto* Controller = PlayerPawn ? Cast<APlayerController>(PlayerPawn->GetController()) : nullptr;
        if (!World || !Controller) return;
        if (bSideCamera)
        {
            const FVector Target = PlayerPawn->GetActorLocation() + FVector(0., 0., -6.);
            const FVector Position = Target + PlayerPawn->GetActorRightVector() * 420.
                + PlayerPawn->GetActorForwardVector() * 80. + FVector(0., 0., 12.);
            if (!SideCamera.IsValid())
            {
                SideCamera = World->SpawnActor<ACameraActor>(Position, (Target - Position).Rotation());
                if (!SideCamera.IsValid()) return;
                SideCamera->GetCameraComponent()->SetFieldOfView(47.f);
                SideCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
            }
            Controller->SetViewTarget(SideCamera.Get());
        }
        else Controller->SetViewTarget(PlayerPawn);
        if (Controller->PlayerCameraManager) Controller->PlayerCameraManager->UpdateCamera(0.f);
    }

    void SaveBlend()
    {
        if (!IsReady()) return;
        TArray<UAnimMontage*> Montages;
        if (Selected == ETransition::Draw) Montages = {Asset->DrawMontage, Asset->ArmedMontage};
        else Montages.Add(Asset->StowMontage);
        TArray<UPackage*> Packages;
        {
            const FScopedTransaction Transaction(LOCTEXT("SaveTransaction", "Edit AME Transition Blend"));
            for (UAnimMontage* Montage : Montages) Montage->Modify();
            WriteBlend(*Asset, Selected, Draft());
            for (UAnimMontage* Montage : Montages)
            {
                Montage->PostEditChange();
                Packages.AddUnique(Montage->GetOutermost());
            }
        }
        Status = UEditorLoadingAndSavingUtils::SavePackages(Packages, false)
            ? LOCTEXT("Saved", "Blend settings saved to the gameplay montages.")
            : LOCTEXT("SaveFailed", "Unreal could not save the montage packages. The edits are still in memory.");
    }
};

class FAMEAnimationEditorModule final : public IModuleInterface
{
public:
    void StartupModule() override
    {
        FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName, FOnSpawnTab::CreateRaw(this, &FAMEAnimationEditorModule::SpawnTab))
            .SetDisplayName(LOCTEXT("Title", "Animation Transitions"))
            .SetMenuType(ETabSpawnerMenuType::Hidden);
        UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAMEAnimationEditorModule::RegisterMenu));
        PlayDraftCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("AME.AnimationTransitions.PlayDraft"),
            TEXT("Open Animation Transitions and run Play Draft for the selected transition."),
            FConsoleCommandDelegate::CreateLambda([this]
            {
                FGlobalTabmanager::Get()->TryInvokeTab(TabName);
                if (const auto Workbench = OpenWorkbench.Pin()) Workbench->PlayDraft();
            }), ECVF_Default);
        RegisterAMECombatTuningPanel();
    }

    void ShutdownModule() override
    {
        if (PlayDraftCommand) IConsoleManager::Get().UnregisterConsoleObject(PlayDraftCommand);
        CloseAMEEquippedGripPanel();
        UnregisterAMECombatTuningPanel();
        UToolMenus::UnRegisterStartupCallback(this);
        UToolMenus::UnregisterOwner(this);
        if (const auto Tab = OpenTab.Pin()) Tab->RequestCloseTab();
        FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
    }

private:
    TWeakPtr<SDockTab> OpenTab;
    TWeakPtr<STransitionWorkbench> OpenWorkbench;
    IConsoleCommand* PlayDraftCommand = nullptr;

    TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
    {
        const auto Workbench = SNew(STransitionWorkbench);
        OpenWorkbench = Workbench;
        auto Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)[Workbench];
        OpenTab = Tab;
        return Tab;
    }

    void RegisterMenu()
    {
        FToolMenuOwnerScoped Owner(this);
        RegisterAMEEquippedGripPanel();
        UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window")->FindOrAddSection("AME")
            .AddMenuEntry(TabName, LOCTEXT("Title", "Animation Transitions"),
                LOCTEXT("OpenTooltip", "Play and tune native engineer animation transitions."), FSlateIcon(),
                FUIAction(FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(TabName); })));
    }
};
}

IMPLEMENT_MODULE(FAMEAnimationEditorModule, AMEAnimationEditor)

#undef LOCTEXT_NAMESPACE
