#pragma once

#include "Engine/DeveloperSettings.h"
#include "AMECombatSettings.generated.h"

class UAMEContactRules;

// Project Settings > Game > AME Combat. Every melee contact reads its feel from here unless a weapon overrides it.
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "AME Combat"))
class AME_API UAMECombatSettings : public UDeveloperSettings
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category = "Contact")
    TSoftObjectPtr<UAMEContactRules> ContactRules;

    // Falls back to the class defaults, so a contact is never silent of feel for want of an asset.
    static const UAMEContactRules& GetContactRules();
};
