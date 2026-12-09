#include "AMEEquippedGripPanel.h"
#include "AMEForwardJogPosePanel.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/Skeleton.h"
#include "GameFramework/Actor.h"
#include "Animation/DebugSkelMeshComponent.h"
#include "Combat/AMEWeaponStanceData.h"
#include "Components/LineBatchComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "IPersonaToolkit.h"
#include "Layout/WidgetPath.h"
#include "RetargetEditor/IKRetargetEditor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Toolkits/AssetEditorToolkitMenuContext.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/StrongObjectPtr.h"
#include "Toolkits/IToolkitHost.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AMEEquippedGripPanel"

namespace
{
constexpr const TCHAR* RetargetDraft = TEXT("/Game/AME/MechanicGirl/Review/RTG_MechanicGirl_EquippedDraft.RTG_MechanicGirl_EquippedDraft");
constexpr const TCHAR* GripDraft = TEXT("/Game/AME/MechanicGirl/Review/AS_MechanicGirl_DaggerGripDraft.AS_MechanicGirl_DaggerGripDraft");
constexpr const TCHAR* MountDraft = TEXT("/Game/AME/MechanicGirl/Review/DA_MechanicGirl_DaggerMountDraft.DA_MechanicGirl_DaggerMountDraft");
constexpr const TCHAR* PreviewGraph = TEXT("/Game/AME/MechanicGirl/Review/ABP_MechanicGirl_EquippedGripPreview.ABP_MechanicGirl_EquippedGripPreview_C");
constexpr const TCHAR* GaitClips[] = {
    TEXT("/Game/AME/MechanicGirl/Review/AS_MechanicGirl_EquippedReview_Idle"),
    TEXT("/Game/AME/MechanicGirl/Review/AS_MechanicGirl_EquippedReview_Jog")
};
IConsoleCommand* OpenCommand = nullptr;
const FName GripTabId(TEXT("AMEEquippedGrip"));
const TCHAR* Digits[] = {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
const FText DigitLabels[] = {LOCTEXT("Thumb","Thumb"), LOCTEXT("Index","Index"), LOCTEXT("Middle","Middle"),
    LOCTEXT("Ring","Ring"), LOCTEXT("Pinky","Pinky")};
const FText AxisLabels[] = {LOCTEXT("X","X"), LOCTEXT("Y","Y"), LOCTEXT("Z","Z")};
const FText AngleLabels[] = {LOCTEXT("Roll","Roll"), LOCTEXT("Pitch","Pitch"), LOCTEXT("Yaw","Yaw")};
TWeakPtr<SDockTab> OpenTab;
constexpr uint32 GripAxisBatch = 0x414D4547;

struct FSavedGrip
{
    FQuat Fingers[2][5][3];
    FTransform Mounts[2];
    bool bHasFingers = false;
    bool bHasMounts = false;
};

FSavedGrip SavedGrip;

// The numeric input consumes clicks. Listen to its focus path without intercepting it.
class SGripField final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SGripField) {}
        SLATE_DEFAULT_SLOT(FArguments, Content)
        SLATE_EVENT(FSimpleDelegate, OnSelected)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        OnSelected = Args._OnSelected;
        ChildSlot[Args._Content.Widget];
    }

    void OnFocusChanging(const FWeakWidgetPath& Previous, const FWidgetPath& Next, const FFocusEvent& Event) override
    {
        SCompoundWidget::OnFocusChanging(Previous, Next, Event);
        if (Next.ContainsWidget(this)) OnSelected.ExecuteIfBound();
    }

private:
    FSimpleDelegate OnSelected;
};

FName FingerBone(int32 Side, int32 Digit, int32 Joint)
{
    return FName(*FString::Printf(TEXT("%s_%02d_%c"), Digits[Digit], Joint + 1, Side == 0 ? TEXT('l') : TEXT('r')));
}

FVector RotationVector(FQuat Rotation)
{
    if (Rotation.W < 0.) Rotation = Rotation * -1.;
    FVector Axis;
    double Angle;
    Rotation.ToAxisAndAngle(Axis, Angle);
    return Axis * FMath::RadiansToDegrees(Angle);
}

