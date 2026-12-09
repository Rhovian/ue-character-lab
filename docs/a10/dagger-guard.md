# Dagger guard in the greybox

Equip with **Q**. Hold **G** or **Gamepad Special Left** (View/Share) to raise guard. Release to return to the armed stance. On the greybox opponent’s light swing, raise guard just before contact and press heavy during its recoil. The counter works while the guard button is still held.

The placed **Melee Opponent** in `L_Greybox` starts in stationary hit practice. While combat is being tuned, health stops at 1 for every character so each further hit can still play its reaction. Press **\\** during play to test defeat and **[** to resume the combo drill; see [the first opponent](../a11/first-opponent.md).

## Tune and replay

Open `/Game/AME/Engineer/Data/DA_EngineerMoveset` and expand **Guard**. Its **Guard** struct holds the deflect window, chip fraction, opening duration and arc that the shared melee component resolves. The arc is 90 degrees to either side of the engineer's facing, the same as the opponent's, so a hit from behind lands clean through a raised guard. Stop PIE before editing, save the data asset and start a fresh greybox run. The initial deflect window is 0.16 seconds from guard press. A held block passes 5% of incoming damage. A successful deflect opens the attacker for 1.25 seconds. The 130 cm close-range confirmation applies to that same opponent at the matching counterattack’s blade notify, with clear line of sight.

**Guard Clips** on the moveset supplies the authored start, loop, hit and release montages. The shared melee component runs the phases. The equipped idle, walk and jog continue evaluating underneath. The final layer in `ABP_EngineerArms` blends local rotations from each upper arm through the fingers. Both clavicles, the head, spine, pelvis and feet come from the equipped cycle. **Guard Overlay Moving Weight** on the moveset controls the authored arm influence at walking and jogging speed. The initial value is 0.68. For an unguarded, nonlethal melee hit, `/Game/AME/Engineer/Data/DA_EngineerHitReactions` supplies the stagger in the engineer’s contact-facing frame, with daggers equipped or sheathed. Its **Directional** clips give the direction and **Front** the fallback. The set is named in **Reactions** on the melee component in `BP_Engineer_CMC`.

The greybox opponent throws three light swings from `/Game/AME/Enemy/DA_MeleeOpponentMoveset`, chained on the same press buffer as the engineer's. Blade window and join times are in montage seconds, and the montages play at their authored rate. The final step runs through recovery.

| Swing | Blade window | Join next swing |
| --- | ---: | ---: |
| Light 1, right dagger | 0.135 to 0.243 s | 0.233 s |
| Light 2, left dagger | 0.025 to 0.170 s | 0.300 s |
| Light 3, right dagger | 0.310 to 0.490 s | End |

A queued swing also waits for the outgoing blade window to close. Each swing lands only where its blade trace reaches, and the guard is resolved at that contact. The deflect window begins on a fresh guard press. Holding guard through the full combo blocks all three for 2.25 HP total. A deflect plays `Defense_Broken` on the attacker, cancels the rest of the chain and opens the heavy counter. A clean contact deals 15 damage and starts or retriggers the engineer’s front stagger. A clean hit commits the engineer for the whole reaction, the same as it does the opponent: the contact rules' **Light Reaction Seconds** is zero. Set it above zero in `/Game/AME/Core/Combat/DA_ContactRules` to release every character early from a light hit. A guard press during a light reaction still raises the guard as the reaction ends.

For hitstop, knockback and the stationary contact drill, see [Greybox game-feel review](game-feel.md).
