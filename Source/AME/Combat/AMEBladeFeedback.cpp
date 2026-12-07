#include "AMEBladeTraceComponent.h"

#include "AMEDaggerImpactShake.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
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
    constexpr float SwingVolume = .4f;
    TAutoConsoleVariable<float> CameraShakeScale(TEXT("ame.DaggerImpact.CameraShakeScale"), 1.f,
        TEXT("Scale local dagger impact camera shake. 0 disables it."));
    TAutoConsoleVariable<float> VFXScale(TEXT("ame.DaggerImpact.VFXScale"), 1.f,
        TEXT("Scale local dagger contact effects. 0 disables them."));
    TAutoConsoleVariable<float> ForceFeedbackScale(TEXT("ame.DaggerImpact.ForceFeedbackScale"), 1.f,
        TEXT("Scale local dagger rumble. 0 disables new pulses."));

    USoundBase* GetDaggerSound(const UAMEEngineerMoveset& Moveset, EAMEDaggerCue Cue)
    {
        switch (Cue)
        {
        case EAMEDaggerCue::LightImpact: return Moveset.LightImpactSound;
        case EAMEDaggerCue::HeavyImpact: return Moveset.HeavyImpactSound;
        case EAMEDaggerCue::Swing: return Moveset.DaggerSwingSound;
        case EAMEDaggerCue::Guard: return Moveset.GuardImpactSound;
        case EAMEDaggerCue::Deflect: return Moveset.DeflectImpactSound;
        default: return nullptr;
        }
    }

    float GetDaggerShakeStrength(const UAMEEngineerMoveset& Moveset, EAMEDaggerCue Cue)
    {
        if (Cue == EAMEDaggerCue::LightImpact) return Moveset.LightImpactShakeStrength;
        if (Cue == EAMEDaggerCue::HeavyImpact) return Moveset.HeavyImpactShakeStrength;
        return 0.f;
    }

    float GetDaggerVFXScale(const UAMEEngineerMoveset& Moveset, EAMEDaggerCue Cue)
    {
        if (!Moveset.DaggerImpactVFX) return 0.f;
        if (Cue == EAMEDaggerCue::LightImpact) return Moveset.LightImpactVFXScale;
        if (Cue == EAMEDaggerCue::HeavyImpact) return Moveset.HeavyImpactVFXScale;
        return 0.f;
    }

    float GetDaggerRumbleIntensity(const UAMEEngineerMoveset& Moveset, EAMEDaggerCue Cue)
    {
        switch (Cue)
        {
        case EAMEDaggerCue::LightImpact: return Moveset.LightImpactRumbleIntensity;
        case EAMEDaggerCue::HeavyImpact: return Moveset.HeavyImpactRumbleIntensity;
        case EAMEDaggerCue::Guard: return Moveset.GuardRumbleIntensity;
        case EAMEDaggerCue::Deflect: return Moveset.DeflectRumbleIntensity;
        default: return 0.f;
        }
    }
}

void UAMEBladeTraceComponent::EmitDaggerFeedback(EAMEDaggerCue Cue, const FVector& Location, const FVector& Normal)
{
    const auto* Engineer = Cast<ACharacter>(GetOwner());
    if (!Engineer || !Engineer->HasAuthority() || !Engineer->IsPlayerControlled() || !Moveset || Location.ContainsNaN())
        return;
    if (GetDaggerSound(*Moveset, Cue) || GetDaggerShakeStrength(*Moveset, Cue) > 0.f
        || GetDaggerRumbleIntensity(*Moveset, Cue) > 0.f
        || (!Normal.IsNearlyZero() && GetDaggerVFXScale(*Moveset, Cue) > 0.f))
        MulticastDaggerFeedback(Cue, Location, Normal, ++DaggerFeedbackSerial);
}

