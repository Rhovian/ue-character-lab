# Greybox game-feel review

## Keyboard movement

Move to walk. Hold either Shift key to jog and release it to walk again. For a run, tap Shift briefly and press it a second time within 0.28 seconds. You can release Shift once moving. Stopping movement ends the run. With daggers drawn, running requests a sheath and the sprint gait takes over once the weapons are stowed.

In free movement the engineer faces the direction of travel. Press Q with a target in view to lock on; attacks start only while locked. Walking and jogging now strafe around that target. Double-tap Shift to break lock and run freely, or press Q again to unlock at the current walk or jog and put the daggers away. A swing or a reaction in play finishes first, and a second Q before they are away locks again with them drawn. A lock lost to range, sight or a defeated target leaves them drawn. Locking on during a run returns to a strafe walk, or a strafe jog if Shift is held.

Drawing the daggers leads to the original authored ready idle, `TwinDaggers_Idle`. **Use Full Body Armed Idle** is enabled and **Armed Idle Weight** is 1.0. The separate standing leg and forward-walk-arm overrides are disabled.

An attack that finishes at rest returns to the authored ready idle, `TwinDaggers_Idle`. Buffered lights continue the combo before returning to ready. Grounded walking or jogging selects a separate idle for the next stop. As the character slows, `TwinDaggers_General_Idle` blends in from the spine through the hands. At rest the upper body is 50% General Idle and 50% GASP, with GASP driving the pelvis and legs. This works for both free movement and lock-on strafing. An attack’s root motion does not select the movement-stop idle.

For an attack-to-walk check, lock on and hold A through a single light, then repeat with D. Compare with letting the attack settle into ready idle before pressing the same key. Watch the hands and feet through the first sideways stride. Releasing the key during the committed swing should finish in the ready pose.

Set **Locomotion Stop Idle Sequence** and **Locomotion Stop Idle Upper Body Weight** on a weapon stance to use this split. An empty sequence keeps the regular equipped idle for both cases. In PIE, draw, walk and release movement. Then attack from the stopped pose and let the attack finish.

Lock-on keeps the player facing the selected enemy through grounded movement, swings, combo joins and recovery. Releasing lock returns facing to free combat. Free attacks retain their authored travel and facing, including on hit.

Enable **Align Locked Forward Motion** on a move with a frontal advancing strike. The dagger set uses it on light 3. During a frontal lock it keeps the lunge’s signed forward advance on the live line to the target. The defender’s knockback still uses the attacker and defender positions at contact. The moveset's **Strike Distance** stops every attack clip's own advance that far from the locked target, centre to centre, so the blade arrives at the body and the attacker's arm does not pass the defender's shoulder. The dagger set uses 90 cm: its shortest strike reaches 82 cm ahead of the attacker and the capsule it has to touch is 34 cm wide. Zero leaves every advance as authored. To check a new set, start face-to-face at melee range and play the entire combo without repositioning either pawn between hits. Check the finisher against a floor line, then repeat from a flank and without lock.

For equipped walking, **Armed Walk Blend Space** selects the eight in-place `TwinDaggers_Walk_*_Loop` clips by travel relative to facing. Backward occupies both ends of the angle range. **Armed Walk Blend Scale** is 0.50 for daggers and defaults to 1 for other sets. The half-weight layer runs from the spine through the hands. GASP drives the lower body. The separate locked arm overlay is off. In PIE, press X to draw and let the transition settle. Walk freely, then press Q to lock and check all eight directions. Holding Shift hands off to jog.


## Dagger contact

Use the stationary **Melee Opponent** in `L_Greybox`. Nobody can be defeated while combat is being tuned. Keep the same starting range, facing and camera for each comparison.

Open the project's contact rules, `/Game/AME/Core/Combat/DA_ContactRules`, and expand **Light** and **Heavy**. Hitstop holds the two characters’ animation clocks on every confirmed melee contact. Knockback moves the grounded target away through Character Movement. The requested distance is the open-floor distance. Collision and floor support determine the actual travel. Standing and moving heavies share the heavy settings.

