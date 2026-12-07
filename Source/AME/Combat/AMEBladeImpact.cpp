#include "AMEBladeTraceComponent.h"

#include "AMEImpactHitstopComponent.h"
#include "../Core/AMEAbilitySystemComponent.h"
#include "../Core/AMEGameplayLibrary.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "TimerManager.h"

namespace
{
    const FName DaggerKnockbackName(TEXT("AMEDaggerKnockback"));

    bool HasOtherRootMotion(const UCharacterMovementComponent& Movement)
    {
        const auto IsOther = [](const TSharedPtr<FRootMotionSource>& Source)
        {
            return Source && Source->InstanceName != DaggerKnockbackName
                && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::MarkedForRemoval)
                && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished);
        };
        return Movement.CurrentRootMotion.RootMotionSources.ContainsByPredicate(IsOther)
            || Movement.CurrentRootMotion.PendingAddRootMotionSources.ContainsByPredicate(IsOther);
    }

    float BoundAuthoredTravel(ACharacter& Target, const FVector& Direction, float Distance)
    {
        const FVector Start = Target.GetActorLocation();
        const auto* Capsule = Target.GetCapsuleComponent();
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(AMEDaggerKnockback), false, &Target);
        const FCollisionResponseParams Response(Capsule->GetCollisionResponseToChannels());
        FHitResult Wall;
        if (Target.GetWorld()->SweepSingleByChannel(Wall, Start, Start + Direction * Distance,
            Capsule->GetComponentQuat(), Capsule->GetCollisionObjectType(), Capsule->GetCollisionShape(),
            Query, Response))
        {
            Distance = FMath::Max(0.f, static_cast<float>(Wall.Distance) - .5f);
        }

        // Probe along the bounded segment so a distant walkable endpoint cannot hide an intervening ledge.
        const int32 Steps = FMath::Max(1, FMath::CeilToInt(Distance / 20.f));
        float SafeDistance = 0.f;
        for (int32 Step = 1; Step <= Steps; ++Step)
        {
            const float Sample = Distance * Step / Steps;
            FFindFloorResult Floor;
            Target.GetCharacterMovement()->FindFloor(Start + Direction * Sample, Floor, false);
            if (!Floor.IsWalkableFloor()) break;
            SafeDistance = Sample;
        }
        return SafeDistance;
    }

    float GetTravelPeak(const UCurveFloat& Curve)
    {
        float FirstTime, LastTime;
        Curve.GetTimeRange(FirstTime, LastTime);
        float Minimum, Peak;
        Curve.GetValueRange(Minimum, Peak);
        if (!FMath::IsNearlyZero(FirstTime) || !FMath::IsNearlyEqual(LastTime, 1.f)
            || !FMath::IsNearlyZero(Curve.GetFloatValue(0.f)) || !(Minimum >= 0.f && Peak > 0.f && Peak <= 1.f)
            || !FMath::IsNearlyEqual(Curve.GetFloatValue(1.01f), Curve.GetFloatValue(1.f)))
            return 0.f;
        return Peak;
    }

    void ApplyGroundedKnockback(ACharacter& Target, const FVector& Direction, float Distance,
        float Duration, bool bAuthored, UCurveFloat* Curve)
    {
        auto* Movement = Target.GetCharacterMovement();
        const auto* ASC = UAMEAbilitySystemComponent::Find(&Target);
        if (!ASC || ASC->IsDefeated() || !Movement->IsMovingOnGround() || HasOtherRootMotion(*Movement)
            || Target.IsPlayingRootMotion())
            return;

        TSharedPtr<FRootMotionSource> Shove;
        if (bAuthored)
        {
            const float CurvePeak = Curve ? GetTravelPeak(*Curve) : 0.f;
            UE_CLOG(Curve && CurvePeak <= 0.f, LogAMECombat, Warning,
                TEXT("Knockback curve %s is outside the normalized travel contract; using linear travel"),
                *GetNameSafe(Curve));
            const float Peak = CurvePeak > 0.f ? CurvePeak : 1.f;
            Distance = BoundAuthoredTravel(Target, Direction, Distance * Peak) / Peak;
            if (Distance <= 0.f) return;

            // UE 5.8 MoveToDynamicForce uses TimeMappingCurve as travel progress and sweeps via CMC.
            auto Travel = MakeShared<FRootMotionSource_MoveToDynamicForce>();
            Travel->StartLocation = Target.GetActorLocation();
            Travel->InitialTargetLocation = Travel->TargetLocation = Travel->StartLocation + Direction * Distance;
            Travel->TimeMappingCurve = CurvePeak > 0.f ? Curve : nullptr;
            Travel->bRestrictSpeedToExpected = true;
            Shove = Travel;
        }
        else
        {
            FFindFloorResult Floor;
            Movement->FindFloor(Target.GetActorLocation() + Direction * Distance, Floor, false);
            if (!Floor.IsWalkableFloor()) return;

            auto Force = MakeShared<FRootMotionSource_ConstantForce>();
            Force->Force = Direction * (Distance / Duration);
            Shove = Force;
        }
        Shove->InstanceName = DaggerKnockbackName;
        Shove->Duration = Duration;
        Shove->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        Shove->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
        Shove->FinishVelocityParams.ClampVelocity = 0.f;
        Movement->ApplyRootMotionSource(Shove);
    }
}