void UAMEBladeTraceComponent::MulticastDaggerFeedback_Implementation(
    EAMEDaggerCue Cue, FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, uint32 EventId)
{
    if (!Moveset || GetNetMode() == NM_DedicatedServer) return;
    const FString CueName = UEnum::GetValueAsString(Cue);
    if (auto* Sound = GetDaggerSound(*Moveset, Cue))
    {
        const auto* Attenuation = Sound->GetAttenuationSettingsToApply();
        // SpawnSoundAtLocation uses the asset's attenuation unless an override is supplied.
        auto* Fallback = Attenuation && Attenuation->bSpatialize ? nullptr : GetMutableDefault<USoundAttenuation>();
        const float Volume = Cue == EAMEDaggerCue::Swing ? SwingVolume : 1.f;
        const auto* Audio = UGameplayStatics::SpawnSoundAtLocation(
            this, Sound, Location, FRotator::ZeroRotator, Volume, 1.f, 0.f, Fallback);
        if (Audio && Audio->IsPlaying())
        {
            UE_LOG(LogAMECombat, Verbose,
                TEXT("AME_DAGGER_SOUND_STARTED World=%s Engineer=%s Event=%u Cue=%s Sound=%s Audio=%s Location=%s"),
                *GetNameSafe(GetWorld()), *GetNameSafe(GetOwner()), EventId, *CueName,
                *Sound->GetPathName(), *Audio->GetName(), *Location.ToCompactString());
        }
    }

    const float EffectScale = FMath::Clamp(GetDaggerVFXScale(*Moveset, Cue), 0.f, 2.f)
        * FMath::Clamp(VFXScale.GetValueOnGameThread(), 0.f, 2.f);
    if (EffectScale > 0.f && !Normal.IsNearlyZero())
    {
        auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
            this, Moveset->DaggerImpactVFX, Location, Normal.Rotation(), FVector(EffectScale));
        if (Effect)
        {
            // UE 5.8 Niagara auto-destroys on completion. Cap the lifetime of misconfigured looping assets.
            FTimerHandle Lifetime;
            GetWorld()->GetTimerManager().SetTimer(Lifetime, FTimerDelegate::CreateWeakLambda(
                Effect, [Effect] { Effect->DestroyComponent(); }), .65f, false);
            if (Effect->IsActive())
            {
                UE_LOG(LogAMECombat, Verbose,
                    TEXT("AME_DAGGER_VFX_STARTED World=%s Engineer=%s Event=%u Cue=%s System=%s Component=%s ")
                    TEXT("Location=%s Normal=%s Scale=%.3f"),
                    *GetNameSafe(GetWorld()), *GetNameSafe(GetOwner()), EventId, *CueName,
                    *Moveset->DaggerImpactVFX->GetPathName(), *Effect->GetName(),
                    *Location.ToCompactString(), *Normal.ToCompactString(), EffectScale);
            }
        }
    }

    const auto* Engineer = Cast<ACharacter>(GetOwner());
    auto* Player = Engineer ? Cast<APlayerController>(Engineer->GetController()) : nullptr;
    if (!Player || !Player->IsLocalController() || Player->GetPawn() != Engineer) return;

    const float Strength = FMath::Clamp(GetDaggerShakeStrength(*Moveset, Cue), 0.f, 2.f)
        * FMath::Clamp(CameraShakeScale.GetValueOnGameThread(), 0.f, 2.f);
    if (Strength > 0.f && Player->PlayerCameraManager)
    {
        // UE 5.8 GameplayCamerasPlayerCameraManager applies standard camera modifiers to its evaluated view.
        const auto* Shake = Player->PlayerCameraManager->StartCameraShake(
            UAMEDaggerImpactShake::StaticClass(), Strength);
        if (Shake && Shake->IsActive())
        {
            UE_LOG(LogAMECombat, Verbose,
                TEXT("AME_DAGGER_SHAKE_STARTED World=%s Engineer=%s Event=%u Cue=%s Class=%s Instance=%s Scale=%.3f"),
                *GetNameSafe(GetWorld()), *GetNameSafe(Engineer), EventId, *CueName, *Shake->GetClass()->GetName(),
                *Shake->GetName(), Strength);
        }
    }

    const float Rumble = FMath::Clamp(
        GetDaggerRumbleIntensity(*Moveset, Cue) * ForceFeedbackScale.GetValueOnGameThread(), 0.f, 1.f);
    if (Rumble > 0.f && Player->bForceFeedbackEnabled && Player->ForceFeedbackScale > 0.f)
    {
        constexpr float PulseSeconds = .065f;
        const FDynamicForceFeedbackHandle Handle = Player->PlayDynamicForceFeedback(
            Rumble, PulseSeconds, true, false, false, true);
        if (Handle != 0)
        {
            UE_LOG(LogAMECombat, Verbose,
                TEXT("AME_DAGGER_RUMBLE_STARTED World=%s Engineer=%s Event=%u Cue=%s Player=%s Handle=%llu ")
                TEXT("Intensity=%.3f Seconds=%.3f"),
                *GetNameSafe(GetWorld()), *GetNameSafe(Engineer), EventId, *CueName, *GetNameSafe(Player),
                static_cast<unsigned long long>(Handle), Rumble, PulseSeconds);
        }
    }
}

UAMEDaggerImpactShake::UAMEDaggerImpactShake(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetRootShakePattern(CreateDefaultSubobject<UAMEDaggerImpactShakePattern>(TEXT("ImpactPattern")));
}

void UAMEDaggerImpactShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
    OutInfo.Duration = ShakeSeconds;
}

void UAMEDaggerImpactShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params,
    FCameraShakePatternUpdateResult& OutResult)
{
    State.Update(Params.DeltaTime);
    const float Progress = FMath::Clamp(State.GetElapsedTime() / ShakeSeconds, 0.f, 1.f);
    const float Kick = FMath::Sin(2.f * UE_PI * Progress) * FMath::Square(1.f - Progress);
    OutResult.Rotation = FRotator(1.1f * Kick, .25f * Kick, -.15f * Kick);
}
