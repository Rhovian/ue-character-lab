# Shared melee core

Every melee character is the same four Core components and a rig. `UAMEAbilitySystemComponent` holds health, team and state tags. `UAMEMeleeComponent` resolves every contact and runs the guard and the hit reaction. `UAMEBladeTraceComponent` with a `UAMEBladeMoveset` swings, and `UAMEBladeAttackAbility` chains the swings from attack presses. The engineer and the greybox opponent differ only in who presses the buttons, the assets they name, and how their rig shows a pose. The opponent is an AI on those components and owns nothing of how a swing, a contact, a guard or a hit reaction works.

## What the melee component does

An attacker calls `UAMEMeleeComponent::Strike` on its own component, on the server, with the hit, damage, weight and any per-move response. That one path does the rest for any attacker and any defender:

1. Checks the hit is eligible and captures the contact direction and the defender's facing.
2. Resolves the defender's guard to **Clean**, **Blocked** or **Deflected**. A guard covers its frontal arc, deflects inside its window when it was raised to deflect, and opens the attacker to the matching counter.
3. Applies damage through `UAMEGameplayLibrary::ApplyResolvedHit`. A blocked hit deals the guard's chip fraction. A deflected strike deals none.
4. Starts the defender's hit reaction on a clean hit, or its guard-hit phase on a block or deflect. A deflected attacker plays its own recoil.
5. Plays the contact rules with the weapon's sound and effect: both at the contact point, which is on the defender's body where the blade came nearest or on the guarding blade that took the strike, camera shake and rumble for any local player on either side, hitstop on both characters and knockback on the defender.
6. Tells the defender (`OnStruck`) and the attacker (`OnStrikeResolved`) what happened, for anything of their own.

## Moves

A `UAMEBladeMoveset` can name a **Parent**. The blade component resolves it when the moveset is set: the result is the parent's settings with every setting the child changed from its default laid over them, and **Damage Scale** scales each move's damage. Wielders of the same weapon share one moveset this way.

`FAMEMeleeMove` is what every attack is: a montage, its play rate, damage, block chip fraction, impact response and the join time to the next move of a chain. **Play Rate** slows or speeds the move without touching the montage; its blade window and join time are clip positions, so they keep their place in the motion. `FAMEBladeMove` is the move a blade trace finds contact for. A `UAMEBladeMoveset` holds a weapon stance's light chain, heavy chain, blades, guard clips, guard tuning and weapon contact, and the blade component hands the guard and weapon to the melee component. `/Game/AME/Engineer/Data/DA_EngineerMoveset` and `/Game/AME/Enemy/DA_MeleeOpponentMoveset` are the two in the greybox.

Combat is locked. A swing starts and a guard is held only against a live enemy its owner is locked on (`IAMECombatControls::IsLockedOnEnemy`). Each pawn answers through `GetLockedTarget`: the player's lock-on component with its lock, the opponent with the nearest player inside its **Acquisition Radius**, whether or not it is set to attack. A guard drops when the lock ends. The lock is focus and not exclusivity, so the blade still hits whoever it reaches.

A swing is one activation of the attack ability. It plays the move's montage and holds movement. Each **AME Blade Window** in the montage is one strike: while it is open every blade in the moveset's **Blades** is traced, and each target is hit once, by whichever blade reaches it. A montage with several windows strikes several times and can hit the same target with each. Every hit deals the move's damage and gives its reaction, built from the move, where it landed and its weight. The next move of a chain waits for the last window to close. A strike that is not a blade names its own line: **Trace Start** and **Trace End** on its window, such as a kick's shin and foot, are traced in place of the blades for that strike only, so one move can cut and then kick.

A moveset's **Strike Distance** is how close an attack clip's own advance brings its wielder to the target it is locked on, centre to centre. The blade component takes the rest of the advance out of the clip's root motion, for the engineer and the opponent alike, so a lunge ends with the blade at the body. It never pushes a wielder back out, and zero leaves every advance as authored. A character whose lock-on component shapes its swings applies the same limit there.