| Move | Hitstop | Open-floor peak travel | Heading from strike | Travel time |
| --- | ---: | ---: | ---: | ---: |
| Light 1 | 0.03 s | 50 cm | Away from attacker | 1.167 s |
| Light 2 | 0.03 s | 55 cm | Away from attacker | 1.167 s |
| Light 3 | 0.03 s | 500 cm | Away from attacker | 2.067 s |
| Unmapped light | 0.035 s | 16 cm | Away from attacker | 0.12 s |
| Standing or jogging heavy | 0.065 s | 26 cm | Away from attacker | 0.12 s |

In **Light Chain**, open the step’s **Impact Response** to edit **Distance Cm**, **Duration Seconds**, **Travel Curve** or **Turn to Attacker on Impact**. Save the response, then replay all three hits from the same starting marks. Duplicate a shared response before tuning one move independently. [Bringing another melee animation set into gameplay](melee-movesets.md)

The three editable float curves in `/Game/AME/Combat/Curves` come from the corresponding weapon-pack **Root** hit clips. Sample the root’s horizontal travel along the dominant recoil axis, divide time by the clip duration and displacement by peak travel. The curve value is cumulative position. A descending tail moves the capsule back from its peak as the feet settle. The opponent plays the paired **Inplace** pose while Character Movement carries its capsule. Walls and ledges limit travel. A later connected hit takes over the current shove.

The first two distances leave room for the follow-up. The finisher scales the authored backwards skid to five metres at its peak. On a clean melee hit the defender starts recoiling in the facing they held at contact. The third light begins turning the opponent toward the attacker on impact. The opening lights turn during recovery. The player keeps camera control.

1. Miss once, then land the same light. Watch the blade and both silhouettes at the instant of contact. If the reaction begins before the blade arrives, inspect the blade sockets, live notify window and actual trace before changing the pose or adding a camera effect.
2. Compare a light, the three buffered lights, a standing heavy and the forward jogging heavy. Judge the hold at contact separately from subsequent separation. The next light should still plausibly reach. The heavy should read as heavier even with the sound muted.
3. Back the opponent against a wall. Reactions should still register when displacement is obstructed. Circle around them and repeat from the other side. Check that neither capsule passes through the other.
4. Replay at 1 HP. Compare a clean hit, a miss, and, with a guard-capable opponent, a block and deflect. Each should be distinguishable. Record the move, range, outcome, control changed and what the player saw. Keep accepted timings as the comparison for the next pass.

For an authored weapon montage, set **Blade Start** and **Blade End** in its **AME Blade Motion** metadata to sockets on the striking weapon. Light two uses the left dagger. To diagnose a missed follow-up, check whether the montage played, then compare that dagger’s path with the target capsule during its blade notify.

In **Directional** on the opponent’s hit reaction set, the pack’s `Hit_R` travels left, `Hit_L` travels right, `Hit_B` travels forward and `Hit_F` travels backward. The **Named** StaggerBack entry supplies `Large_Hit` for backward recoil. Try Light 1 from the front and rear, then from both sides. Check that each clip and the grounded capsule travel in the same direction relative to the defender at impact. From behind, the target should travel forward. From each flank, it should travel away from that flank. [Melee moveset authoring](melee-movesets.md)

## Sound and camera

`DA_ContactRules` holds the feel of every melee contact in the project: **Light** and **Heavy** for a clean contact and **Outcomes** for how a blocked or deflected contact departs from it. `/Game/AME/Combat/Data/DA_DaggerContact` holds only the dagger's sounds, its contact effect and its [blade trail](../core/melee-core.md#blade-trail). The same rules play whoever swings and whoever is struck, so the engineer hears and feels the opponent's hits too. See [Shared melee core](../core/melee-core.md). The mono cues live in `/Game/AME/Combat/Audio` and use the project's spatial attenuation. Every cue is cut from free Fab packs: the swing from Whoosh SFX Pack Lite, and the body hits, kick thuds, block and parry layers, draw and stow from 80 Sword & Gun Sounds. Each wave in the `Swing`, `Hit`, `Kick`, `Blocked`, `Parry` and `Stance` folders is a mono copy trimmed so it is within 3 dB of its loudest point about 10 ms after it starts, since the pack files open with silence or a slow build, and the copies in one slot are matched in loudness. A cue with several waves picks one at random, never the same twice running, at a pitch between 0.97 and 1.04. The heavy kick plays 8% lower. The cue's layer volume sets how loud the slot is: 0.92 for a light hit, 1 for a blocked light, 1 and 0.3 for the blocked heavy's two layers, 0.92 and 0.78 for the heavy hit's two layers, and 1, 1.25 and 0.5 for the parry's clash, ring and armour, so the contacts step up in that order. The pack folders and these copies are not version controlled.