class SEquippedGripPanel final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SEquippedGripPanel) {}
        SLATE_ARGUMENT(UDebugSkelMeshComponent*, SourcePreview)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args)
    {
        Grip.Reset(LoadObject<UAnimSequence>(nullptr, GripDraft));
        Mounts.Reset(LoadObject<UAMEWeaponStanceData>(nullptr, MountDraft));
        if (Mounts.IsValid()) ConfigurePreview(Args._SourcePreview);
        if (!Grip.IsValid() || !Mounts.IsValid() || !Preview.IsValid() || !CacheFingerAxes())
        {
            ChildSlot[SNew(STextBlock).AutoWrapText(true)
                .Text(LOCTEXT("Missing", "The equipped review preview or its draft assets could not be loaded."))];
            return;
        }

        if (!SavedGrip.bHasFingers || !Grip->GetOutermost()->IsDirty()) RememberFingers();
        if (!SavedGrip.bHasMounts || !Mounts->GetOutermost()->IsDirty()) RememberMounts();
        UPackage::PackageSavedWithContextEvent.AddSP(SharedThis(this), &SEquippedGripPanel::OnPackageSaved);

        auto Rows = SNew(SVerticalBox);
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
            [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)[GaitButton(0, LOCTEXT("Idle","Idle"))]
            + SHorizontalBox::Slot().FillWidth(1)[GaitButton(1, LOCTEXT("Jog","Jog"))]];
        Rows->AddSlot().AutoHeight().Padding(0, 0, 0, 8)
            [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)[HandButton(0, LOCTEXT("LeftHand","Left hand"))]
            + SHorizontalBox::Slot().FillWidth(1)[HandButton(1, LOCTEXT("RightHand","Right hand"))]];
        Rows->AddSlot().AutoHeight().Padding(0, 3)
            [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()[SNew(SCheckBox).IsChecked(ECheckBoxState::Checked)
                .OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bShowAxes = State == ECheckBoxState::Checked; })
                [SNew(STextBlock).Text(LOCTEXT("ShowAxes","Show axes"))]]
            + SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0)
                [SNew(STextBlock).Text(LOCTEXT("AxisKey","X / Roll   Y / Pitch   Z / Yaw"))
                    .ToolTipText(LOCTEXT("AxisHelp","Red X, green Y, blue Z. White shows the finger curl axes."))]];
        Rows->AddSlot().AutoHeight().Padding(0, 3)[SNew(STextBlock).Text(LOCTEXT("Curl","Finger curl adjustment (°)"))];
        for (int32 Digit = 0; Digit < 5; ++Digit)
        {
            Rows->AddSlot().AutoHeight().Padding(0, 2)
                [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).Text(DigitLabels[Digit])
                    .OnClicked_Lambda([this, Digit] { SelectFinger(Digit); return FReply::Handled(); })]
                + SHorizontalBox::Slot().FillWidth(1)[Numeric(
                    [this, Digit] { return ReadCurl(Digit); },
                    [this, Digit](double Value) { SetCurl(Digit, Value); },
                    [this, Digit] { ResetFinger(Digit); },
                    [this, Digit] { ShowCurlAxes(Digit); }, 90.,
                    LOCTEXT("CurlHelp","Positive values curl this finger further around the handle."),
                    LOCTEXT("ResetCurlHelp","Restore all three joints of this finger to their saved rotations."))]];
        }

        Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 3)[SNew(STextBlock).Text_Lambda([this]
        {
            return FText::Format(LOCTEXT("FineTitle","{0} joint rotation (°)"), DigitLabels[SelectedDigit]);
        })];
        for (int32 Joint = 0; Joint < 3; ++Joint)
        {
            auto Row = SNew(SHorizontalBox);
            Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
                [SNew(STextBlock).Text(FText::AsNumber(Joint + 1))];
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                Row->AddSlot().FillWidth(1).Padding(1)[LabeledField(AngleLabels[Axis], Numeric(
                    [this, Joint, Axis] { return Track(FingerBone(Side, SelectedDigit, Joint)).Rotator().Euler()[Axis]; },
                    [this, Joint, Axis](double Value) { SetJointAngle(Joint, Axis, Value); },
                    [this, Joint, Axis] { SetJointAngle(Joint, Axis, SavedGrip.Fingers[Side][SelectedDigit][Joint].Rotator().Euler()[Axis]); },
                    [this, Joint, Axis] { AxisTarget = EAxisTarget::Joint; SelectedJoint = Joint; SelectedAxis = Axis; },
                    180., AngleLabels[Axis]))];
            }
            Rows->AddSlot().AutoHeight().Padding(0, 2)[Row];
        }

        for (bool bRotate : {false, true})
        {
            Rows->AddSlot().AutoHeight().Padding(0, 8, 0, 3)[SNew(STextBlock).Text(bRotate
                ? LOCTEXT("MountRotation","Dagger rotation (°)") : LOCTEXT("MountPosition","Dagger position (cm)"))];
            auto Row = SNew(SHorizontalBox);
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                const FText& Label = bRotate ? AngleLabels[Axis] : AxisLabels[Axis];
                Row->AddSlot().FillWidth(1).Padding(1)[LabeledField(Label, Numeric(
                    [this, bRotate, Axis] { return MountValue(bRotate)[Axis]; },
                    [this, bRotate, Axis](double Value) { SetMount(bRotate, Axis, Value); },
                    [this, bRotate, Axis] { SetMount(bRotate, Axis, MountValue(SavedGrip.Mounts[Side], bRotate)[Axis]); },
                    [this, bRotate, Axis] { AxisTarget = bRotate ? EAxisTarget::DaggerRotation : EAxisTarget::DaggerPosition; SelectedAxis = Axis; },
                    bRotate ? 180. : 100., Label))];
            }
            Rows->AddSlot().AutoHeight()[Row];
        }

        Rows->AddSlot().AutoHeight().Padding(0, 9, 0, 2)[SNew(SButton)
            .Text(LOCTEXT("Save","Save Grip and Dagger Draft"))
            .OnClicked_Lambda([this]
            {
                Status = UEditorLoadingAndSavingUtils::SavePackages({Grip->GetOutermost(), Mounts->GetOutermost()}, false)
                    ? LOCTEXT("Saved","Review assets saved.") : LOCTEXT("SaveFailed","Could not save the review assets.");
                return FReply::Handled();
            })];
        Rows->AddSlot().AutoHeight().Padding(0,3)[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this] { return Status; })];
        const auto Pages = SNew(SWidgetSwitcher)
            + SWidgetSwitcher::Slot()[SNew(SScrollBox) + SScrollBox::Slot().Padding(8)[Rows]]
            + SWidgetSwitcher::Slot()[MakeAMEForwardJogPosePanel(Args._SourcePreview)];
        ChildSlot[
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(8, 5)
                [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).Text(LOCTEXT("GripPage", "Grip"))
                    .OnClicked_Lambda([Pages] { Pages->SetActiveWidgetIndex(0); return FReply::Handled(); })]
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton).Text(LOCTEXT("JogPosePage", "Jog Pose"))
                    .OnClicked_Lambda([this, Pages]
                    {
                        AxisTarget = EAxisTarget::None;
                        Pages->SetActiveWidgetIndex(1);
                        return FReply::Handled();
                    })]]
            + SVerticalBox::Slot().FillHeight(1)[Pages]
        ];
    }

    void Tick(const FGeometry&, double, float) override
    {
        if (!Mounts.IsValid()) return;
        for (int32 Index = 0; Index < 2; ++Index)
        {
            if (UStaticMeshComponent* Blade = Daggers[Index].Get())
            {
                const FTransform& Offset = (Index == 0 ? Mounts->Left : Mounts->Right).GripTransform;
                if (!Blade->GetRelativeTransform().Equals(Offset, .0001)) Blade->SetRelativeTransform(Offset);
            }
        }
        DrawSelection();
    }

    ~SEquippedGripPanel() override
    {
        UPackage::PackageSavedWithContextEvent.RemoveAll(this);
        if (ULineBatchComponent* Batch = AxisBatch.Get()) Batch->DestroyComponent();
    }