A chain is a run of positions. **Light Chain** and **Heavy Chain** hold the light and the heavy of each position, and a chain can take either at every position: a light can follow a heavy and a heavy a light. A moveset with no heavy chain has lights only.

A moveset's **Windup** settings make one button give both weights, on any moveset with a heavy chain. A button's first press is neither weight yet. Released inside **Window** it is the first light; still held when the window ends it is the first heavy, which joins its clip at **Heavy Start Time** and crossfades in over **Heavy Blend Seconds**. With the start time equal to the window, the heavy's blade is live as long after the press as its clip authors it.

**Windup → Clip** is what the pawn shows while that first press is undecided. Empty, as the engineer's is, it stays in its ready pose and a tap starts the light from its beginning on release. With a clip slotted the clip plays at once and a tap joins the light where the clip has reached, so a tap costs no time; the clip holds its last frame, so its **Enable Auto Blend Out** is off and it carries no blade window. A held heavy from a forward jog is the moving heavy, as a heavy press is.

`FAMEAttackChain` is the press buffer every chain runs on, kept by the blade component so the light and heavy abilities share it. An attack press during a move queues the light or the heavy of the next position, one press per remaining position. The queued move starts once the outgoing move has reached its **Join Time** and its blade window has closed. Without a queued press the move plays through and the chain ends.

`IAMECombatControls::PressAttack` is the one attack press, and it says what it asks for. An AI's intent is a **Light** or a **Heavy**: the opponent presses Light. A player's attack button is a **Button**, neither yet. At rest it starts the windup. During a move it is timed by the same **Window** while that move plays: released inside it the press queues the light, held past it the heavy, and the next move waits at its join time until the press is decided. A heavy started inside a chain plays from the start of its clip.

## Hit reactions

**Reactions** on the component names a `UAMEHitReactionSet`, which holds only the body's clips. Timing is in the project's contact rules, so no character can react differently from another by a setting of its own. The engineer's and the opponent's sets have the same entries, and their light chains carry the same impact responses. The component picks the clip, commits the character, holds its movement, and turns it back to the attacker. No character writes any of that.

- **Directional** gives a clip per direction of travel in the defender's frame at contact. **Front** is the fallback and sets how long a directional reaction commits, so direction changes the look and not the timing.
- **Named** gives clips by an impact response's reaction name, for a hit that asks for its own reaction such as a long stagger. A named reaction commits for its own length.
- **Deflected** plays on a character whose own strike was deflected.
- A landed hit buys its attacker the next move, not a lockout. The reaction holds the struck character for the contact rules' **Light Reaction Seconds** or **Heavy Reaction Seconds**, initially 0.4 and 0.6 seconds; zero holds for the whole clip. After that the clip only plays out: it runs to its end unless its owner guards, swings or walks off, and any of those ends it at once. A guard press also ends the reaction during the hold and raises the guard, deflect window included, but the swing stays unavailable until the hold would have ended. The recoil shove finishes its travel either way. A deflected swing's recoil is the deflect's reward: it runs its whole clip and a guard press does not end it.
- The turn back to the attacker takes the contact rules' **Recovery Turn Seconds**. It starts a quarter of the way into a light reaction and near the end of a heavy one, waits for the bulk of an authored shove, and starts at once when the response sets **Turn to Attacker on Impact**.

Starting a reaction first asks the pawn's combat parts to stop what they are doing through `InterruptForReaction`. The blade component cancels its swing there, for either character. Knockback outranks the reaction's movement hold, so a struck character travels and then stays put.

## Guard

A player's input and an AI's intent both call `SetGuardHeld`. The component owns `State.Blocking`, the deflect window, the opening, the guard arc, and the phases: **Start**, **Loop**, **Hit** when a contact is blocked or deflected, and **End** on release. A press during a hit reaction ends that reaction and raises the guard. The guard drops by itself when its owner leaves the ground, cannot act, starts reacting, or one of the pawn's combat parts answers no to `AllowsGuard`, as the blade does during a swing and the engineer's stance does while the weapon is stowed.