| Event | What to listen and look for |
| --- | --- |
| Miss | A quiet whoosh, `SC_Dagger_Swing`, and a steel-white ribbon behind each moving blade, both from 0.1 s before the live window opens, so the whoosh peaks as the blade arrives. The ribbon lasts until the window closes. The view stays steady. |
| Light hit | Whoosh, one of two blade-into-body sounds (`SC_Dagger_Light`) at the blade hit point, and a small kick on the attacker's camera. Each connected combo step gets one contact. |
| Standing or moving heavy | The light hit's sound with a cut into the body layered over it (`SC_Dagger_Heavy`), and a stronger camera kick. A heavy counter uses the same response. |
| A kick lands | A low thud (`SC_Kick_Light`, `SC_Kick_Heavy`) in place of the blade's sound. The kick's live window names `DA_KickContact` in its **Contact** field; that asset is the dagger's apart from its clean sounds, so a blocked or parried kick is unchanged. |
| A swing is blocked | A steel clang in place of the contact sound. A blocked light (`SC_Dagger_BlockedLight`) picks a single clash or a blade snapping. A blocked heavy (`SC_Dagger_BlockedHeavy`) plays the same, with a quiet hit on armour under it for depth. The dagger's **Outcome Sounds** hold the two cues. In the contact rules, the **Blocked** outcome's **Feedback Scale** sets the share of the clean hit's camera kick, contact effect and rumble, initially 0.8. Its **Knockback Scale** sets the share of its knockback, initially 0.5, and **Hitstop Scale** starts at 1. Enable **Guard Everything** on the greybox opponent to test the engineer's swings, or hold guard against its combo. |
| A swing is deflected | The parry. `SC_Dagger_Parry` plays three layers at once: a metallic clash on the contact, a brighter ring that blooms about 0.1 s later and rings out for most of a second, and the blocked heavy's hit on armour underneath for depth. The ring is the loudest of the three. The earlier three-layer `SC_Dagger_Deflect` is still in the folder. The dagger's **Deflected** outcome names the cue and the spark burst `NS_DaggerDeflect` in `/Game/AME/Combat/FX`: a project copy of the VFX pack's metal impact with the smoke removed and the sparks gone within 0.4 s, which carries its own flash of light. In the contact rules, the **Deflected** outcome sets feedback to 2 and a 4° camera punch, and times the beat. Both fighters freeze whole for 0.08 s, about the length of the flash. On release the attacker's recoil plays at full speed and each slides 15 cm from the other. A tenth of a second later, with the attacker visibly thrown open, the two play at a quarter speed for 0.2 s. |
| Draw and stow | A blade drawn from its sheath as the first dagger reaches the hand, and a slide ending in a clack as the last one is seated. Each is a Play Sound notify on `AM_Engineer_Draw` and `AM_Engineer_Stow`. |
| Engineer blocks or deflects | The same clang for a block and the same parry cue for a timed deflect. Press **[** during play to have the greybox opponent attack when testing defense. |

The starting shake strengths are **0.65** for lights and **1.2** for heavies, with a 0.14 s decay. Set either move's strength to zero to mute its kick. For a quick comparison during PIE, enter `ame.Contact.CameraShakeScale 0` in the console and restore it with `ame.Contact.CameraShakeScale 1`. The setting applies to the local view. Audio, hitstop, and knockback have independent controls. Clear an individual sound field to silence that cue.

AME plays impact presentation after gameplay confirms the outcome. ACF's collision manager also attempts its generic effects lookup and can log a missing effects dispatcher in the greybox. Keep these cues on the AME outcome path if a dispatcher is added later.

## Contact effect and rumble

A contact's effects spawn at the contact point and throw off it: back along the weapon toward its wielder for a hit on a body, and at the attacking blade for a block or a deflect. A clean hit's point is where the blade meets the body: the nearest point on the collision bodies of the defender's visible meshes, each at its bone's pose, so it lands on the limb or torso that was struck. A block's or a deflect's point is where the blades meet, on the defender's guarding blade. The effects come from the Niagara VFX pack. A hit plays `NS_Blood_Splat_Cone` and `NS_Blood_Splat_2D`; a kick plays `NS_Impact_Fabric`; a block plays a metal impact, a default impact, `NS_Sparks_05` and `NS_Flare_02`; a deflect plays the same two impacts with blue sparks and `NS_Flare_01`. The two impacts and the blue sparks are project copies in `/Game/AME/Combat/FX` (`NS_Dagger_ImpactMetal`, `NS_Dagger_ImpactDefault`, `NS_Dagger_SparksBlue`) with the pack's smoke and debris emitters removed. `NS_DaggerContact` and `NS_DaggerDeflect` are no longer used. The dagger asset holds its **Contact Effects**, a list played together, each with its own **Size**, **Rotation** and **Seconds**; the one there now is at size 4, which fits that asset. An outcome's own **Effects** list replaces it for that outcome. The contact rules hold the light and heavy scale on top of that. Light uses 0.8 scale and heavy uses 1.2. The sprite lifetimes range from 85 to 150 ms. Its project material, `M_DaggerContact`, compensates for camera exposure to keep the small flecks visible under the greybox sun. The camera, sound, hitstop and shove are tuned separately.

**Rumble Intensity** in the contact rules controls a 65 ms pulse on the local player's controller, for the attacker and the defender alike. A light contact starts at 0.18 intensity and a heavy at 0.32. A block scales that by 0.8 and a timed deflect by 1.3. The player's force-feedback setting applies. Those are provisional levels for a physical controller playtest.

**Manual review circuit**

1. Start in stationary practice. Swing once out of range, then connect with a single light. Look for the contact accent at the blade. An empty swing gives you the swish alone.
2. Chain the three lights, then compare the standing and forward jogging heavies. Watch for an accent that hangs over the following strike, shake that loses the target, or a shove that puts the next strike out of reach.
3. In the PIE console, set `ame.Contact.VFXScale 0` to isolate the sound and camera. Set `ame.Contact.CameraShakeScale 0`, `ame.Contact.ForceFeedbackScale 0`, `ame.Contact.SoundScale 0`, `ame.Contact.TrailScale 0` or `ame.Contact.HitstopScale 0` to isolate individual layers. These settings default to `1`. Restore each after comparison.
4. With a controller, compare a light to a heavy. For defense, press **[** during play so the opponent attacks. Hold guard for the block, then time a fresh guard press for a deflect. Compare the two pulses against their sounds. Turn **Engage Players** off again for stationary practice.

## Combat tuning panel

**Window > Combat Tuning** (or the `AME.Tune.Panel` console command) opens a dockable panel for judging contacts during a play session. Press **;** during play to free the mouse for the panel while the game keeps its keys, and **;** again to give the mouse back. Playing in a separate window beside the editor also works.

| Part | What it does | Key during play |
| --- | --- | --- |
| Pause / resume | Pauses and resumes the game. | **P** |
| Step a frame | While paused, runs one frame. | |
| 1 x, 0.5 x, 0.25 x, 0.1 x | Sets how fast the game runs. The key steps through them. | **O** |
| Attacks you, Attack type, Guards, Nobody defeated | The opponent's existing practice switches. | **[** **=** **]** **\\** |
| Parries | The opponent holds guard and deflects every strike it guards, whenever the guard went up, so the parry plays on demand. | **'** |
| Sounds, effects and feel | Shows a weapon's contact asset or the contact rules for editing in place. A contact reads them as it lands, so a change shows on the next one. Save the asset afterwards as usual; the editor does not save during play. | |

The keys run the `AME.Tune.Pause`, `AME.Tune.Speed`, `AME.Tune.Mouse` and `AME.Opponent.Parry` console commands; `AME.Tune.Step` is the panel's frame step. A practice switch lasts until the editor closes.

## Capturing an exchange

`scripts/unreal/capture_exchange.py` plays an exchange in its own PIE session and records every frame, for looking at a contact without playing it. Close any running PIE first.

```sh
scripts/editor-py scripts/unreal/capture_exchange.py hit block miss taken guard deflect
uv run python scripts/unreal/summarize_exchange.py runs/exchanges/<session> --sheets
```

The engineer's takes press the real keys: `hit`, `block` against a guarding opponent, and `miss` from out of reach. The opponent's takes switch its practice attacks on: `taken`, `guard` with the guard held, and `deflect`, which presses guard half a deflect window before the contact and needs `guard` or `taken` earlier in the same command to learn when that is. The game runs at a fixed 60 frames a second (`--fps`), so each frame is what a 60 Hz player sees.

Each take folder holds `frames.json` and two pictures per frame: `side_*.png` from a fixed camera on one flank (`--side -1` for the other) and `view_*.png` from the player's camera, shake and punch included. The summary prints when the swing started and connected, how long each fighter was frozen and slowed, when and how far each moved, and what the camera did. `--sheets` writes `sheet_side.png` and `sheet_view.png`, sixteen frames around the contact. `--console "ame.Contact.HitstopScale 0"` runs a console command first, for comparing a take with a layer off. `--viewport-shot 4` also saves the real viewport four frames after each contact.

`--sound` records what the game plays into `sound.wav` in each take folder. Those takes run in real time and take no pictures. The recording holds only the stretches where something was playing, so it gives each outcome's level, length and tone and not its timing.

The player-view pictures draw the sky black while the camera punch is changing the field of view. That is the capture, not the game: the viewport shot shows the sky as it is.

A freeze lasts whole frames and rounds up. At 60 frames a second the 0.03 s light freeze holds the contact pose for two frames after the contact frame, 0.033 s, the 0.065 s heavy freeze for four, 0.067 s, and the 0.08 s parry freeze for five, 0.083 s. A value over 0.033 s holds a third frame.

## Questions for later passes

| When reviewing | What to look at or try |
| --- | --- |
| Hit readability and weight | Inspect anticipation, the contact silhouette, recoil, follow-through, overshoot and easing. Frame-step both characters. Check weapon reach, feet and root motion. Try a small local pose accent or squash/stretch only if it fits the rig and art direction. |
| Impact feedback | Compare the existing contact sound and camera kick together and separately. Check rapid combo repetition and mix level over footsteps. Verify that the Niagara accent stays on contact. Judge rumble strength on hardware and consider adaptive triggers for a distinct action. |
| Input and commitment | Sample input just before, during and after recovery. Each distinct light press can reserve one remaining swing in the three-part combo. Three early taps can request the full chain. Holding the button requests one swing. An interruption clears the queued presses. Check which actions can cancel which phase, whether an unintended button press queues another swing, and when movement returns. |
| Ground movement and targeting | From idle, jog, sprint and lock-on, check acceleration, braking, friction, momentum through transitions, turn rate, stick dead zones and response curves. Try aim assist or magnetism only if an intentional swing repeatedly misses a readable target. |
| Camera | Track a moving target, reverse direction and back into a wall. Inspect lead, damping, sensitivity, collision and lock-on framing. Check for overshoot or camera movement that obscures a contact. |
| Jump and traversal | Try a just-late takeoff and a just-early landing press for coyote time and jump buffering. Compare tap and hold height, air control, apex gravity and fast fall. Check corner correction, ledge forgiveness, steps and slopes against real greybox geometry. |
| Animation and body contact | Check the visible engineer as well as the driving mannequin. Inspect motion matching, authored root motion, procedural layers, IK and foot planting against the actual capsule trajectory. Consider ragdoll or active ragdoll when a fall, heavy collision or defeat calls for it. |

Use these questions when the corresponding action is on the table. Repeat the accepted unarmed and dagger locomotion checks if a later change affects movement. A passing timing trace establishes what ran. The playtest decides whether it feels right.
