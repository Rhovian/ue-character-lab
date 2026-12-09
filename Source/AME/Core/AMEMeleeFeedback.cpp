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
    constexpr float SwingVolume = .4f;
    TAutoConsoleVariable<float> CameraShakeScale(TEXT("ame.Contact.CameraShakeScale"), 1.f,
        TEXT("Scale local melee contact camera shake. 0 disables it."));
    TAutoConsoleVariable<float> VFXScale(TEXT("ame.Contact.VFXScale"), 1.f,
        TEXT("Scale local melee contact effects. 0 disables them."));
    TAutoConsoleVariable<float> ForceFeedbackScale(TEXT("ame.Contact.ForceFeedbackScale"), 1.f,
        TEXT("Scale local melee contact rumble. 0 disables new pulses."));

    void PlaySound(const UObject* Context, USoundBase* Sound, const FVector& Location, float Volume)
    {
        if (!Sound) return;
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
        Out.HitstopSeconds *= Scale->HitstopScale;
        Out.KnockbackScale = FMath::Clamp(Scale->KnockbackScale, 0.f, 1.f);
        Out.KnockbackDistance *= Out.KnockbackScale;
    }
    if (Weapon)
    {
        const FAMEContactSounds* Sounds = Weapon->OutcomeSounds.Find(Outcome);
        Out.Sound = Sounds ? (bHeavy ? Sounds->Heavy : Sounds->Light).Get() : nullptr;
        if (!Out.Sound) Out.Sound = (bHeavy ? Weapon->Clean.Heavy : Weapon->Clean.Light).Get();
        Out.Effect = Weapon->ContactEffect;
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

void UAMEMeleeComponent::MulticastHitstop_Implementation(ACharacter* Target, float Seconds)
{
    if (auto* Attacker = Cast<ACharacter>(GetOwner())) UAMEImpactHitstopComponent::Pause(*Attacker, Seconds);
    if (IsValid(Target)) UAMEImpactHitstopComponent::Pause(*Target, Seconds);
}

void UAMEMeleeComponent::MulticastContact_Implementation(UAMEWeaponContact* Weapon, EAMEContactOutcome Outcome,
    bool bHeavy, FVector_NetQuantize Location, FVector_NetQuantizeNormal Normal, AActor* Defender, uint32 EventId)
{
    if (GetNetMode() == NM_DedicatedServer) return;
    const FAMEResolvedContact Row = FAMEResolvedContact::Resolve(Weapon, Outcome, bHeavy);
    UE_LOG(LogAMECombat, Verbose, TEXT("AME_CONTACT World=%s Attacker=%s Defender=%s Event=%u Outcome=%s Heavy=%d"),
        *GetNameSafe(GetWorld()), *GetNameSafe(GetOwner()), *GetNameSafe(Defender), EventId,
        *UEnum::GetValueAsString(Outcome), bHeavy);
    PlaySound(this, Row.Sound, Location, 1.f);

    const float EffectScale = FMath::Clamp(Row.EffectScale, 0.f, 2.f) * FMath::Clamp(VFXScale.GetValueOnGameThread(), 0.f, 2.f);
    if (EffectScale > 0.f && Row.Effect && !FVector(Normal).IsNearlyZero())
    {
        auto* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
            this, Row.Effect, Location, FVector(Normal).Rotation(), FVector(EffectScale));
        if (Effect)
        {
            // UE 5.8 Niagara auto-destroys on completion. Cap the lifetime of misconfigured looping assets.
            FTimerHandle Lifetime;
            GetWorld()->GetTimerManager().SetTimer(Lifetime, FTimerDelegate::CreateWeakLambda(
                Effect, [Effect] { Effect->DestroyComponent(); }), .65f, false);
        }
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
            Player->PlayerCameraManager->StartCameraShake(UAMEContactShake::StaticClass(), Strength);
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
    OutInfo.Duration = ShakeSeconds;
}

void UAMEContactShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params,
    FCameraShakePatternUpdateResult& OutResult)
{
    State.Update(Params.DeltaTime);
    const float Progress = FMath::Clamp(State.GetElapsedTime() / ShakeSeconds, 0.f, 1.f);
    const float Kick = FMath::Sin(2.f * UE_PI * Progress) * FMath::Square(1.f - Progress);
    OutResult.Rotation = FRotator(1.1f * Kick, .25f * Kick, -.15f * Kick);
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