**Guard Clips** holds the four clips and **Guard** the tuning. The loop and hit clips are required. Without a start or end clip the rig's own blend raises and lowers the guard. A **Deflect Window** of zero never deflects. A press whose window passes without a contact cannot deflect again for **Missed Deflect Lockout**, though its guard still blocks; a deflect ends that wait at once, so each incoming strike takes its own press. The counter into an opening is a strike like any other and lands only where its blades reach. **Half Angle** is 90 degrees by default for every character, so a guard covers its owner's front and a hit from behind lands clean.

## Clips and rigs

Attacks and hit reactions are montages, and the shared components play them on the owner's mesh, so every rig needs a `DefaultSlot`. The engineer's GASP animation Blueprint has one. The opponent has no animation Blueprint: `UAMEOpponentAnimInstance` is its graph in code, a base clip that crossfades from the pose on screen at every change, under a `DefaultSlot`.

The guard is the one thing a rig shows its own way. It listens to `OnPresentationChanged` and reads `GetGuardClip`: the engineer lays the phase montage's sequence over its arms, the opponent plays the phase sequence as its base pose. Both run on every machine from replicated state. `AMEMelee::GetClipError` is the one check for whether a mesh can play a clip as a pose, a reaction or a swing, and says what is wrong when it cannot.

## Contact rules and weapons

Contact feel is the project's, not a weapon's. `UAMEContactRules` holds it: **Light** and **Heavy** give the clean contact's camera shake, effect scale, rumble, hitstop and knockback distance, and **Outcomes** gives the scales by which Blocked and Deflected depart from clean. The asset is `/Game/AME/Core/Combat/DA_ContactRules`, named in **Project Settings → Game → AME Combat**. Every contact by every weapon and character reads it.

An outcome without an entry plays the full clean contact. A new outcome therefore starts with every layer and is tuned down from there.

An outcome can also add what a clean contact lacks. Each of these is off at zero:

- **Hitstop Seconds** is the outcome's own freeze whatever the strike's weight, up to 0.12 s. It replaces the scaled one.
- **Slow Seconds** and **Slow Rate** play the two characters at that rate for that long, starting **Slow Delay** after the freeze ends. The delay lets the reaction get moving first: a slow stretch on a body that has not yet reacted reads as a late reaction. Nobody else slows, so it holds in a fight with more than two.
- **Separation Distance** slides each of the two that far from the other once the freeze ends.
- **Camera Punch** closes the local camera's field of view by that many degrees at contact and eases it back over 0.3 s.

The freeze and the slow stretch take animation time from both characters. A deflected attacker's recoil lasts longer by that time, so its clip still plays in full and the opening it gives is not shortened. The guard pose runs on the melee component's clock, not the mesh's, and takes the same time out, so a guarding character's arms hold and slow with its body.

`UAMEWeaponContact` holds only what belongs to a weapon: its clean sounds, a sound and a list of effects per outcome where they differ, its contact effects, its swing sound and its blade trail. A contact plays every effect in its list at once, each with its own **Size**, a **Rotation** within the contact's frame (Z points off the struck surface: back along the weapon toward its wielder for a hit on a body, at the attacking blade for a block or a deflect) and **Seconds**, after which it stops emitting. An outcome with an empty list plays the weapon's **Contact Effects**. The swing sound starts 0.1 s before each live window opens, or as it opens when the clip reaches it sooner. A strike whose contact is not the weapon's, such as a kick, names its own `UAMEWeaponContact` in its live window's **Contact** field. `/Game/AME/Combat/Data/DA_DaggerContact` is the dagger's. A weapon with no outcome sound plays its clean sound, and a strike with no weapon asset still gets the full feel in silence. A weapon can name its own rules in **Rules Override** when it must feel different.

A melee component names what its owner strikes with in **Weapon Contact**. The engineer's comes from the equipped stance's moveset, as do its **Guard** tuning and **Guard Clips**. Its **Reactions** are set on the component in `BP_Engineer_CMC`.

