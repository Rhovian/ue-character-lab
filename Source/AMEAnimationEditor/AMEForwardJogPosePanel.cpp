#include "AMEForwardJogPosePanel.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/BlendSpace.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/IConsoleManager.h"
#include "ScopedTransaction.h"
#include "UObject/MetaData.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AMEForwardJogPose"

namespace
{
constexpr TCHAR OriginalPath[] = TEXT("/Game/AME/Combat/Animation/TwinDaggers/General/Inplace/TwinDaggers_General_Run_Loop");
constexpr TCHAR DraftPath[] = TEXT("/Game/AME/MechanicGirl/Review/AS_MechanicGirl_ForwardJogPoseDraft");

constexpr TCHAR RuntimePosePath[] = TEXT("/Game/AME/Combat/Animation/AS_Engineer_ForwardJog");
constexpr TCHAR RuntimeBlendPath[] = TEXT("/Game/AME/Combat/Animation/BS_Engineer_ArmedJog");
IConsoleCommand* ApplyCommand = nullptr;

bool SaveAndApplyJogDraft(UAnimSequence& Draft)
{
    if (!GEditor || GEditor->IsPlaySessionInProgress()) return false;
    auto* Runtime = LoadObject<UAnimSequence>(nullptr, RuntimePosePath);
    auto* Blend = LoadObject<UBlendSpace>(nullptr, RuntimeBlendPath);
    if (!Runtime || !Blend || Runtime->GetSkeleton() != Draft.GetSkeleton() || Blend->GetSkeleton() != Draft.GetSkeleton()
        || Runtime->GetOutermost()->IsDirty() || Blend->GetOutermost()->IsDirty()) return false;

    const int32 Forward = Blend->GetBlendSamples().IndexOfByPredicate([](const FBlendSample& Sample)
    {
        return FMath::IsNearlyZero(Sample.SampleValue.X);
    });
    if (Forward == INDEX_NONE) return false;
    auto* Expected = LoadObject<UAnimSequence>(nullptr, OriginalPath);
    const UAnimSequence* Current = Blend->GetBlendSamples()[Forward].Animation;
    if (!Expected || (Current != Expected && Current != Runtime)) return false;

    const IAnimationDataModel& DraftModel = *Draft.GetDataModel();
    const IAnimationDataModel& RuntimeModel = *Runtime->GetDataModel();
    const int32 Count = DraftModel.GetNumberOfKeys();
    if (Count != RuntimeModel.GetNumberOfKeys() || DraftModel.GetFrameRate() != RuntimeModel.GetFrameRate()) return false;

    const FName Bones[] = {TEXT("spine_01"), TEXT("clavicle_l"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"),
        TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")};
    TArray<FTransform> SourceTracks[UE_ARRAY_COUNT(Bones)];
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Bones); ++Index)
    {
        const FName Bone = Bones[Index];
        if (!DraftModel.IsValidBoneTrackName(Bone) || !RuntimeModel.IsValidBoneTrackName(Bone)) return false;
        DraftModel.GetBoneTrackTransforms(Bone, SourceTracks[Index]);
        if (SourceTracks[Index].Num() != Count) return false;
    }
    if (Draft.GetOutermost()->IsDirty() && !UEditorLoadingAndSavingUtils::SavePackages({Draft.GetOutermost()}, true))
        return false;

    TArray<UPackage*> Packages{Runtime->GetOutermost()};
    {
        const FScopedTransaction Transaction(LOCTEXT("ApplyUndo", "Apply forward jog draft to gameplay"));
        IAnimationDataController& Controller = Runtime->GetController();
        const IAnimationDataController::FScopedBracket Bracket(Controller, LOCTEXT("ApplyTracks", "Copy forward jog pose"));
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Bones); ++Index)
        {
            TArray<FVector> Locations, Scales;
            TArray<FQuat> Rotations;
            for (const FTransform& Key : SourceTracks[Index])
            {
                Locations.Add(Key.GetLocation());
                Rotations.Add(Key.GetRotation());
                Scales.Add(Key.GetScale3D());
            }
            if (!Controller.SetBoneTrackKeys(Bones[Index], Locations, Rotations, Scales)) return false;
        }
        if (Current != Runtime)
        {
            Blend->Modify();
            if (!Blend->ReplaceSampleAnimation(Forward, Runtime)) return false;
            Blend->ResampleData();
            Blend->MarkPackageDirty();
            Packages.Add(Blend->GetOutermost());
        }
    }
    return UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
}