bool UAMEBladeTraceComponent::ApplyDaggerHit(const FHitResult& Hit)
{
    const auto* Response = Move.ImpactResponse.Get();
    const UObject* SourceMove = Response;
    if (!SourceMove && !bHeavySwing) SourceMove = Move.Montage.Get();
    FVector Direction;
    if (!UAMEGameplayLibrary::ApplyMoveDamage(SourceASC, Hit, Move.Damage, bHeavySwing,
        Move.BlockChipFraction, SourceMove, Direction))
        return false;

    auto* Attacker = Cast<ACharacter>(GetOwner());
    auto* Target = Cast<ACharacter>(Hit.GetActor());
    if (Direction.IsNearlyZero() || !Moveset || !Attacker || !Attacker->IsPlayerControlled() || !IsValid(Target))
        return true;

    FVector ImpactNormal = Hit.ImpactNormal.ContainsNaN() ? FVector::ZeroVector : Hit.ImpactNormal.GetSafeNormal();
    if (ImpactNormal.IsNearlyZero()) ImpactNormal = -Attacker->GetActorForwardVector();
    EmitDaggerFeedback(
        bHeavySwing ? EAMEDaggerCue::HeavyImpact : EAMEDaggerCue::LightImpact, Hit.ImpactPoint, ImpactNormal);
    // GAS application succeeds at the practice health floor, where raw health delta can be zero.
    const float Hitstop = FMath::Clamp(
        bHeavySwing ? Moveset->HeavyHitstopSeconds : Moveset->LightHitstopSeconds, 0.f, .12f);
    const auto* Override = Response ? &Response->Knockback : Moveset->KnockbackOverrides.Find(Move.Montage);
    const float Knockback = Override ? FMath::Clamp(Override->DistanceCm, 0.f, 800.f) : FMath::Clamp(
        bHeavySwing ? Moveset->HeavyKnockbackDistance : Moveset->LightKnockbackDistance, 0.f, 60.f);
    // Replace only this package's source and any queued shove on the same target.
    Target->GetCharacterMovement()->RemoveRootMotionSource(DaggerKnockbackName);
    auto& Timers = GetWorld()->GetTimerManager();
    if (auto* Impact = Target->FindComponentByClass<UAMEImpactHitstopComponent>())
        Timers.ClearTimer(Impact->KnockbackTimer);
    if (Hitstop > 0.f) MulticastDaggerHitstop(Target, Hitstop);
    if (Knockback > 0.f)
    {
        const float Duration = Override ? FMath::Clamp(Override->DurationSeconds, .05f, 3.f) : .12f;
        const TWeakObjectPtr<UCurveFloat> Curve = Override ? Override->TravelCurve.Get() : nullptr;
        const bool bAuthored = Override != nullptr;
        const auto Apply = [Target, Direction, Knockback, Duration, Curve, bAuthored]
        {
            ApplyGroundedKnockback(*Target, Direction, Knockback, Duration, bAuthored, Curve.Get());
        };
        if (Hitstop > 0.f)
        {
            auto& Impact = UAMEImpactHitstopComponent::GetOrCreate(*Target);
            Timers.SetTimer(Impact.KnockbackTimer, FTimerDelegate::CreateWeakLambda(Target, Apply), Hitstop, false);
        }
        else Apply();
    }
    return true;
}

void UAMEBladeTraceComponent::MulticastDaggerHitstop_Implementation(ACharacter* Target, float Seconds)
{
    if (auto* Attacker = Cast<ACharacter>(GetOwner())) UAMEImpactHitstopComponent::Pause(*Attacker, Seconds);
    if (IsValid(Target)) UAMEImpactHitstopComponent::Pause(*Target, Seconds);
}

UAMEImpactHitstopComponent& UAMEImpactHitstopComponent::GetOrCreate(ACharacter& Character)
{
    auto* Hitstop = Character.FindComponentByClass<UAMEImpactHitstopComponent>();
    if (!Hitstop)
    {
        Hitstop = NewObject<UAMEImpactHitstopComponent>(&Character, NAME_None, RF_Transient);
        Hitstop->RegisterComponent();
    }
    return *Hitstop;
}

void UAMEImpactHitstopComponent::Pause(ACharacter& Character, float Seconds)
{
    auto* Hitstop = &GetOrCreate(Character);
    auto& Timers = Character.GetWorld()->GetTimerManager();
    auto* Mesh = Character.GetMesh();
    if (!Hitstop->PausedMesh.IsValid())
    {
        Hitstop->PausedMesh = Mesh;
        Hitstop->PreviousRate = Mesh->GlobalAnimRateScale;
        // UE 5.8 USkeletalMeshComponent::TickAnimInstances scales pose clocks, including montage root-motion time.
        Mesh->GlobalAnimRateScale = 0.f;
    }
    const float Remaining = Timers.GetTimerRemaining(Hitstop->ResumeTimer);
    Timers.SetTimer(Hitstop->ResumeTimer, Hitstop, &ThisClass::Resume, FMath::Max(Seconds, Remaining), false);
}

void UAMEImpactHitstopComponent::Resume()
{
    if (auto* Mesh = PausedMesh.Get(); Mesh && Mesh->GlobalAnimRateScale == 0.f)
        Mesh->GlobalAnimRateScale = PreviousRate;
    PausedMesh.Reset();
}

void UAMEImpactHitstopComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(ResumeTimer);
        GetWorld()->GetTimerManager().ClearTimer(KnockbackTimer);
    }
    Resume();
    Super::EndPlay(Reason);
}