`ame.Contact.CameraShakeScale`, `ame.Contact.VFXScale`, `ame.Contact.ForceFeedbackScale`, `ame.Contact.SoundScale` and `ame.Contact.TrailScale` scale the local layers during PIE. `ame.Contact.HitstopScale` scales every freeze and slow stretch, and the reaction time that goes with them.

### Blade trail

Each blade of the moveset leaves a ribbon through a strike: `UAMEBladeTrailComponent` draws it on every machine from the pose that machine plays, between the same two sockets the strike traces. The ribbon starts 0.1 s before the strike's live window opens, fading in over the frame before that, and grows until the window closes. A window that names its own line, such as a kick, leaves none. The ribbon needs no notify of its own: the blade component gives its owner the trail, which follows the blades through every attack clip of the moveset.

- The weapon's **Trail Material** draws it, and no material means no trail. `/Game/AME/Combat/FX/M_BladeTrail` is the dagger's. A material reads the fade from the vertex alpha, and the first texture coordinate runs from new to old along the ribbon and from the blade's base to its tip across it.
- **Light Trail Seconds** and **Light Trail Opacity** set how long a part of the ribbon lasts and how solid it starts for a light strike, initially 0.18 s and 0.55. The heavy's pair starts at 0.3 s and 1.
- The ribbon ages on the body's animation clock, so it holds in the air through a freeze and fades slowly through a slow stretch. The 0.1 s lead is on the same clock.
- A blade moving slower than 150 cm/s leaves nothing and one at 600 cm/s or more leaves its whole ribbon, so a dagger that only rides the body through a strike draws no smear.
- A strike that is interrupted stops adding to its ribbon, and what is drawn fades out where it is.

## Player input

Core's input, HUD, melee and blade code name no character's classes. A pawn's combat parts, the pawn itself and its components, implement `IAMECombatControls`, and each answers only what it owns: an attack press, lock-on, stowing to run, whether a guard or a swing is allowed now, and giving way to a hit reaction. Guard input goes straight to the melee component's `SetGuardHeld`.

The keyboard and mouse bindings are in `/Game/AME/Engineer/Input/IMC_EngineerCombat`. The heavy has no key of its own: on the keyboard it comes only from holding the left mouse through the windup, so the moving heavy from a jog and a heavy started while guarding are not reachable there.

| Input | Action |
|---|---|
| Left mouse | Tap for the light and hold for the heavy, at every position of a chain |
| Right mouse | Guard; a press opens the deflect window |
| Q | Take or release the lock. Taking it draws the weapons |
| X | Draw or stow without a lock |

A lock is taken on the enemy nearest the centre of the camera. It ends when Q is pressed again, when a run is started, when the target leaves its range or sight, or when the target is defeated, where it passes to the nearest enemy still in reach.

## Adding a melee character

1. Give it `UAMEAbilitySystemComponent` with the blade attack abilities, `UAMEMeleeComponent` and `UAMEBladeTraceComponent`. Set the blade's **Moveset** and the melee component's **Reactions**. It inherits the project's contact rules.
2. Give its mesh a `DefaultSlot` and the blade sockets its moves name. `unreal.AMEBladeWindowAuthoring.set_blade_socket` adds a mesh-only socket to a project-owned mesh, and `configure_blade_window` sets a montage's blade window flags.
3. Press attack through `IAMECombatControls::PressAttack` and hold guard through `SetGuardHeld`, from input or from AI. Do not start a swing, test a contact, or apply melee damage, sound, hitstop, knockback, a hit reaction or a guard phase anywhere else.
4. Show the guard phase clip from `OnPresentationChanged`, and blend every change of pose.

`BP_Engineer_CMC` is the player example and `AAMEMeleeOpponent` the AI example.

## Adding an outcome or a reaction

Add the outcome to `EAMEContactOutcome`, resolve it in `UAMEMeleeComponent`, and add scales to the contact rules and a sound to a weapon only where it should differ from a clean contact. Give each hit reaction set a clip for it in the same change.
