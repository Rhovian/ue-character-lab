#include "AMEMeleeComponent.h"

#include "AMECombatSettings.h"
#include "AMEContactShake.h"
#include "AMEImpactHitstopComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

namespace
{
    constexpr float ShakeSeconds = .14f;
    constexpr float PunchSeconds = .3f;
    constexpr float EffectSeconds = 2.5f;
    constexpr float SwingVolume = .4f;
    TAutoConsoleVariable<float> CameraShakeScale(TEXT("ame.Contact.CameraShakeScale"), 1.f,
        TEXT("Scale local melee contact camera shake. 0 disables it."));
    TAutoConsoleVariable<float> VFXScale(TEXT("ame.Contact.VFXScale"), 1.f,
        TEXT("Scale local melee contact effects. 0 disables them."));
    TAutoConsoleVariable<float> ForceFeedbackScale(TEXT("ame.Contact.ForceFeedbackScale"), 1.f,
        TEXT("Scale local melee contact rumble. 0 disables new pulses."));
    TAutoConsoleVariable<float> HitstopScale(TEXT("ame.Contact.HitstopScale"), 1.f,
        TEXT("Scale melee contact freezes and slow stretches. 0 disables them."));
    TAutoConsoleVariable<float> SoundScale(TEXT("ame.Contact.SoundScale"), 1.f,
        TEXT("Scale local melee swing and contact sounds. 0 disables them."));

    void PlaySound(const UObject* Context, USoundBase* Sound, const FVector& Location, float Volume)
    {
        Volume *= FMath::Clamp(SoundScale.GetValueOnGameThread(), 0.f, 2.f);
        if (!Sound || Volume <= 0.f) return;
        const auto* Attenuation = Sound->GetAttenuationSettingsToApply();
        // SpawnSoundAtLocation uses the asset's attenuation unless an override is supplied.
        auto* Fallback = Attenuation && Attenuation->bSpatialize ? nullptr : GetMutableDefault<USoundAttenuation>();
        UGameplayStatics::SpawnSoundAtLocation(Context, Sound, Location, FRotator::ZeroRotator, Volume, 1.f, 0.f, Fallback);
    }
}

UAMEContactRules::UAMEContactRules()
{
    Heavy.ShakeStrength = 1.2f;
    Heavy.EffectScale = 1.2f;
    Heavy.RumbleIntensity = .32f;
    Heavy.HitstopSeconds = .065f;
    Heavy.KnockbackDistance = 26.f;
}

const UAMEContactRules& UAMECombatSettings::GetContactRules()
{
    const auto* Settings = GetDefault<UAMECombatSettings>();
    const UAMEContactRules* Rules = Settings->ContactRules.LoadSynchronous();
    static bool bReported = false;
    if (!bReported)
    {
        bReported = true;
        UE_CLOG(Rules, LogAMECombat, Log, TEXT("Contact rules: %s"), *GetPathNameSafe(Rules));
        UE_CLOG(!Rules, LogAMECombat, Warning, TEXT("AME Combat settings name no loadable contact rules (%s); using code defaults"),
            *Settings->ContactRules.ToString());
    }
    return Rules ? *Rules : *GetDefault<UAMEContactRules>();
}

FAMEResolvedContact FAMEResolvedContact::Resolve(const UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome, bool bHeavy)
{
    const UAMEContactRules& Rules = Weapon && Weapon->RulesOverride
        ? *Weapon->RulesOverride : UAMECombatSettings::GetContactRules();
    const FAMEContactFeel& Feel = bHeavy ? Rules.Heavy : Rules.Light;
    FAMEResolvedContact Out;
    Out.ShakeStrength = Feel.ShakeStrength;
    Out.EffectScale = Feel.EffectScale;
    Out.RumbleIntensity = Feel.RumbleIntensity;
    Out.HitstopSeconds = Feel.HitstopSeconds;
    Out.KnockbackDistance = Feel.KnockbackDistance;
    if (const FAMEContactOutcomeScale* Scale = Rules.Outcomes.Find(Outcome))
    {
        Out.ShakeStrength *= Scale->FeedbackScale;
        Out.EffectScale *= Scale->FeedbackScale;
        Out.RumbleIntensity *= Scale->FeedbackScale;
        Out.HitstopSeconds = Scale->HitstopSeconds > 0.f ? Scale->HitstopSeconds
            : Out.HitstopSeconds * Scale->HitstopScale;
        Out.SlowDelay = FMath::Clamp(Scale->SlowDelay, 0.f, .5f);
        Out.SlowSeconds = FMath::Clamp(Scale->SlowSeconds, 0.f, .5f);
        Out.SlowRate = FMath::Clamp(Scale->SlowRate, .05f, 1.f);
        Out.SeparationDistance = FMath::Clamp(Scale->SeparationDistance, 0.f, 60.f);
        Out.CameraPunch = FMath::Clamp(Scale->CameraPunch, 0.f, 10.f);
        Out.KnockbackScale = FMath::Clamp(Scale->KnockbackScale, 0.f, 1.f);
        Out.KnockbackDistance *= Out.KnockbackScale;
    }
    const float Stop = FMath::Clamp(HitstopScale.GetValueOnGameThread(), 0.f, 1.f);
    Out.HitstopSeconds = FMath::Clamp(Out.HitstopSeconds, 0.f, .12f) * Stop;
    Out.SlowSeconds *= Stop;
    if (Weapon)
    {
        const FAMEContactSounds* Sounds = Weapon->OutcomeSounds.Find(Outcome);
        Out.Sound = Sounds ? (bHeavy ? Sounds->Heavy : Sounds->Light).Get() : nullptr;
        if (!Out.Sound) Out.Sound = (bHeavy ? Weapon->Clean.Heavy : Weapon->Clean.Light).Get();
        Out.Effects = Sounds && !Sounds->Effects.IsEmpty() ? Sounds->Effects : Weapon->ContactEffects;
    }
    return Out;
}

