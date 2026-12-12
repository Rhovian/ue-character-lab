#include "AMEMeleeComponent.h"

#include "AMEAbilitySystemComponent.h"
#include "AMEBladeMoveset.h"
#include "AMEBladeTraceComponent.h"
#include "AMECombatSettings.h"
#include "AMEGameplayLibrary.h"
#include "AMEGameplayTags.h"
#include "AMEImpactHitstopComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY(LogAMECombat);

const FName UAMEMeleeComponent::KnockbackSourceName(TEXT("AMEMeleeKnockback"));

namespace
{
    bool HasOtherRootMotion(const UCharacterMovementComponent& Movement)
    {
        const auto IsOther = [](const TSharedPtr<FRootMotionSource>& Source)
        {
            // The reaction hold yields to knockback by priority.
            return Source && Source->InstanceName != UAMEMeleeComponent::KnockbackSourceName
                && !Source->InstanceName.IsEqual(UAMEMeleeComponent::ReactionHoldName, ENameCase::IgnoreCase, false)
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
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(AMEMeleeKnockback), false, &Target);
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
        Shove->InstanceName = UAMEMeleeComponent::KnockbackSourceName;
        Shove->Duration = Duration;
        Shove->Priority = 1;
        Shove->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        Shove->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
        Shove->FinishVelocityParams.ClampVelocity = 0.f;
        Movement->ApplyRootMotionSource(Shove);
    }
}

UAMEMeleeComponent::UAMEMeleeComponent()
{
    // Ticks only while a guard phase is showing.
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    SetIsReplicatedByDefault(true);
}

void UAMEMeleeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(UAMEMeleeComponent, GuardPresentation);
    DOREPLIFETIME(UAMEMeleeComponent, HitReaction);
}

UAMEMeleeComponent* UAMEMeleeComponent::Find(const AActor* Actor)
{
    return Actor ? Actor->FindComponentByClass<UAMEMeleeComponent>() : nullptr;
}

void UAMEMeleeComponent::BeginPlay()
{
    Super::BeginPlay();
    // Surface a missing or misnamed rules asset at spawn, not at the first contact.
    UAMECombatSettings::GetContactRules();
    if (auto* Character = Cast<ACharacter>(GetOwner()))
        Character->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
    if (GetOwner()->HasAuthority())
    {
        if (auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner()))
            ASC->OnDefeated.AddDynamic(this, &ThisClass::OwnerDefeated);
        if (auto* Pawn = Cast<APawn>(GetOwner()))
            Pawn->ReceiveControllerChangedDelegate.AddDynamic(this, &ThisClass::ControllerChanged);
    }
    // A reaction can replicate before the mesh is ready to show it.
    if (IsReacting() && !bReactionShown) OnRep_HitReaction();
}

void UAMEMeleeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    OnPresentationChanged.Clear();
    if (GetOwner()->HasAuthority())
    {
        if (auto* ASC = UAMEAbilitySystemComponent::Find(GetOwner()))
            ASC->OnDefeated.RemoveDynamic(this, &ThisClass::OwnerDefeated);
        if (auto* Pawn = Cast<APawn>(GetOwner()))
            Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::ControllerChanged);
    }
    ResetCombatState();
    Super::EndPlay(Reason);
}

void UAMEMeleeComponent::OwnerDefeated(AActor* Avatar)
{
    ResetCombatState();
}

void UAMEMeleeComponent::ControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
    if (OldController != NewController) ResetCombatState();
}

void UAMEMeleeComponent::ResetCombatState()
{
    EndHitReaction();
    if (!GetOwner()->HasAuthority()) return;
    CancelGuard();
    ClearOpening();
}