struct FJogField
{
    const TCHAR* Key;
    FText Label;
    FText Help;
    double Initial;
    double Min;
    double Max;
};

const FJogField Fields[] = {
    {TEXT("AME.Jog.ForwardTilt"), LOCTEXT("Tilt", "Forward tilt (°)"),
        LOCTEXT("TiltHelp", "Use a negative value to bring the torso upright."), 0., -35., 35.},
    {TEXT("AME.Jog.LeftSwing"), LOCTEXT("LeftSwing", "Left arm swing (%)"),
        LOCTEXT("SwingHelp", "100 keeps the authored motion. Lower values reduce swing around the arm's average pose."),
        100., 0., 150.},
    {TEXT("AME.Jog.RightSwing"), LOCTEXT("RightSwing", "Right arm swing (%)"),
        LOCTEXT("SwingHelp", "100 keeps the authored motion. Lower values reduce swing around the arm's average pose."),
        100., 0., 150.}
};

struct FJogTrack
{
    FName Bone;
    TArray<FTransform> Keys;
    FQuat Average = FQuat::Identity;
};

class SForwardJogPosePanel final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SForwardJogPosePanel) {}
        SLATE_ARGUMENT(UDebugSkelMeshComponent*, SourcePreview)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        SourcePreview = Args._SourcePreview;
        Original.Reset(LoadObject<UAnimSequence>(nullptr, OriginalPath));
        Draft.Reset(LoadObject<UAnimSequence>(nullptr, DraftPath));
        if (!Original.IsValid() || !Draft.IsValid() || !CacheOriginal())
        {
            ChildSlot[SNew(STextBlock).AutoWrapText(true)
                .Text(LOCTEXT("Unavailable", "The forward jog source or its pose draft could not be loaded."))];
            return;
        }

        auto Rows = SNew(SVerticalBox);
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
            [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)[PreviewButton(LOCTEXT("PlayOriginal", "Play Source"), false)]
            + SHorizontalBox::Slot().FillWidth(1)[PreviewButton(LOCTEXT("PlayDraft", "Play Draft"), true)]];
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Fields); ++Index)
        {
            Rows->AddSlot().AutoHeight().Padding(0, 3)[Field(Index)];
        }
        Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 4)
            [SNew(SButton).Text(LOCTEXT("Save", "Save Jog Pose Draft")).OnClicked_Lambda([this]
            {
                Status = UEditorLoadingAndSavingUtils::SavePackages({Draft->GetOutermost()}, true)
                    ? LOCTEXT("Saved", "Jog pose draft saved.")
                    : LOCTEXT("SaveFailed", "Unreal could not save the jog pose draft.");
                return FReply::Handled();
            })];
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 4)
            [SNew(SButton).Text(LOCTEXT("Apply", "Save & Apply to Gameplay"))
                .OnClicked_Lambda([this]
                {
                    Status = SaveAndApplyJogDraft(*Draft)
                        ? LOCTEXT("Applied", "Saved and applied. Start PIE to test the forward jog.")
                        : LOCTEXT("ApplyFailed", "Could not apply. Stop PIE and check for pending gameplay asset edits.");
                    return FReply::Handled();
                })];
        Rows->AddSlot().AutoHeight()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return Status; })];
        ChildSlot[SNew(SScrollBox) + SScrollBox::Slot().Padding(8)[Rows]];
    }