void UAMEMeleeComponent::EmitSwing(const FVector& Location)
{
    if (GetOwner()->HasAuthority() && WeaponContact && WeaponContact->SwingSound && !Location.ContainsNaN())
        MulticastSwing(WeaponContact, Location);
}

void UAMEMeleeComponent::MulticastSwing_Implementation(UAMEWeaponContact* Weapon, FVector_NetQuantize Location)
{
    if (Weapon && GetNetMode() != NM_DedicatedServer) PlaySound(this, Weapon->SwingSound, Location, SwingVolume);
}

void UAMEMeleeComponent::MulticastHitstop_Implementation(ACharacter* Target, float Seconds, float SlowDelay,
    float SlowSeconds, float SlowRate)
{
    for (ACharacter* Each : { Cast<ACharacter>(GetOwner()), Target })
        if (IsValid(Each)) UAMEImpactHitstopComponent::Pause(*Each, Seconds, SlowDelay, SlowSeconds, SlowRate);
}

void UAMEMeleeComponent::MulticastContact_Implementation(UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome,
    bool bHeavy, FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, AActor* Defender, uint32 EventId)
{
    if (GetNetMode() == NM_DedicatedServer) return;
    const FAMEResolvedContact Row = FAMEResolvedContact::Resolve(Weapon, Outcome, bHeavy);
    UE_LOG(LogAMECombat, Verbose,
        TEXT("AME_CONTACT World=%s Time=%.4f Attacker=%s Defender=%s Event=%u Outcome=%s Heavy=%d Freeze=%.3f Slow=%.3f"),
        *GetNameSafe(GetWorld()), GetWorld()->GetTimeSeconds(), *GetNameSafe(GetOwner()), *GetNameSafe(Defender), EventId,
        *UEnum::GetValueAsString(Outcome), bHeavy, Row.HitstopSeconds, Row.SlowSeconds);
    PlaySound(this, Row.Sound, Location, 1.f);

    const float EffectScale = FMath::Clamp(Row.EffectScale, 0.f, 2.f) * FMath::Clamp(VFXScale.GetValueOnGameThread(), 0.f, 2.f);
    // Impact effects are authored to throw along their Z axis, off the surface they strike.
    const FQuat Frame = FRotationMatrix::MakeFromZ(FVector(Normal)).ToQuat();
    for (const FAMEContactEffect& Each : Row.Effects)
    {
        if (EffectScale <= 0.f || !Each.Effect || FVector(Normal).IsNearlyZero()) continue;
        const FRotator Facing = (Frame * Each.Rotation.Quaternion()).Rotator();
        const FVector Scale(EffectScale * FMath::Clamp(Each.Size, .1f, 20.f));
        auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Each.Effect, Location, Facing, Scale);
        if (!Effect) continue;
        // UE 5.8 Niagara auto-destroys on completion. Cap the lifetime of misconfigured looping assets.
        FTimerManager& Timers = GetWorld()->GetTimerManager();
        FTimerHandle Lifetime, Emission;
        Timers.SetTimer(Lifetime, FTimerDelegate::CreateWeakLambda(Effect, [Effect] { Effect->DestroyComponent(); }),
            EffectSeconds, false);
        if (Each.Seconds > 0.f)
            Timers.SetTimer(Emission, FTimerDelegate::CreateWeakLambda(Effect, [Effect] { Effect->Deactivate(); }),
                FMath::Min(Each.Seconds, EffectSeconds), false);
    }

    // Both sides of the contact feel it, each on their own screen and controller.
    const float Strength = FMath::Clamp(Row.ShakeStrength, 0.f, 2.f)
        * FMath::Clamp(CameraShakeScale.GetValueOnGameThread(), 0.f, 2.f);
    const float Rumble = FMath::Clamp(Row.RumbleIntensity * ForceFeedbackScale.GetValueOnGameThread(), 0.f, 1.f);
    for (const AActor* Participant : { static_cast<const AActor*>(GetOwner()), static_cast<const AActor*>(Defender) })
    {
        const auto* Pawn = Cast<APawn>(Participant);
        auto* Player = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
        if (!Player || !Player->IsLocalController() || Player->GetPawn() != Pawn) continue;

        // UE 5.8 GameplayCamerasPlayerCameraManager applies standard camera modifiers to its evaluated view.
        if (Strength > 0.f && Player->PlayerCameraManager)
        {
            auto* Shake = Player->PlayerCameraManager->StartCameraShake(UAMEContactShake::StaticClass(), Strength);
            // The shake's scale applies to its field of view too. Divide it out so the punch stays in degrees.
            if (auto* Pattern = Shake ? Cast<UAMEContactShakePattern>(Shake->GetRootShakePattern()) : nullptr)
                Pattern->Punch = Row.CameraPunch / Strength;
        }
        if (Rumble > 0.f && Player->bForceFeedbackEnabled && Player->ForceFeedbackScale > 0.f)
        {
            constexpr float PulseSeconds = .065f;
            Player->PlayDynamicForceFeedback(Rumble, PulseSeconds, true, false, false, true);
        }
    }
}