bool UAMEMeleeComponent::Strike(const FAMEMeleeStrike& Strike)
{
    AActor* Attacker = GetOwner();
    AActor* Defender = Strike.Hit.GetActor();
    auto* Source = UAMEAbilitySystemComponent::Find(Attacker);
    auto* Target = UAMEAbilitySystemComponent::Find(Defender);
    if (UAMEGameplayLibrary::GetDamageAmount(Source, Target, Strike.Damage, false, Strike.BlockChipFraction) <= 0.f)
        return false;

    FAMEMeleeContact Contact;
    Contact.bHeavy = Strike.bHeavy;
    Contact.Attacker = Attacker;
    Contact.Defender = Defender;
    Contact.Response = Strike.Response;
    // Capture direction and facing before any reaction can turn the defender.
    Contact.ContactYaw = Defender->GetActorRotation().Yaw;
    const FVector Offset = Defender->GetActorLocation() - Attacker->GetActorLocation();
    if (!Offset.ContainsNaN()) Contact.Travel = Offset.GetSafeNormal2D();
    if (Contact.Travel.IsNearlyZero()) Contact.Travel = FRotator(0., Attacker->GetActorRotation().Yaw, 0.).Vector();
    const FVector LocalTravel = FRotator(0., Contact.ContactYaw, 0.).UnrotateVector(Contact.Travel);
    if (FMath::Abs(LocalTravel.Y) > FMath::Abs(LocalTravel.X))
        Contact.Recoil = LocalTravel.Y > 0. ? EAMEMeleeRecoil::Right : EAMEMeleeRecoil::Left;
    else
        Contact.Recoil = LocalTravel.X > 0. ? EAMEMeleeRecoil::Forward : EAMEMeleeRecoil::Backward;

    float ChipFraction = Strike.BlockChipFraction;
    auto* Guarding = Find(Defender);
    if (Guarding)
    {
        Guarding->FinishReactionIfDue();
        Contact.Outcome = Guarding->ResolveGuard(*Source, Strike.bHeavy, ChipFraction);
    }
    else if (Target->HasMatchingGameplayTag(AMETags::Blocking))
        Contact.Outcome = EAMEContactOutcome::Blocked;

    const bool bClean = Contact.Outcome == EAMEContactOutcome::Clean;
    const bool bDeflected = Contact.Outcome == EAMEContactOutcome::Deflected;
    if (!bDeflected && !UAMEGameplayLibrary::ApplyResolvedHit(Source, Target, Strike.Hit, Strike.Damage, Strike.bHeavy,
        !bClean, ChipFraction))
        return false;

    // The defender's reaction or guard phase starts first, so its swing has ended before knockback is considered.
    if (Guarding && IsValid(Defender)) Guarding->Struck(Contact);
    PlayContact(Contact, Strike);
    // A deflected attacker recoils where it stands.
    if (bDeflected)
        BeginReaction(Reactions ? Reactions->Deflected.Get() : nullptr, true, true, false,
            Attacker->GetActorRotation().Yaw, nullptr, FAMEResolvedContact::Resolve(
                Strike.Weapon ? Strike.Weapon : WeaponContact.Get(), Contact.Outcome, Contact.bHeavy).GetStall());
    OnStrikeResolved.Broadcast(Contact);
    return !bDeflected;
}

