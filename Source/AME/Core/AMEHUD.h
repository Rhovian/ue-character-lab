#pragma once

#include "GameFramework/HUD.h"
#include "AMEHUD.generated.h"

// Minimal greybox command feedback; no UMG asset or replacement camera stack.
UCLASS()
class AME_API AAMEHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};