UAMEContactShake::UAMEContactShake(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetRootShakePattern(CreateDefaultSubobject<UAMEContactShakePattern>(TEXT("ImpactPattern")));
}

void UAMEContactShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
    OutInfo.Duration = PunchSeconds;
}

void UAMEContactShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params,
    FCameraShakePatternUpdateResult& OutResult)
{
    State.Update(Params.DeltaTime);
    const float Progress = FMath::Clamp(State.GetElapsedTime() / ShakeSeconds, 0.f, 1.f);
    const float Kick = FMath::Sin(2.f * UE_PI * Progress) * FMath::Square(1.f - Progress);
    OutResult.Rotation = FRotator(1.1f * Kick, .25f * Kick, -.15f * Kick);
    // The view closes at once and eases back after the kick has settled.
    OutResult.FOV = -Punch * FMath::Square(1.f - FMath::Clamp(State.GetElapsedTime() / PunchSeconds, 0.f, 1.f));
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

void UAMEImpactHitstopComponent::Pause(ACharacter& Character, float Seconds, float SlowDelay, float SlowSeconds,
    float SlowRate)
{
    auto* Hitstop = &GetOrCreate(Character);
    const double Now = Character.GetWorld()->GetTimeSeconds();
    if (!Hitstop->PausedMesh.IsValid())
    {
        Hitstop->PausedMesh = Character.GetMesh();
        Hitstop->Rate = Hitstop->PreviousRate = Character.GetMesh()->GlobalAnimRateScale;
    }
    // A freeze already running is extended. Any other starts a new one.
    if (Now >= Hitstop->FreezeEnd) Hitstop->FreezeStart = Now;
    Hitstop->FreezeEnd = FMath::Max(Hitstop->FreezeEnd, Now + Seconds);
    if (SlowSeconds > 0.f)
    {
        Hitstop->SlowStart = Hitstop->FreezeEnd + SlowDelay;
        Hitstop->SlowEnd = Hitstop->SlowStart + SlowSeconds;
        Hitstop->SlowRate = SlowRate;
    }
    Hitstop->Advance();
}

void UAMEImpactHitstopComponent::Advance()
{
    // Timers land a hair late, never early. The margin keeps a boundary from being read as still ahead.
    const double Now = GetWorld()->GetTimeSeconds() + 1e-3;
    const float Scale = Now < FreezeEnd ? 0.f : Now >= SlowStart && Now < SlowEnd ? SlowRate : 1.f;
    double Next = TNumericLimits<double>::Max();
    for (const double Boundary : { FreezeEnd, SlowStart, SlowEnd })
        if (Boundary > Now) Next = FMath::Min(Next, Boundary);
    // UE 5.8 USkeletalMeshComponent::TickAnimInstances scales pose clocks, including montage root-motion time.
    // Only a rate this lease set is this lease's to change.
    if (auto* Mesh = PausedMesh.Get(); Mesh && Mesh->GlobalAnimRateScale == Rate)
        Mesh->GlobalAnimRateScale = Rate = PreviousRate * Scale;
    if (Next < TNumericLimits<double>::Max())
        GetWorld()->GetTimerManager().SetTimer(ResumeTimer, this, &ThisClass::Advance, Next - Now + 1e-3, false);
    else
        PausedMesh.Reset();
}

double UAMEImpactHitstopComponent::GetStalled(double Since, double Now) const
{
    const auto Overlap = [Since, Now](double Start, double End)
    {
        return FMath::Max(0., FMath::Min(Now, End) - FMath::Max(Since, Start));
    };
    return Overlap(FreezeStart, FreezeEnd) + Overlap(SlowStart, SlowEnd) * (1. - SlowRate);
}

void UAMEImpactHitstopComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(ResumeTimer);
        GetWorld()->GetTimerManager().ClearTimer(KnockbackTimer);
    }
    if (auto* Mesh = PausedMesh.Get(); Mesh && Mesh->GlobalAnimRateScale == Rate) Mesh->GlobalAnimRateScale = PreviousRate;
    PausedMesh.Reset();
    Super::EndPlay(Reason);
}