private:
    enum class EAxisTarget { None, Curl, Joint, DaggerPosition, DaggerRotation };
    TStrongObjectPtr<UAnimSequence> Grip;
    TStrongObjectPtr<UAMEWeaponStanceData> Mounts;
    TWeakObjectPtr<UDebugSkelMeshComponent> Preview;
    TWeakObjectPtr<UDebugSkelMeshComponent> SourcePreview;
    TWeakObjectPtr<UStaticMeshComponent> Daggers[2];
    FVector CurlAxis[2][5][3];
    TWeakObjectPtr<ULineBatchComponent> AxisBatch;
    EAxisTarget AxisTarget = EAxisTarget::None;
    bool bShowAxes = true;
    int32 Side = 0;
    int32 SelectedDigit = 0;
    int32 AxisDigit = 0;
    int32 SelectedJoint = 0;
    int32 SelectedAxis = 0;
    FText Status = LOCTEXT("Enter","Type a value and press Enter to preview it.");

    void ConfigurePreview(UDebugSkelMeshComponent* Source)
    {
        if (!Source || !Source->GetWorld() || Source->GetWorld()->WorldType != EWorldType::EditorPreview) return;
        AActor* Owner = Source->GetOwner();
        if (!Owner || !Mounts->WeaponMesh) return;
        TInlineComponentArray<UDebugSkelMeshComponent*> Meshes(Owner);
        for (UDebugSkelMeshComponent* Mesh : Meshes)
        {
            const UAnimInstance* Instance = Mesh->GetAnimInstance();
            if (Instance && Instance->GetFName() == TEXT("IKRetargetTargetAnimScriptInstance"))
            {
                Preview = Mesh;
                break;
            }
        }
        UDebugSkelMeshComponent* Target = Preview.Get();
        const auto Graph = LoadClass<UAnimInstance>(nullptr, PreviewGraph);
        if (!Target || !Graph)
        {
            Preview.Reset();
            return;
        }

        Target->SetDisablePostProcessBlueprint(false);
        if (!Target->GetPostProcessInstance() || Target->GetPostProcessInstance()->GetClass() != Graph)
            Target->SetOverridePostProcessAnimBP(Graph);

        SourcePreview = Source;
        if (const auto* Animation = Cast<UAnimSingleNodeInstance>(Source->GetAnimInstance());
            Animation && !Animation->GetAnimationAsset())
        {
            PreviewGait(0);
        }

        TInlineComponentArray<UStaticMeshComponent*> Props(Owner);
        for (int32 Hand = 0; Hand < 2; ++Hand)
        {
            const FAMEWeaponMount& Mount = Hand == 0 ? Mounts->Left : Mounts->Right;
            if (!Target->DoesSocketExist(Mount.HandSocket)) continue;
            for (UStaticMeshComponent* Prop : Props)
            {
                if (Prop->GetAttachParent() == Target && Prop->GetAttachSocketName() == Mount.HandSocket)
                {
                    Daggers[Hand] = Prop;
                    break;
                }
            }
            if (!Daggers[Hand].IsValid())
            {
                auto* Blade = NewObject<UStaticMeshComponent>(Owner, NAME_None, RF_Transient);
                Blade->SetMobility(EComponentMobility::Movable);
                Blade->SetStaticMesh(Mounts->WeaponMesh);
                Blade->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Blade->SetupAttachment(Target, Mount.HandSocket);
                Blade->SetRelativeTransform(Mount.GripTransform);
                Owner->AddInstanceComponent(Blade);
                Blade->RegisterComponent();
                Daggers[Hand] = Blade;
            }
        }
    }

    bool CacheFingerAxes()
    {
        if (Grip->GetDataModel()->GetNumberOfKeys() != 2 || !Daggers[0].IsValid() || !Daggers[1].IsValid()) return false;
        const USkeletalMesh* Mesh = Preview->GetSkeletalMeshAsset();
        if (!Mesh) return false;
        const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
        for (int32 Hand = 0; Hand < 2; ++Hand)
        {
            for (int32 Digit = 0; Digit < 5; ++Digit)
            {
                for (int32 Joint = 0; Joint < 3; ++Joint)
                {
                    const FName Name = FingerBone(Hand, Digit, Joint);
                    const int32 Index = Ref.FindBoneIndex(Name);
                    if (Index == INDEX_NONE || !Grip->GetDataModel()->IsValidBoneTrackName(Name)) return false;
                    const FQuat Start = Track(Name).GetRotation();
                    const FQuat Neutral = Ref.GetRefBonePose()[Index].GetRotation();
                    const FVector TowardGrip = RotationVector(Neutral.Inverse() * Start);
                    CurlAxis[Hand][Digit][Joint] = TowardGrip.GetSafeNormal(.001, FVector::UpVector);
                }
            }
        }
        return true;
    }

    void RememberFingers()
    {
        for (int32 Hand = 0; Hand < 2; ++Hand)
            for (int32 Digit = 0; Digit < 5; ++Digit)
                for (int32 Joint = 0; Joint < 3; ++Joint)
                    SavedGrip.Fingers[Hand][Digit][Joint] = Track(FingerBone(Hand, Digit, Joint)).GetRotation();
        SavedGrip.bHasFingers = true;
    }

    void RememberMounts()
    {
        SavedGrip.Mounts[0] = Mounts->Left.GripTransform;
        SavedGrip.Mounts[1] = Mounts->Right.GripTransform;
        SavedGrip.bHasMounts = true;
    }

    void OnPackageSaved(const FString&, UPackage* Package, FObjectPostSaveContext Context)
    {
        if (Context.IsProceduralSave() || Context.IsFromAutoSave()) return;
        if (Package == Grip->GetOutermost()) RememberFingers();
        if (Package == Mounts->GetOutermost()) RememberMounts();
    }

    void SelectFinger(int32 Digit)
    {
        SelectedDigit = Digit;
        ShowCurlAxes(Digit);
    }

    void ShowCurlAxes(int32 Digit)
    {
        AxisDigit = Digit;
        AxisTarget = EAxisTarget::Curl;
    }

    void ResetFinger(int32 Digit)
    {
        const auto IsChanged = [this, Digit](int32 Joint)
        {
            return !Track(FingerBone(Side, Digit, Joint)).GetRotation().Equals(SavedGrip.Fingers[Side][Digit][Joint], .00001);
        };
        if (!IsChanged(0) && !IsChanged(1) && !IsChanged(2)) return;
        IAnimationDataController& Controller = Grip->GetController();
        const IAnimationDataController::FScopedBracket Bracket(Controller, LOCTEXT("ResetFingerUndo","Reset equipped finger"));
        for (int32 Joint = 0; Joint < 3; ++Joint)
        {
            const FName Bone = FingerBone(Side, Digit, Joint);
            FTransform Pose = Track(Bone);
            Pose.SetRotation(SavedGrip.Fingers[Side][Digit][Joint]);
            WriteTrack(Controller, Bone, Pose);
        }
        Status = LOCTEXT("DraftEdited","Preview updated. Save to keep the draft.");
    }

    void DrawSelection()
    {
        const UDebugSkelMeshComponent* Target = Preview.Get();
        if (!Target || !Target->GetWorld()) return;
        ULineBatchComponent* Batch = AxisBatch.Get();
        if (!bShowAxes || AxisTarget == EAxisTarget::None)
        {
            if (Batch && Batch->BatchedLines.Num() > 0) Batch->ClearBatch(GripAxisBatch);
            return;
        }
        if (!Batch)
        {
            Batch = NewObject<ULineBatchComponent>(Target->GetOwner(), NAME_None, RF_Transient);
            Batch->bCalculateAccurateBounds = false;
            Batch->RegisterComponentWithWorld(Target->GetWorld());
            AxisBatch = Batch;
        }
        Batch->ClearBatch(GripAxisBatch);

        TArray<FBatchedLine, TInlineAllocator<3>> Lines;
        if (AxisTarget == EAxisTarget::Curl)
        {
            for (int32 Joint = 0; Joint < 3; ++Joint)
            {
                const FTransform Bone = Target->GetSocketTransform(FingerBone(Side, AxisDigit, Joint));
                const FVector Pivot = Bone.GetLocation();
                const FVector Direction = Bone.TransformVectorNoScale(CurlAxis[Side][AxisDigit][Joint]);
                Lines.Emplace(Pivot, Pivot + 8. * Direction, FLinearColor::White, .15f, 1.5f, SDPG_Foreground, GripAxisBatch);
            }
        }
        else
        {
            FVector Pivot;
            FQuat Frame;
            FRotator Angles = FRotator::ZeroRotator;
            const bool bJoint = AxisTarget == EAxisTarget::Joint;
            if (bJoint)
            {
                const FName Bone = FingerBone(Side, SelectedDigit, SelectedJoint);
                Pivot = Target->GetSocketLocation(Bone);
                Frame = Target->GetSocketQuaternion(Target->GetParentBone(Bone));
                Angles = Track(Bone).Rotator();
            }
            else
            {
                const UStaticMeshComponent* Blade = Daggers[Side].Get();
                if (!Blade) return;
                Pivot = Blade->GetComponentLocation();
                Frame = Target->GetSocketQuaternion(Blade->GetAttachSocketName());
                if (AxisTarget == EAxisTarget::DaggerRotation) Angles = Blade->GetRelativeRotation();
            }

            const FVector Directions[] = {
                FRotator(Angles.Pitch, Angles.Yaw, 0.).RotateVector(FVector::ForwardVector),
                FRotator(0., Angles.Yaw, 0.).RotateVector(FVector::RightVector),
                FVector::UpVector
            };
            const FLinearColor Colors[] = {FLinearColor::Red, FLinearColor::Green, FLinearColor(0.15f, .4f, 1.f)};
            for (int32 Axis = 0; Axis < 3; ++Axis)
            {
                const double Length = (bJoint ? 9. : 15.) * (Axis == SelectedAxis ? 1.35 : 1.);
                Lines.Emplace(Pivot, Pivot + Length * Frame.RotateVector(Directions[Axis]), Colors[Axis], .15f,
                    Axis == SelectedAxis ? 2.5f : 1.5f, SDPG_Foreground, GripAxisBatch);
            }
        }
        Batch->DrawLines(Lines);
    }

    FTransform Track(FName Name) const
    {
        return Grip->GetDataModel()->GetBoneTrackTransform(Name, FFrameNumber(0));
    }

    double ReadCurl(int32 Digit) const
    {
        double Result = 0.;
        for (int32 Joint = 0; Joint < 3; ++Joint)
        {
            const FQuat Current = Track(FingerBone(Side, Digit, Joint)).GetRotation();
            Result += FVector::DotProduct(RotationVector(SavedGrip.Fingers[Side][Digit][Joint].Inverse() * Current),
                CurlAxis[Side][Digit][Joint]);
        }
        return FMath::IsNearlyZero(Result, .005) ? 0. : Result;
    }

    void SetCurl(int32 Digit, double Value)
    {
        const double Delta = Value - ReadCurl(Digit);
        if (FMath::IsNearlyZero(Delta, .001)) return;
        IAnimationDataController& Controller = Grip->GetController();
        const IAnimationDataController::FScopedBracket Bracket(Controller, LOCTEXT("CurlUndo","Edit equipped finger curl"));
        constexpr double Weights[] = {.4, .4, .2};
        for (int32 Joint = 0; Joint < 3; ++Joint)
        {
            const FName Bone = FingerBone(Side, Digit, Joint);
            FTransform Pose = Track(Bone);
            Pose.SetRotation((Pose.GetRotation() *
                FQuat(CurlAxis[Side][Digit][Joint], FMath::DegreesToRadians(Delta * Weights[Joint]))).GetNormalized());
            WriteTrack(Controller, Bone, Pose);
        }
        Status = LOCTEXT("DraftEdited","Preview updated. Save to keep the draft.");
    }

    void SetJointAngle(int32 Joint, int32 Axis, double Value)
    {
        const FName Bone = FingerBone(Side, SelectedDigit, Joint);
        FTransform Pose = Track(Bone);
        FVector Angles = Pose.Rotator().Euler();
        if (FMath::IsNearlyEqual(Angles[Axis], Value, .001)) return;
        Angles[Axis] = Value;
        Pose.SetRotation(FRotator::MakeFromEuler(Angles).Quaternion());
        IAnimationDataController& Controller = Grip->GetController();
        const IAnimationDataController::FScopedBracket Bracket(Controller, LOCTEXT("JointUndo","Edit equipped finger joint"));
        WriteTrack(Controller, Bone, Pose);
        Status = LOCTEXT("DraftEdited","Preview updated. Save to keep the draft.");
    }

    static void WriteTrack(IAnimationDataController& Controller, FName Bone, const FTransform& Pose)
    {
        const FVector Loc = Pose.GetLocation(), Scale = Pose.GetScale3D();
        const FQuat Rot = Pose.GetRotation();
        ensure(Controller.SetBoneTrackKeys(Bone, TArray<FVector>{Loc, Loc}, TArray<FQuat>{Rot, Rot}, TArray<FVector>{Scale, Scale}));
    }

    static FVector MountValue(const FTransform& Transform, bool bRotate)
    {
        return bRotate ? Transform.Rotator().Euler() : Transform.GetLocation();
    }

    FVector MountValue(bool bRotate) const
    {
        return MountValue((Side == 0 ? Mounts->Left : Mounts->Right).GripTransform, bRotate);
    }

    void SetMount(bool bRotate, int32 Axis, double Value)
    {
        FVector Components = MountValue(bRotate);
        if (FMath::IsNearlyEqual(Components[Axis], Value, .001)) return;
        const FScopedTransaction Transaction(LOCTEXT("MountUndo","Edit equipped dagger mount"));
        Mounts->Modify();
        FTransform& Transform = (Side == 0 ? Mounts->Left : Mounts->Right).GripTransform;
        Components[Axis] = Value;
        if (bRotate) Transform.SetRotation(FRotator::MakeFromEuler(Components).Quaternion());
        else Transform.SetLocation(Components);
        Status = LOCTEXT("DraftEdited","Preview updated. Save to keep the draft.");
    }

    void PreviewGait(int32 Gait)
    {
        auto* Source = SourcePreview.Get();
        auto* Animation = Source ? Cast<UAnimSingleNodeInstance>(Source->GetAnimInstance()) : nullptr;
        auto* Clip = LoadObject<UAnimSequence>(nullptr, GaitClips[Gait]);
        if (!Animation || !Clip)
        {
            Status = LOCTEXT("MissingGait","Could not load this equipped gait preview.");
            return;
        }
        Source->SetDisablePostProcessBlueprint(true);
        Animation->SetAnimationAsset(Clip);
        Animation->SetPosition(Gait == 0 ? .35f : 0.f, false);
        Animation->SetPlaying(Gait != 0);
    }

    TSharedRef<SWidget> GaitButton(int32 Gait, const FText& Label)
    {
        return SNew(SButton).Text(Label).OnClicked_Lambda([this, Gait]
        {
            PreviewGait(Gait);
            return FReply::Handled();
        });
    }

    TSharedRef<SWidget> HandButton(int32 Hand, const FText& Label)
    {
        return SNew(SButton)
            .Text_Lambda([this, Hand, Label] {
                return Side == Hand ? FText::Format(LOCTEXT("Active","{0} ✓"), Label) : Label;
            })
            .OnClicked_Lambda([this, Hand] { Side = Hand; return FReply::Handled(); });
    }

    static TSharedRef<SWidget> Numeric(TFunction<double()> Read, TFunction<void(double)> Write,
        TFunction<void()> Reset, TFunction<void()> Select, double Limit, const FText& Help,
        const FText& ResetHelp = LOCTEXT("ResetValueHelp","Restore this value from the last saved draft."))
    {
        return SNew(SGripField).OnSelected(FSimpleDelegate::CreateLambda([Select] { Select(); }))
            [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1)
                [SNew(SNumericEntryBox<double>)
                    .AllowSpin(false).MinValue(-Limit).MaxValue(Limit).MinFractionalDigits(0).MaxFractionalDigits(2)
                    .ToolTipText(Help).Value_Lambda([Read] { return TOptional<double>(Read()); })
                    .OnValueCommitted_Lambda([Write](double Value, ETextCommit::Type Commit)
                    {
                        if (Commit == ETextCommit::OnEnter || Commit == ETextCommit::OnUserMovedFocus) Write(Value);
                    })]
            + SHorizontalBox::Slot().AutoWidth()
                [SNew(SButton).ContentPadding(FMargin(3, 0)).Text(LOCTEXT("ResetGlyph","↶")).ToolTipText(ResetHelp)
                    .OnClicked_Lambda([Select, Reset] { Select(); Reset(); return FReply::Handled(); })]];
    }

    static TSharedRef<SWidget> LabeledField(const FText& Label, const TSharedRef<SWidget>& Widget)
    {
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(Label)]
            + SVerticalBox::Slot().AutoHeight()[Widget];
    }
};

