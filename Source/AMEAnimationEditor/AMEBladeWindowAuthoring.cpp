#include "AMEBladeWindowAuthoring.h"

#include "Animation/AnimMontage.h"
#include "Combat/AMEBladeWindowNotifyState.h"
#include "ScopedTransaction.h"

bool UAMEBladeWindowAuthoring::ConfigureBladeWindow(UAnimMontage* Montage)
{
    if (!Montage || !Montage->GetPathName().StartsWith(TEXT("/Game/AME/"))) return false;

    FAnimNotifyEvent* Window = nullptr;
    for (FAnimNotifyEvent& Event : Montage->Notifies)
    {
        if (!Event.NotifyStateClass || !Event.NotifyStateClass->IsA<UAMEBladeWindowNotifyState>()) continue;
        if (Window) return false;
        Window = &Event;
    }
    if (!Window) return false;

    const FScopedTransaction Transaction(NSLOCTEXT("AMEBladeWindow", "Configure", "Configure the AME blade window"));
    Montage->Modify();
    Window->MontageTickType = EMontageNotifyTickType::Queued;
    Window->NotifyFilterType = ENotifyFilterType::NoFiltering;
    Window->bCanBeFilteredViaRequest = false;
    Window->bTriggerOnDedicatedServer = true;
    Window->bTriggerOnFollower = false;
    Window->TriggerWeightThreshold = ZERO_ANIMWEIGHT_THRESH;
    Montage->RefreshCacheData();
    return true;
}