namespace
{
    // The point on a character's visible body nearest a blade, measured against the collision bodies of every
    // visible skeletal mesh on it and on the actors attached to it: each body's capsules and spheres at its bone's
    // pose, and a box as a capsule along its longest side. Nothing here needs the meshes to collide.
    bool FindBodyPoint(const AActor& Target, const FVector& BladeStart, const FVector& BladeEnd, FVector& OutOnBlade,
        FVector& OutPoint)
    {
        TArray<AActor*> Actors{ const_cast<AActor*>(&Target) };
        Target.GetAttachedActors(Actors, false, true);
        double Nearest = TNumericLimits<double>::Max();
        const auto Measure = [&](const FVector& A, const FVector& B, double Radius)
        {
            FVector OnBlade, OnAxis;
            FMath::SegmentDistToSegmentSafe(BladeStart, BladeEnd, A, B, OnBlade, OnAxis);
            const FVector Out = OnBlade - OnAxis;
            const double Gap = Out.Size() - Radius;
            if (Gap >= Nearest) return;
            Nearest = Gap;
            OutOnBlade = OnBlade;
            // A blade through the middle of a body leaves no way out of it: its surface faces the blade's base.
            const FVector Way = Out.IsNearlyZero(1.) ? (BladeStart - OnAxis).GetSafeNormal() : Out.GetSafeNormal();
            OutPoint = OnAxis + Way * Radius;
        };
        for (const AActor* Actor : Actors)
        {
            TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
            for (const USkeletalMeshComponent* Mesh : Meshes)
            {
                const UPhysicsAsset* Bodies = Mesh->IsVisible() ? Mesh->GetPhysicsAsset() : nullptr;
                if (!Bodies) continue;
                for (const USkeletalBodySetup* Body : Bodies->SkeletalBodySetups)
                {
                    if (!Body || Mesh->GetBoneIndex(Body->BoneName) == INDEX_NONE) continue;
                    const FTransform Bone = Mesh->GetSocketTransform(Body->BoneName);
                    const double Scale = Bone.GetScale3D().GetAbsMax();
                    for (const FKSphylElem& Each : Body->AggGeom.SphylElems)
                    {
                        const FVector Half = Each.Rotation.RotateVector(FVector::UpVector) * (.5 * Each.Length);
                        Measure(Bone.TransformPosition(Each.Center - Half), Bone.TransformPosition(Each.Center + Half),
                            Each.Radius * Scale);
                    }
                    for (const FKSphereElem& Each : Body->AggGeom.SphereElems)
                    {
                        const FVector Center = Bone.TransformPosition(Each.Center);
                        Measure(Center, Center, Each.Radius * Scale);
                    }
                    for (const FKBoxElem& Each : Body->AggGeom.BoxElems)
                    {
                        FVector Sides(Each.X, Each.Y, Each.Z);
                        const int32 Long = Sides.X >= Sides.Y ? (Sides.X >= Sides.Z ? 0 : 2) : (Sides.Y >= Sides.Z ? 1 : 2);
                        const double Length = Sides[Long];
                        Sides[Long] = 0.;
                        const double Radius = .25 * (Sides.X + Sides.Y + Sides.Z);
                        FVector Axis = FVector::ZeroVector;
                        Axis[Long] = FMath::Max(.5 * Length - Radius, 0.);
                        const FVector Half = Each.Rotation.RotateVector(Axis);
                        Measure(Bone.TransformPosition(Each.Center - Half), Bone.TransformPosition(Each.Center + Half),
                            Radius * Scale);
                    }
                }
            }
        }
        return Nearest < TNumericLimits<double>::Max();
    }
}

FVector UAMEMeleeComponent::FindContactPoint(const FAMEMeleeContact& Contact, const FHitResult& Hit, FVector& OutNormal)
{
    const auto* Target = Cast<ACharacter>(Contact.Defender);
    // A blade sweep runs from the blade's base to its tip. Anything else keeps the point it reported.
    if (!Target || Hit.TraceStart.ContainsNaN() || Hit.TraceEnd.ContainsNaN() || Hit.TraceStart.Equals(Hit.TraceEnd, 1.))
        return Hit.ImpactPoint;
    FVector OnBlade = Hit.ImpactPoint;
    FVector Point = Hit.ImpactPoint;
    double Nearest = TNumericLimits<double>::Max();
    const auto* Guard = Target->FindComponentByClass<UAMEBladeTraceComponent>();
    const USkeletalMeshComponent* Mesh = Target->GetMesh();
    if (Contact.Outcome != EAMEContactOutcome::Clean && Guard && Guard->Moveset && Mesh)
    {
        for (const FAMEBlade& Blade : Guard->Moveset->Blades)
        {
            if (!Mesh->DoesSocketExist(Blade.Start) || !Mesh->DoesSocketExist(Blade.End)) continue;
            FVector OnStrike, OnGuard;
            FMath::SegmentDistToSegmentSafe(Hit.TraceStart, Hit.TraceEnd, Mesh->GetSocketLocation(Blade.Start),
                Mesh->GetSocketLocation(Blade.End), OnStrike, OnGuard);
            if (const double Gap = FVector::DistSquared(OnStrike, OnGuard); Gap < Nearest)
            {
                Nearest = Gap;
                OnBlade = OnStrike;
                Point = OnGuard;
            }
        }
    }
    if (Nearest == TNumericLimits<double>::Max() && FindBodyPoint(*Target, Hit.TraceStart, Hit.TraceEnd, OnBlade, Point))
    {
        // What a struck body throws off goes back along the weapon toward its wielder, not at the nearest part
        // of a blade that may still be above it.
        Nearest = 0.;
        OnBlade = Hit.TraceStart;
    }
    if (Nearest == TNumericLimits<double>::Max())
    {
        // Without a visible body to measure, it is a column up the middle of the capsule, a share of its radius
        // thick.
        constexpr float BodyShare = .4f;
        const auto* Capsule = Target->GetCapsuleComponent();
        const FVector Half(0., 0., Capsule->GetScaledCapsuleHalfHeight() - Capsule->GetScaledCapsuleRadius());
        FVector OnAxis;
        FMath::SegmentDistToSegmentSafe(Hit.TraceStart, Hit.TraceEnd, Target->GetActorLocation() - Half,
            Target->GetActorLocation() + Half, OnBlade, OnAxis);
        Point = OnAxis + (OnBlade - OnAxis).GetClampedToMaxSize(BodyShare * Capsule->GetScaledCapsuleRadius());
    }
    if (const FVector Out = (OnBlade - Point).GetSafeNormal(); !Out.IsNearlyZero()) OutNormal = Out;
    return Point;
}