void OpenGripPanel(FAssetEditorToolkit& Editor)
{
    Editor.BringToolkitToFront();
    auto Tabs = Editor.GetTabManager();
    if (!Tabs) Tabs = Editor.GetToolkitHost()->GetTabManager();
    if (!Tabs)
    {
        UE_LOG(LogTemp, Warning, TEXT("Equipped Grip could not find the Retargeter tab manager."));
        return;
    }
    if (const auto Tab = OpenTab.Pin())
    {
        Tabs->DrawAttention(Tab.ToSharedRef());
        Tab->ActivateInParent(ETabActivationCause::SetDirectly);
        return;
    }
    auto* Source = static_cast<FIKRetargetEditor&>(Editor).GetPersonaToolkit()->GetPreviewMeshComponent();
    const auto Tab = SNew(SDockTab).TabRole(ETabRole::DocumentTab).Label(LOCTEXT("Grip","Grip"))
        [SNew(SEquippedGripPanel).SourcePreview(Source)];
    Tabs->InsertNewDocumentTab("DetailsTab", GripTabId, FTabManager::FLiveTabSearch(), Tab);
    Tab->ActivateInParent(ETabActivationCause::SetDirectly);
    OpenTab = Tab;
}

}

void RegisterAMEEquippedGripPanel()
{
    RegisterAMEForwardJogApply();
    OpenCommand = IConsoleManager::Get().RegisterConsoleCommand(TEXT("AME.EquippedGrip.Open"),
        TEXT("Open the equipped Retargeter and its numeric Grip panel."),
        FConsoleCommandDelegate::CreateLambda([]
        {
            auto* Draft = LoadObject<UObject>(nullptr, RetargetDraft);
            auto* Assets = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
            if (!Draft || !Assets->OpenEditorForAsset(Draft)) return;
            IAssetEditorInstance* Instance = Assets->FindEditorForAsset(Draft, false);
            if (Instance && Instance->GetEditorName() == TEXT("IKRetargetEditor"))
                OpenGripPanel(*static_cast<FAssetEditorToolkit*>(Instance));
        }), ECVF_Default);
    UToolMenus::Get()->ExtendMenu("AssetEditor.IKRetargetEditor.ToolBar")->FindOrAddSection("Asset")
        .AddDynamicEntry(GripTabId, FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& Section)
        {
            auto* Context = Section.FindContext<UAssetEditorToolkitMenuContext>();
            if (!Context || !Context->GetEditingObjects().ContainsByPredicate([](const UObject* Object)
            {
                return Object && Object->GetPathName() == RetargetDraft;
            })) return;
            Section.AddEntry(FToolMenuEntry::InitToolBarButton(
                GripTabId, FUIAction(FExecuteAction::CreateLambda([Toolkit = Context->Toolkit]
                {
                    if (const auto Editor = Toolkit.Pin()) OpenGripPanel(*Editor);
                })),
                LOCTEXT("OpenGrip","Grip"), LOCTEXT("OpenGripTip","Numerically adjust equipped fingers and dagger mounts.")));
        }));
}

void CloseAMEEquippedGripPanel()
{
    UnregisterAMEForwardJogApply();
    if (OpenCommand) IConsoleManager::Get().UnregisterConsoleObject(OpenCommand);
    if (const auto Tab = OpenTab.Pin()) Tab->RequestCloseTab();
}

#undef LOCTEXT_NAMESPACE
