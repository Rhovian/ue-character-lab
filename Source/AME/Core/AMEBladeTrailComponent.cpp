#include "AMEBladeTrailComponent.h"

#include "AMEBladeMoveset.h"
#include "AMEBladeTraceComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

namespace
{
    // A blade slower than SlowSpeed leaves nothing, so a dagger that only rides the body through a strike draws no
    // smear. From FullSpeed up it leaves its whole ribbon.
    constexpr float SlowSpeed = 150.f;
    constexpr float FullSpeed = 600.f;
    // A frame's travel of the tip is drawn in curved steps of this length, so a fast swing reads as an arc.
    constexpr float StepLength = 4.f;
    constexpr int32 MaxSteps = 8;
    TAutoConsoleVariable<float> TrailScale(TEXT("ame.Contact.TrailScale"), 1.f,
        TEXT("Scale the opacity of local blade trails. 0 disables them."));

    FVector Spline(const FVector& A, const FVector& B, const FVector& C, const FVector& D, float T)
    {
        // Catmull-Rom through B and C.
        return .5 * (2. * B + (C - A) * T + (2. * A - 5. * B + 4. * C - D) * (T * T)
            + (3. * B - A - 3. * C + D) * (T * T * T));
    }
}

UAMEBladeTrailComponent::UAMEBladeTrailComponent(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    PrimaryComponentTick.bCanEverTick = true;
    // After everything that can still move this frame's blade sockets.
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    SetUsingAbsoluteLocation(true);
    SetUsingAbsoluteRotation(true);
    SetUsingAbsoluteScale(true);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CastShadow = false;
    SetCanEverAffectNavigation(false);
}

void UAMEBladeTrailComponent::Attach(const UAMEBladeTraceComponent& Wielder, USkeletalMeshComponent& Mesh)
{
    if (Mesh.GetNetMode() == NM_DedicatedServer || Find(Mesh)) return;
    auto* Trail = NewObject<UAMEBladeTrailComponent>(Mesh.GetOwner(), NAME_None, RF_Transient);
    Trail->Blade = &Wielder;
    Trail->Source = &Mesh;
    Trail->AddTickPrerequisiteComponent(&Mesh);
    Trail->RegisterComponent();
}

UAMEBladeTrailComponent* UAMEBladeTrailComponent::Find(const USkeletalMeshComponent& Mesh)
{
    auto* Trail = Mesh.GetOwner() ? Mesh.GetOwner()->FindComponentByClass<UAMEBladeTrailComponent>() : nullptr;
    return Trail && Trail->Source == &Mesh ? Trail : nullptr;
}

void UAMEBladeTrailComponent::Follow(const UAnimMontage* Montage)
{
    if (Montage == Strike) return;
    Strike = Montage;
    bLive = false;
    for (FRibbon& Ribbon : Ribbons) Ribbon.bFollowed = false;
    const UAMEBladeTraceComponent* Wielder = Blade.Get();
    const USkeletalMeshComponent* Mesh = Source.Get();
    const UAMEBladeMoveset* Moveset = Wielder ? Wielder->Moveset.Get() : nullptr;
    const UAMEWeaponContact* Weapon = Moveset ? Moveset->WeaponContact.Get() : nullptr;
    if (!Mesh || !Weapon || !Weapon->TrailMaterial || !Moveset->IsAttackMontage(Montage)) return;
    const bool bHeavy = Montage == Moveset->MovingHeavyMontage
        || Moveset->HeavyChain.ContainsByPredicate([Montage](const FAMEBladeMove& Each) { return Each.Clip == Montage; });
    SetMaterial(0, Weapon->TrailMaterial);
    for (const FAMEBlade& Each : Wielder->GetBlades(Montage))
    {
        if (Mesh->DoesSocketExist(Each.Start) && Mesh->DoesSocketExist(Each.End))
        {
            Ribbons.Add({ Each.Start, Each.End, bHeavy ? Weapon->HeavyTrailSeconds : Weapon->LightTrailSeconds,
                bHeavy ? Weapon->HeavyTrailOpacity : Weapon->LightTrailOpacity, true });
        }
    }
}

void UAMEBladeTrailComponent::Begin(const USkeletalMeshComponent& Mesh)
{
    UAMEBladeTrailComponent* Trail = Find(Mesh);
    if (!Trail) return;
    const UAnimInstance* Anim = Mesh.GetAnimInstance();
    Trail->Follow(Anim ? Anim->GetCurrentActiveMontage() : nullptr);
    Trail->bLive = true;
    for (FRibbon& Ribbon : Trail->Ribbons)
    {
        if (!Ribbon.bFollowed) continue;
        for (FSample& Sample : Ribbon.Samples) Sample.bLit |= Trail->Clock - Sample.Time <= LeadSeconds;
    }
}

void UAMEBladeTrailComponent::End(const USkeletalMeshComponent& Mesh)
{
    if (UAMEBladeTrailComponent* Trail = Find(Mesh)) Trail->bLive = false;
}

void UAMEBladeTrailComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(DeltaTime, TickType, Tick);
    const USkeletalMeshComponent* Mesh = Source.Get();
    if (!Mesh) return;
    const UAnimInstance* Anim = Mesh->GetAnimInstance();
    Follow(Anim ? Anim->GetCurrentActiveMontage() : nullptr);
    const double Step = DeltaTime * Mesh->GlobalAnimRateScale;
    Clock += Step;
    for (int32 Index = Ribbons.Num() - 1; Index >= 0; --Index)
    {
        FRibbon& Ribbon = Ribbons[Index];
        if (Ribbon.bFollowed && Step > 0.)
        {
            FSample Sample{ Mesh->GetSocketLocation(Ribbon.Start), Mesh->GetSocketLocation(Ribbon.End), Clock, 0.f, bLive };
            if (!Ribbon.Samples.IsEmpty())
            {
                const float Speed = float(FVector::Dist(Sample.Tip, Ribbon.Samples.Last().Tip) / Step);
                Sample.Weight = FMath::GetMappedRangeValueClamped(FVector2f(SlowSpeed, FullSpeed), FVector2f(0.f, 1.f), Speed);
            }
            Ribbon.Samples.Add(Sample);
        }
        // The oldest sample stays until the one after it has faded too, so the tail shortens without a pop.
        while (Ribbon.Samples.Num() > 1 && Clock - Ribbon.Samples[1].Time >= Ribbon.Seconds) Ribbon.Samples.RemoveAt(0);
        if (!Ribbon.bFollowed && (Ribbon.Samples.Num() < 2 || Clock - Ribbon.Samples.Last().Time >= Ribbon.Seconds))
            Ribbons.RemoveAt(Index);
    }
    Draw();
}

void UAMEBladeTrailComponent::Draw()
{
    const float Scale = FMath::Clamp(TrailScale.GetValueOnGameThread(), 0.f, 2.f);
    TArray<FVector> Vertices;
    TArray<int32> Triangles;
    TArray<FVector2D> UVs;
    TArray<FLinearColor> Colors;
    FVector Origin = FVector::ZeroVector;
    for (const FRibbon& Ribbon : Ribbons)
    {
        const TArray<FSample>& Samples = Ribbon.Samples;
        const auto Add = [&](const FVector& Base, const FVector& Tip, double Time, float Solid, bool bJoin)
        {
            const float Age = float(FMath::Clamp((Clock - Time) / Ribbon.Seconds, 0., 1.));
            const float Alpha = FMath::Min(Ribbon.Opacity * Scale * Solid * FMath::Square(1.f - Age), 1.f);
            const int32 First = Vertices.Num();
            Vertices.Append({ Base - Origin, Tip - Origin });
            UVs.Append({ FVector2D(Age, 0.), FVector2D(Age, 1.) });
            Colors.Append({ FLinearColor(1.f, 1.f, 1.f, Alpha), FLinearColor(1.f, 1.f, 1.f, Alpha) });
            if (bJoin) Triangles.Append({ First - 2, First - 1, First, First, First - 1, First + 1 });
        };
        bool bJoined = false;
        for (int32 Index = 1; Index < Samples.Num(); ++Index)
        {
            const FSample& B = Samples[Index - 1];
            const FSample& C = Samples[Index];
            // A stretch that is lit at one end fades in from the other, which is how a ribbon starts.
            if (Scale <= 0.f || (!B.bLit && !C.bLit))
            {
                bJoined = false;
                continue;
            }
            const float SolidB = B.bLit ? B.Weight : 0.f;
            const float SolidC = C.bLit ? C.Weight : 0.f;
            if (Vertices.IsEmpty()) Origin = B.Base;
            if (!bJoined) Add(B.Base, B.Tip, B.Time, SolidB, false);
            bJoined = true;
            const FSample& A = Samples[FMath::Max(Index - 2, 0)];
            const FSample& D = Samples[FMath::Min(Index + 1, Samples.Num() - 1)];
            const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(B.Tip, C.Tip) / StepLength), 1, MaxSteps);
            for (int32 Part = 1; Part <= Steps; ++Part)
            {
                const float T = float(Part) / Steps;
                Add(Spline(A.Base, B.Base, C.Base, D.Base, T), Spline(A.Tip, B.Tip, C.Tip, D.Tip, T),
                    FMath::Lerp(B.Time, C.Time, T), FMath::Lerp(SolidB, SolidC, T), true);
            }
        }
    }
    if (Vertices.IsEmpty())
    {
        if (bDrawn) ClearMeshSection(0);
        bDrawn = false;
        return;
    }
    bDrawn = true;
    SetWorldLocation(Origin);
    CreateMeshSection_LinearColor(0, Vertices, Triangles, {}, UVs, Colors, {}, false);
}
