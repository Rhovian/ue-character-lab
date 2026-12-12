#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "AMEBladeTrailComponent.generated.h"

class UAMEBladeTraceComponent;
class UAnimMontage;
class USkeletalMeshComponent;

// The ribbons a character's blades leave through a strike, drawn on each machine from the pose it plays there. It
// follows the blades through every attack clip, so a ribbon can start a little before its live window opens. A
// ribbon ages on the body's animation clock, so a hit-stop holds the arc in the air with the blade.
UCLASS()
class UAMEBladeTrailComponent : public UProceduralMeshComponent
{
    GENERATED_BODY()

public:
    UAMEBladeTrailComponent(const FObjectInitializer& ObjectInitializer);

    // How long before its live window opens a strike's ribbon and swing sound start, on the animation clock.
    static constexpr double LeadSeconds = .1;

    // Gives a blade wielder its trail.
    static void Attach(const UAMEBladeTraceComponent& Wielder, USkeletalMeshComponent& Mesh);
    // A blade strike's live window opening on this mesh. The ribbons show from LeadSeconds before it.
    static void Begin(const USkeletalMeshComponent& Mesh);
    // The window closing. The ribbons stop growing and what is drawn fades out.
    static void End(const USkeletalMeshComponent& Mesh);

protected:
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;

private:
    // Both ends of a blade at one time on the animation clock, how much its speed lets it show, and whether it is
    // part of a drawn ribbon.
    struct FSample
    {
        FVector Base;
        FVector Tip;
        double Time;
        float Weight;
        bool bLit;
    };
    // One blade through one attack clip. A part lasts Seconds and starts at Opacity.
    struct FRibbon
    {
        FName Start;
        FName End;
        float Seconds;
        float Opacity;
        bool bFollowed;
        TArray<FSample> Samples;
    };
    TArray<FRibbon> Ribbons;
    TWeakObjectPtr<const UAMEBladeTraceComponent> Blade;
    TWeakObjectPtr<const USkeletalMeshComponent> Source;
    TWeakObjectPtr<const UAnimMontage> Strike;
    double Clock = 0.;
    bool bLive = false;
    bool bDrawn = false;

    static UAMEBladeTrailComponent* Find(const USkeletalMeshComponent& Mesh);
    // Starts following the blades through this clip when it is one of the moveset's attacks, and lets go of the
    // clip before it.
    void Follow(const UAnimMontage* Montage);
    void Draw();
};
