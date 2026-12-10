#pragma once

#include "AMEMeleeContact.h"
#include "Templates/FunctionFwd.h"
#include "Templates/SubclassOf.h"
#include "UObject/Interface.h"
#include "AMECombatControls.generated.h"

class APawn;
class UGameplayAbility;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UAMECombatControls : public UInterface
{
    GENERATED_BODY()
};

// How Core speaks to the combat parts of a pawn: the pawn itself and its components. A part implements this
// and answers only what it owns, so Core's input, HUD, melee and blade code name no character's classes.
class AME_API IAMECombatControls
{
    GENERATED_BODY()

public:
    // Server. An attack press, from a player's input or an AI's intent. True when the implementer took the
    // press itself, such as starting or buffering a chain step. It can also replace the ability about to be
    // activated.
    virtual bool HandleAttack(EAMEAttackPress Press, TSubclassOf<UGameplayAbility>& Ability) { return false; }
    // Server and owner. The attack button a press came from was released.
    virtual void ReleaseAttack() {}
    virtual void ToggleLockOn() {}
    virtual void ClearLockOn() {}
    virtual AActor* GetLockedTarget() const { return nullptr; }
    virtual void RequestStowForRun() {}
    // Any part can keep a guard down or stop a swing from starting.
    virtual bool AllowsGuard() const { return true; }
    virtual bool AllowsSwing() const { return true; }
    // The part stops its own action so a hit reaction can start. False refuses the reaction.
    virtual bool InterruptForReaction() { return true; }

    // The pawn itself and every component of it that implements the controls.
    static void ForEach(const APawn* Pawn, TFunctionRef<void(IAMECombatControls&)> Function);
    static bool All(const APawn* Pawn, TFunctionRef<bool(IAMECombatControls&)> Function);
    static AActor* FindLockedTarget(const APawn* Pawn);
    // Combat is locked: a swing or a guard needs a live enemy the pawn is locked on.
    static bool IsLockedOnEnemy(const APawn* Pawn);
    // Server. The one attack press, for a player's button and an AI's intent: the parts get it first, and the
    // ability is activated when none takes it.
    static void PressAttack(APawn* Pawn, EAMEAttackPress Press, TSubclassOf<UGameplayAbility> Ability);
};
