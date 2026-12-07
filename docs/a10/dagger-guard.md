# Dagger guard in the greybox

Equip with **Q**. Hold **G** or **Gamepad Special Left** (View/Share) to raise guard. Release to return to the armed stance. On the greybox opponent’s light swing, raise guard just before contact and press heavy during its recoil. The counter works while the guard button is still held.

The placed **A11 First Opponent** in `L_Greybox` starts in stationary hit practice. Its **Enemy → Exchange → Prevent Defeat** setting keeps it at 1 HP so every subsequent hit can still play its reaction. Clear that setting to test defeat. To resume the combo drill, select that actor in the level, enable **Enemy → Exchange → Engage Players**, and start PIE.

## Tune and replay

Open `/Game/AME/Engineer/Data/DA_EngineerMoveset` and expand **Guard**. Stop PIE before editing, save the data asset and start a fresh greybox run. The initial deflect window is 0.16 seconds from guard press. A held block passes 5% of incoming damage. A successful deflect opens the attacker for 1.25 seconds. The 130 cm close-range confirmation applies to that same opponent at the matching counterattack’s blade notify, with clear line of sight.

The four guard montage references supply the authored start, loop, hit and release sequences. The equipped idle, walk and jog continue evaluating underneath. The final layer in `ABP_EngineerArms` blends local rotations from each upper arm through the fingers. Both clavicles, the head, spine, pelvis and feet come from the equipped cycle. **Guard Overlay Moving Weight** on the moveset controls the authored arm influence at walking and jogging speed. The initial value is 0.68. For an unguarded, nonlethal melee hit, **Directional Hit Reaction Montages** supplies the stagger in the engineer’s contact-facing frame, with daggers equipped or sheathed. **Front Hit Reaction Montage** provides the fallback.

The greybox opponent uses three separate animations. The **Light Combo** array on `BP_A11MeleeOpponent` stores the original clip, its contact time and the time to join the next clip. Values are in source seconds. The clips play at their authored rate. The final step runs through recovery.

| Swing | Contact in clip | Join next clip | Contact from combo start |
| --- | ---: | ---: | ---: |
| Attack1_1 | 0.158 s | 0.233 s | 0.158 s |
| Attack1_2 | 0.083 s | 0.300 s | 0.317 s |
| Attack1_3 | 0.375 s | End | 0.908 s |

Each swing tests range, facing, visibility and guard at its own contact. The deflect window begins on a fresh guard press. Holding guard through the full combo blocks all three for 2.25 HP total. A deflect plays `Defense_Broken` on the attacker, cancels the rest of the chain and opens the heavy counter. A clean contact deals 15 damage and starts or retriggers the engineer’s front stagger. **Light Hit Recovery Seconds** on the moveset sets the brief movement and input commitment after a clean light hit. Its initial value is 0.10 seconds. Press and hold guard during recoil to raise it as soon as recovery ends. Releasing during recoil clears that request. Deflect timing uses the original press time. A fresh press after the first contact can deflect the second swing. Holding guard early after the second hit blocks the third for chip. Full-length recoil continues to apply to a heavy hit.

For hitstop, knockback and the stationary contact drill, see [Greybox game-feel review](game-feel.md).