void UAMEMeleeComponent::PlayContact(const FAMEMeleeContact& Contact, const FAMEMeleeStrike& Strike)
{
    UAMEWeaponContact* Weapon = Strike.Weapon ? Strike.Weapon : WeaponContact.Get();
    const AActor* Attacker = GetOwner();
    FVector Normal = Strike.Hit.ImpactNormal.ContainsNaN() ? FVector::ZeroVector : Strike.Hit.ImpactNormal.GetSafeNormal();
    if (Normal.IsNearlyZero()) Normal = -Attacker->GetActorForwardVector();
    const FVector Point = FindContactPoint(Contact, Strike.Hit, Normal);
    if (!Point.ContainsNaN())
        MulticastContact(Weapon, Contact.Outcome, Contact.bHeavy, Point, Normal, Contact.Defender, ++FeedbackSerial);

    auto* Target = Cast<ACharacter>(Contact.Defender);
    if (!IsValid(Target)) return;
    const FAMEResolvedContact Row = FAMEResolvedContact::Resolve(Weapon, Contact.Outcome, Contact.bHeavy);
    // GAS application succeeds at the practice health floor, where raw health delta can be zero.
    const float Hitstop = Row.HitstopSeconds;
    const auto* Override = Strike.Response ? &Strike.Response->Knockback : nullptr;
    const float Knockback = Override ? Row.KnockbackScale * FMath::Clamp(Override->DistanceCm, 0.f, 800.f)
        : FMath::Clamp(Row.KnockbackDistance, 0.f, 60.f);
    if (Hitstop > 0.f) MulticastHitstop(Target, Hitstop, Row.SlowDelay, Row.SlowSeconds, Row.SlowRate);
    // A shove waits out the freeze. It replaces only this source and any queued shove on the same character.
    const auto Shove = [this, Hitstop](ACharacter* Who, const FVector& Direction, float Distance, float Duration,
        const FAMEKnockbackProfile* Authored)
    {
        Who->GetCharacterMovement()->RemoveRootMotionSource(UAMEMeleeComponent::KnockbackSourceName);
        auto& Timers = GetWorld()->GetTimerManager();
        if (auto* Impact = Who->FindComponentByClass<UAMEImpactHitstopComponent>())
            Timers.ClearTimer(Impact->KnockbackTimer);
        if (Distance <= 0.f) return;
        const TWeakObjectPtr<UCurveFloat> Curve = Authored ? Authored->TravelCurve.Get() : nullptr;
        const auto Apply = [Who, Direction, Distance, Duration, Curve, bAuthored = Authored != nullptr]
        {
            ApplyGroundedKnockback(*Who, Direction, Distance, Duration, bAuthored, Curve.Get());
        };
        if (Hitstop > 0.f)
        {
            auto& Impact = UAMEImpactHitstopComponent::GetOrCreate(*Who);
            Timers.SetTimer(Impact.KnockbackTimer, FTimerDelegate::CreateWeakLambda(Who, Apply), Hitstop, false);
        }
        else Apply();
    };
    if (Knockback > 0.f || Row.SeparationDistance <= 0.f)
        Shove(Target, Contact.Travel, Knockback, Override ? FMath::Clamp(Override->DurationSeconds, .05f, 3.f) : .12f,
            Override);
    else
        Shove(Target, Contact.Travel, Row.SeparationDistance, .12f, nullptr);
    auto* Striker = Cast<ACharacter>(GetOwner());
    if (Striker && Row.SeparationDistance > 0.f) Shove(Striker, -Contact.Travel, Row.SeparationDistance, .12f, nullptr);
}
