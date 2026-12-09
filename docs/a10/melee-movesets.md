# Bringing another melee animation set into gameplay

On the pawn's weapon stance component, **Stance** selects the stance data asset. Its **Combat Moveset** selects attacks, guard and weapon contact when the pawn spawns. Hit reactions belong to the body and are set on the pawn's melee component. The moveset's **Weapon Contact** names the weapon's sounds and contact effect, played with the project's contact rules on every outcome of every swing; see [Shared melee core](../core/melee-core.md). To try a different set, duplicate the stance and moveset, assign the copy of the moveset to the new stance, and select the new stance on the pawn's weapon stance component. Start a fresh PIE session after changing the selection. A stance with an empty Combat Moveset uses the blade trace component's existing Moveset.

The dagger example requires the installed WeaponMaster TwinDaggers assets at `/Game/WMAnimation/TwinDaggers` and the companion `/Game/WMAnimation/Mannequin` assets. Keep those mount paths when setting up a fresh checkout. The project owns its gameplay montages, retargets and stance data under `/Game/AME`.

## Author an attack

1. Create project-owned montages under `/Game/AME` from clips compatible with the gameplay skeleton. Use one **DefaultSlot**, montage rate 1, automatic blend-out and unlinked sections. In a root-motion montage the hidden driving mesh must use **Root Motion from Montages Only**.
2. Add an **AME Blade Window** notify state over the actual contact frames. The native editor helper `unreal.AMEBladeWindowAuthoring.configure_blade_window(montage)` sets its event flags. Save the montage. Check the contact in the visible character's pose as well as on the hidden mesh that runs the trace.
3. Add a **Light Chain** entry per swing in playback order. Set its **Clip** montage, trace endpoints, positive radius, damage, block chip fraction and optional **Impact Response**. **Join Time** is the playhead time in seconds in this outgoing montage when the next queued swing can take over. The runtime also waits for the outgoing contact window and trace to close. A zero join plays the clip through, so leave the final entry at zero.
4. Put trace endpoints on the driving skeleton. A hand-to-finger trace works for a shove. For a weapon driven by independent animation tracks, the montage's **AME Blade Motion** metadata supplies the blade endpoints and names of its left and right weapon tracks. Those endpoints take precedence over the move's. Choose the track for each animated side and use **None** for a side that stays attached. The stance owns the visible attachments and grip.
5. Set **Heavy** and, if needed, **Moving Heavy Montage**. The moving heavy uses the heavy move's damage and response with its own montage. Use the stance and character's existing animation handoff workflow to judge locomotion, grip and recovery in PIE.

## Choose what happens on contact

At contact the server fixes the horizontal shove direction from attacker to defender. The defender’s facing at that instant selects the directional reaction. Frontal attacks use the front-hit animation and drive the defender backward. Hits from behind drive them forward. Flank hits drive them across to the opposite side. A follow-up evaluates the new contact independently.

Each body has a hit reaction set, named in **Reactions** on its melee component: `DA_MeleeOpponentHitReactions` for the practice opponent and `DA_EngineerHitReactions` for the engineer. **Directional** maps Forward, Backward, Left and Right to clips on that body's skeleton. These names mean the direction the defender moves. Verify the root-motion reference before assigning an in-place clip. **Named** can supply a stronger clip for one named impact response in a particular direction. Missing entries fall back to the ordinary directional clip, then **Front**. See [Shared melee core](../core/melee-core.md).

The move’s **Impact Response** sets knockback distance, duration and curve. Enable **Turn to Attacker on Impact** on a response to make the defender turn toward the attacker as the slide starts. The selected clip and the world direction of the shove stay fixed through the turn. Ordinary hits turn during recovery. The dagger third light and the shove example’s finisher share this response.

In PIE, land the frontal light combo and check that the first two hits play the front reaction and the last plays the stronger frontal stagger. Land the finisher from behind and each flank. Watch the initial clip, where the capsule slides, and how soon the opponent faces the attacker. Repeat against a wall to check a shortened slide.

Every attack is the same move definition for both characters. The practice opponent's swings are in `/Game/AME/Enemy/DA_MeleeOpponentMoveset` and are authored exactly as above: montages with a blade window, light chain entries with join times, and blade sockets on its mesh. The placed greybox opponent stays passive for stationary practice until **[** is pressed during play.

## Exercise a second set

The dagger stance uses `/Game/AME/Engineer/Data/DA_EngineerMoveset`. The light-only example at `/Game/AME/Combat/Fixtures/Shove/DA_ShoveExample` uses two GASP shove montages across four steps, alternates hand traces, and reuses the dagger finisher's **StaggerBack** response. Assign it to a copy of the equipped stance for comparison. It exercises the existing equipped attack input.

In the greybox, start in range of the stationary opponent. Tap once, hold once, and then tap once per step during the opener. Each distinct press reserves one remaining swing. Check the montage order, each actual contact, the receiver's reaction and its final facing. For the shove example, four hits against a full-health target read 100 → 93 → 85 → 76 → 66. The fourth swing reuses the second swing's montage with a different impact. Repeat from outside contact range and on a network client. Restore the dagger stance for normal play.
