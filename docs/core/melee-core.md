# Shared melee core

Every melee character is the same four Core components and a rig. `UAMEAbilitySystemComponent` holds health, team and state tags. `UAMEMeleeComponent` resolves every contact and runs the guard and the hit reaction. `UAMEBladeTraceComponent` with a `UAMEBladeMoveset` swings, and `UAMEBladeAttackAbility` chains the swings from attack presses. The engineer and the greybox opponent differ only in who presses the buttons, the assets they name, and how their rig shows a pose. The opponent is an AI on those components and owns nothing of how a swing, a contact, a guard or a hit reaction works.

## What the melee component does

An attacker calls `UAMEMeleeComponent::Strike` on its own component, on the server, with the hit, damage, weight and any per-move response. That one path does the rest for any attacker and any defender:

1. Checks the hit is eligible and captures the contact direction and the defender's facing.
2. Resolves the defender's guard to **Clean**, **Blocked** or **Deflected**. A guard covers its frontal arc, deflects inside its window when it was raised to deflect, and opens the attacker to the matching counter.
3. Applies damage through `UAMEGameplayLibrary::ApplyResolvedHit`. A blocked hit deals the guard's chip fraction. A deflected strike deals none.
4. Starts the defender's hit reaction on a clean hit, or its guard-hit phase on a block or deflect. A deflected attacker plays its own recoil.
5. Plays the contact rules with the weapon's sound and effect: both at the contact point, camera shake and rumble for any local player on either side, hitstop on both characters and knockback on the defender.
6. Tells the defender (`OnStruck`) and the attacker (`OnStrikeResolved`) what happened, for anything of their own.

## Moves

`FAMEMeleeMove` is what every attack is: a montage, damage, block chip fraction, impact response and the join time to the next move of a chain. `FAMEBladeMove` adds the blade trace's sockets and radius. A `UAMEBladeMoveset` holds a weapon stance's light chain, heavy, guard clips, guard tuning and weapon contact, and the blade component hands the guard and weapon to the melee component. `/Game/AME/Engineer/Data/DA_EngineerMoveset` and `/Game/AME/Enemy/DA_MeleeOpponentMoveset` are the two in the greybox.

A swing is one activation of the attack ability. It plays the move's montage, holds movement, and opens the blade trace over the montage's **AME Blade Window**. Each traced hit becomes a strike built from the move, where it landed and its weight.

`FAMEAttackChain` is the press buffer every chain runs on. An attack press during a move queues the next one, one press per remaining move. The queued move starts once the outgoing move has reached its **Join Time** and its blade window has closed. Without a queued press the move plays through and the chain ends. `IAMECombatControls::PressAttack` is the one attack press: the player's input calls it on the server, and the opponent's AI calls it the same way.

## Hit reactions

**Reactions** on the component names a `UAMEHitReactionSet`, which holds only the body's clips. Timing is in the project's contact rules, so no character can react differently from another by a setting of its own. The engineer's and the opponent's sets have the same entries, and their light chains carry the same impact responses. The component picks the clip, commits the character, holds its movement, and turns it back to the attacker. No character writes any of that.

- **Directional** gives a clip per direction of travel in the defender's frame at contact. **Front** is the fallback and sets how long a directional reaction commits, so direction changes the look and not the timing.
- **Named** gives clips by an impact response's reaction name, for a hit that asks for its own reaction such as a long stagger. A named reaction commits for its own length.
- **Deflected** plays on a character whose own strike was deflected.
- A heavy hit commits for the whole clip. A light hit commits for the contact rules' **Light Reaction Seconds** at most, or the whole clip at zero, which is the project's setting because the recoil shoves are timed to the whole clip.
- The turn back to the attacker takes the contact rules' **Recovery Turn Seconds**. It starts a quarter of the way into a light reaction and near the end of a heavy one, waits for the bulk of an authored shove, and starts at once when the response sets **Turn to Attacker on Impact**.

Starting a reaction first asks the pawn's combat parts to stop what they are doing through `InterruptForReaction`. The blade component cancels its swing there, for either character. Knockback outranks the reaction's movement hold, so a struck character travels and then stays put.

## Guard