private:
    TStrongObjectPtr<UAnimSequence> Original;
    TStrongObjectPtr<UAnimSequence> Draft;
    TWeakObjectPtr<UDebugSkelMeshComponent> SourcePreview;
    TArray<FJogTrack> Tracks[UE_ARRAY_COUNT(Fields)];
    TArray<FVector> TiltAxes;
    FText Status = LOCTEXT("Ready", "Type a value and press Enter to preview it.");

    bool CacheOriginal()
    {
        const IAnimationDataModel& Base = *Original->GetDataModel();
        const IAnimationDataModel& Output = *Draft->GetDataModel();
        const int32 NumKeys = Base.GetNumberOfKeys();
        if (NumKeys < 2 || Output.GetNumberOfKeys() != NumKeys || Original->GetSkeleton() != Draft->GetSkeleton()
            || !Base.IsValidBoneTrackName(TEXT("root")) || !Base.IsValidBoneTrackName(TEXT("pelvis"))) return false;

        const auto CacheTrack = [&](int32 FieldIndex, FName Bone)
        {
            if (!Base.IsValidBoneTrackName(Bone) || !Output.IsValidBoneTrackName(Bone)) return false;
            FJogTrack& Track = Tracks[FieldIndex].AddDefaulted_GetRef();
            Track.Bone = Bone;
            Base.GetBoneTrackTransforms(Bone, Track.Keys);
            if (Track.Keys.Num() != NumKeys) return false;

            // Keep quaternion signs in one hemisphere before averaging the authored cycle.
            const FQuat Reference = Track.Keys[0].GetRotation();
            FQuat Sum(0., 0., 0., 0.);
            for (const FTransform& Key : Track.Keys)
            {
                const FQuat Rotation = Key.GetRotation();
                Sum += (Reference | Rotation) < 0. ? Rotation * -1. : Rotation;
            }
            Track.Average = Sum.GetNormalized();
            return true;
        };

        if (!CacheTrack(0, TEXT("spine_01"))) return false;
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const TCHAR Hand = Side == 0 ? TEXT('l') : TEXT('r');
            for (const TCHAR* Bone : {TEXT("clavicle"), TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand")})
            {
                if (!CacheTrack(1 + Side, FName(*FString::Printf(TEXT("%s_%c"), Bone, Hand)))) return false;
            }
        }

        // The authored forward loop travels along +Y. Rotating around -X tips +Z toward +Y.
        const FVector ForwardTiltAxis(-1., 0., 0.);
        TiltAxes.Reserve(NumKeys);
        for (int32 Index = 0; Index < NumKeys; ++Index)
        {
            const FFrameNumber Frame(Index);
            const FTransform Pelvis = Base.GetBoneTrackTransform(TEXT("pelvis"), Frame);
            const FTransform Root = Base.GetBoneTrackTransform(TEXT("root"), Frame);
            TiltAxes.Add((Pelvis * Root).GetRotation().UnrotateVector(ForwardTiltAxis));
        }
        return true;
    }

    double ReadValue(int32 Index) const
    {
        const FJogField& Field = Fields[Index];
        const FString& Saved = Draft->GetOutermost()->GetMetaData().GetValue(Draft.Get(), Field.Key);
        double Value = Field.Initial;
        if (LexTryParseString(Value, *Saved) && FMath::IsFinite(Value))
            return FMath::Clamp(Value, Field.Min, Field.Max);
        return Field.Initial;
    }

    void WriteValue(int32 Index, double Requested)
    {
        const FJogField& Field = Fields[Index];
        if (!FMath::IsFinite(Requested)) return;
        const double Value = FMath::Clamp(Requested, Field.Min, Field.Max);
        if (FMath::IsNearlyEqual(Value, ReadValue(Index), .0001)) return;
        bool bApplied = true;
        {
            IAnimationDataController& Controller = Draft->GetController();
            const IAnimationDataController::FScopedBracket Bracket(Controller, LOCTEXT("Undo", "Tune forward jog pose"));
            for (const FJogTrack& Track : Tracks[Index])
            {
                TArray<FVector> Locations, Scales;
                TArray<FQuat> Rotations;
                Locations.Reserve(Track.Keys.Num());
                Scales.Reserve(Track.Keys.Num());
                Rotations.Reserve(Track.Keys.Num());
                for (int32 Frame = 0; Frame < Track.Keys.Num(); ++Frame)
                {
                    const FTransform& Key = Track.Keys[Frame];
                    Locations.Add(Key.GetLocation());
                    Scales.Add(Key.GetScale3D());
                    const FQuat SourceRotation = Key.GetRotation();
                    Rotations.Add(Index == 0
                        ? (FQuat(TiltAxes[Frame], FMath::DegreesToRadians(Value)) * SourceRotation).GetNormalized()
                        : FQuat::Slerp(Track.Average, SourceRotation, Value / 100.));
                }
                bApplied &= Controller.SetBoneTrackKeys(Track.Bone, Locations, Rotations, Scales);
            }
        }
        if (!bApplied)
        {
            Status = LOCTEXT("WriteFailed", "Unreal could not apply the jog edit.");
            return;
        }
        Draft->GetOutermost()->GetMetaData().SetValue(Draft.Get(), Field.Key, *LexToString(Value));
        Draft->MarkPackageDirty();
        ShowClip(Draft.Get(), false);
        Status = LOCTEXT("Edited", "Draft updated. Save to keep the jog pose.");
    }

    void ShowClip(UAnimSequence* Clip, bool bStartPlaying)
    {
        auto* Mesh = SourcePreview.Get();
        auto* Player = Mesh ? Cast<UAnimSingleNodeInstance>(Mesh->GetAnimInstance()) : nullptr;
        if (!Player) return;
        const bool bMatchingSource = Player->GetAnimationAsset() == Original.Get() || Player->GetAnimationAsset() == Draft.Get();
        const float Position = bMatchingSource ? Player->GetCurrentTime() : .30f;
        const bool bPlaying = bStartPlaying || Player->IsPlaying();
        Mesh->SetDisablePostProcessBlueprint(true);
        if (Player->GetAnimationAsset() != Clip) Player->SetAnimationAsset(Clip);
        Player->SetPosition(Position, false);
        Player->SetPlaying(bPlaying);
    }

    TSharedRef<SWidget> PreviewButton(const FText& Label, bool bDraft)
    {
        return SNew(SButton).Text(Label).OnClicked_Lambda([this, bDraft]
        {
            ShowClip(bDraft ? Draft.Get() : Original.Get(), true);
            return FReply::Handled();
        });
    }

    TSharedRef<SWidget> Field(int32 Index)
    {
        const FJogField& Settings = Fields[Index];
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [SNew(STextBlock).Text(Settings.Label).ToolTipText(Settings.Help)]
            + SHorizontalBox::Slot().FillWidth(.5f)
                [SNew(SNumericEntryBox<double>).AllowSpin(false).MinValue(Settings.Min).MaxValue(Settings.Max)
                    .MaxFractionalDigits(2).ToolTipText(Settings.Help)
                    .Value_Lambda([this, Index] { return TOptional<double>(ReadValue(Index)); })
                    .OnValueCommitted_Lambda([this, Index](double Value, ETextCommit::Type Commit)
                    {
                        if (Commit == ETextCommit::OnEnter || Commit == ETextCommit::OnUserMovedFocus) WriteValue(Index, Value);
                    })]
            + SHorizontalBox::Slot().AutoWidth()
                [SNew(SButton).ContentPadding(FMargin(3, 0)).Text(LOCTEXT("Reset", "↶"))
                    .ToolTipText(LOCTEXT("ResetHelp", "Restore the original clip's value."))
                    .OnClicked_Lambda([this, Index]
                    {
                        WriteValue(Index, Fields[Index].Initial);
                        return FReply::Handled();
                    })];
    }
};
}

TSharedRef<SWidget> MakeAMEForwardJogPosePanel(UDebugSkelMeshComponent* SourcePreview)
{
    return SNew(SForwardJogPosePanel).SourcePreview(SourcePreview);
}

void RegisterAMEForwardJogApply()
{
    ApplyCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("AME.EquippedGrip.ApplyJogDraft"),
        TEXT("Save the jog pose draft and apply its forward upper-body tracks to gameplay."),
        FConsoleCommandDelegate::CreateLambda([]
        {
            auto* Draft = LoadObject<UAnimSequence>(nullptr, DraftPath);
            if (Draft && SaveAndApplyJogDraft(*Draft))
            {
                UE_LOG(LogTemp, Display, TEXT("Forward jog draft applied and saved."));
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("Could not apply forward jog. Check pending edits and stop PIE."));
            }
        }), ECVF_Default);
}

void UnregisterAMEForwardJogApply()
{
    if (ApplyCommand) IConsoleManager::Get().UnregisterConsoleObject(ApplyCommand);
}

#undef LOCTEXT_NAMESPACE