A player's input and an AI's intent both call `SetGuardHeld`. The component owns `State.Blocking`, the deflect window, the opening, the guard arc, and the phases: **Start**, **Loop**, **Hit** when a contact is blocked or deflected, and **End** on release. A press during a light reaction raises the guard as that reaction ends. The guard drops by itself when its owner leaves the ground, cannot act, starts reacting, or one of the pawn's combat parts answers no to `AllowsGuard`, as the blade does during a swing and the engineer's stance does while the weapon is stowed.

**Guard Clips** holds the four clips and **Guard** the tuning. The loop and hit clips are required. Without a start or end clip the rig's own blend raises and lowers the guard. A **Deflect Window** of zero never deflects. **Half Angle** is 90 degrees by default for every character, so a guard covers its owner's front and a hit from behind lands clean.

## Clips and rigs

Attacks and hit reactions are montages, and the shared components play them on the owner's mesh, so every rig needs a `DefaultSlot`. The engineer's GASP animation Blueprint has one. The opponent has no animation Blueprint: `UAMEOpponentAnimInstance` is its graph in code, a base clip that crossfades from the pose on screen at every change, under a `DefaultSlot`.

The guard is the one thing a rig shows its own way. It listens to `OnPresentationChanged` and reads `GetGuardClip`: the engineer lays the phase montage's sequence over its arms, the opponent plays the phase sequence as its base pose. Both run on every machine from replicated state. `AMEMelee::GetClipError` is the one check for whether a mesh can play a clip as a pose, a reaction or a swing, and says what is wrong when it cannot.

## Contact rules and weapons

Contact feel is the project's, not a weapon's. `UAMEContactRules` holds it: **Light** and **Heavy** give the clean contact's camera shake, effect scale, rumble, hitstop and knockback distance, and **Outcomes** gives the scales by which Blocked and Deflected depart from clean. The asset is `/Game/AME/Core/Combat/DA_ContactRules`, named in **Project Settings → Game → AME Combat**. Every contact by every weapon and character reads it.

An outcome without an entry plays the full clean contact. A new outcome therefore starts with every layer and is tuned down from there.

`UAMEWeaponContact` holds only what belongs to a weapon: its clean sounds, a sound per outcome where it differs, its contact effect and its swing sound. `/Game/AME/Combat/Data/DA_DaggerContact` is the dagger's. A weapon with no outcome sound plays its clean sound, and a strike with no weapon asset still gets the full feel in silence. A weapon can name its own rules in **Rules Override** when it must feel different.

A melee component names what its owner strikes with in **Weapon Contact**. The engineer's comes from the equipped stance's moveset, as do its **Guard** tuning and **Guard Clips**. Its **Reactions** are set on the component in `BP_Engineer_CMC`.

`ame.Contact.CameraShakeScale`, `ame.Contact.VFXScale` and `ame.Contact.ForceFeedbackScale` scale the local layers during PIE.

## Player input

Core's input, HUD, melee and blade code name no character's classes. A pawn's combat parts, the pawn itself and its components, implement `IAMECombatControls`, and each answers only what it owns: an attack press, lock-on, stowing to run, whether a guard or a swing is allowed now, and giving way to a hit reaction. Guard input goes straight to the melee component's `SetGuardHeld`.

## Adding a melee character

1. Give it `UAMEAbilitySystemComponent` with the blade attack abilities, `UAMEMeleeComponent` and `UAMEBladeTraceComponent`. Set the blade's **Moveset** and the melee component's **Reactions**. It inherits the project's contact rules.
2. Give its mesh a `DefaultSlot` and the blade sockets its moves name. `unreal.AMEBladeWindowAuthoring.set_blade_socket` adds a mesh-only socket to a project-owned mesh, and `configure_blade_window` sets a montage's blade window flags.
3. Press attack through `IAMECombatControls::PressAttack` and hold guard through `SetGuardHeld`, from input or from AI. Do not start a swing, test a contact, or apply melee damage, sound, hitstop, knockback, a hit reaction or a guard phase anywhere else.
4. Show the guard phase clip from `OnPresentationChanged`, and blend every change of pose.

`BP_Engineer_CMC` is the player example and `AAMEMeleeOpponent` the AI example.

## Adding an outcome or a reaction

Add the outcome to `EAMEContactOutcome`, resolve it in `UAMEMeleeComponent`, and add scales to the contact rules and a sound to a weapon only where it should differ from a clean contact. Give each hit reaction set a clip for it in the same change.
