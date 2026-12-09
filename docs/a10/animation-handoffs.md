# Authored animation handoffs in CharacterLab

For a new stance set, start with the gameplay pawn, the visible character and a normal-speed take. Name the movement the player should see at each contact and the bones that should still come from locomotion. The source montage, socket attachment, arm return, stance state and montage removal can all change on different frames.

## Record a comparable take

With the CharacterLab editor open and regular PIE stopped, run from its checkout. The lead owns the editor slot. These commands start a fresh PIE session, activate the pawn's native toggle ability twice, sample through the outgoing fades, and end their own session.

```sh
scripts/editor-py scripts/unreal/capture_stance_transition.py idle --yaw 110
scripts/editor-py scripts/unreal/capture_stance_transition.py jog --start-xy -5500 -1100 --lead 0.9
scripts/editor-py scripts/unreal/capture_stance_transition.py jog --start-xy -5500 -1100 --lead 1.2
```

The XY coordinates select open ground in `L_Greybox`. Choose open ground for the current map. Use the same leads, camera facing and pawn for before/after comparisons. The lead gives two different starting points in the stride. Motion matching can vary across runs, so use the recorded speed and poses to interpret differences. Finish with the ordinary gameplay input in lit PIE.

Takes go into `runs/stance-transitions/` in the editor checkout. Compare the paths printed by the recorder.

```sh
uv run python scripts/unreal/summarize_stance_transition.py BEFORE.json AFTER.json --bone hand_l --bone foot_r
```

Each evaluated frame records game time, montage position, stance state, actual weapon sockets, the separation of the projected held and sheathed weapon origins in centimeters, the per-arm destination flags, and component-space bone transforms as `[x, y, z, qx, qy, qz, qw]`. Translation is in centimeters. The three pose samples have different meanings.

| Sample | What it answers |
| --- | --- |
| Input | What did the main animation graph supply to the source mesh's post-process graph on this evaluation? Includes any full-body montage on the main graph. |
| Source | What did the composed gameplay skeleton actually output? Includes project baseline corrections and weapon layers. A standing gait preview or a separately replayed run cannot supply the same stride sample. |
| Visible | What happened to the bone on the displayed character after retarget and grip? Compare within this skeleton across takes. Different proportions and local axes make raw cross-skeleton distances misleading. |

Use repeated `--bone source=visible` arguments when the rigs use different names. The default samples shoulders, arms, hands, hips and feet on the current compatible rigs. To investigate a chain, include its parent. For example, measure the shoulder position relative to the chest as well as the wrist's motion in component space. A true destination flag is the request for a blend. The measured bone motion shows when that blend actually settles.

## Find the layer responsible

| What the player sees | Comparison to make |
| --- | --- |
| Shoulder turns at stow end | Follow both clavicles through the last socket change, the fade and the first settled frames. Compare visible orientation and shoulder-to-chest travel. |
| Foot rotates into place or slides | Check angular speed and translation separately. A foot can face the correct way and still travel because its pelvis is turning. |
| Running arm dives into or leaves a reach too quickly | Compare gait-to-source arm angle at contact and several frames on either side. Check the visible hand's speed at two stride phases. Verify the torso still follows GASP. |
| Weapon jumps as it attaches | Check both socket names and the projected hand/stow mount transforms on the same frame. Consecutive weapon positions include the motion of the character during that frame. |
| A large blend-time change looks identical | Check whether the value reaches the instance, whether it changes the output of that branch, and whether a later layer replaces it. A longer timer alone establishes only the first link. |

Keep the accepted asset or revision available for rollback. Record the hypothesis, the observed difference, what remained within the approved baseline, and the player's verdict. Keep slow motion and frame stepping for locating the event. Judge the feel at gameplay speed.

## Attack recovery into movement

On the stance asset, **Idle Departure Seconds** controls how quickly the ready pose gives way to locomotion once grounded movement resumes. The dagger default is 0.24 seconds. **Armed Idle Return Seconds** controls the separate return from an attack. The optional **Locomotion Stop Idle Sequence** supplies the idle reached after moving.

For a new set, lock on in the greybox, hold left through a single light and keep holding until the strafe settles. Repeat holding right. Then attack from rest, wait for the ready pose, and press a lateral direction. The held-input take exposes a break in stride during the montage fade. The delayed-input take isolates departure from the ready pose. Also release movement during the swing and check that the ready pose settles at rest.

## Plug in another set

1. Create or duplicate an `AMEWeaponStanceData` asset in project-owned content. Supply the draw, stow and looping armed idle montages for the source gameplay skeleton and its slot. Set the gait weights or optional jog blend space to match the desired locomotion. Duplicate shared montages before changing their blend settings when the old set must keep its existing timing.
2. Assign the weapon mesh, per-hand sockets, local mount transforms and grip post-process class. Set each transfer time in game seconds at the montage's configured rate. Check contact again if the clip or play rate changes. The same times drive gameplay attachment and the arm handoff.
3. For a moving draw back into GASP, **Moving Draw Follow Through Seconds** is additional authored time after each hand's draw contact. Zero starts the return at contact. The dagger set uses **0.12 s**. The existing Dead Blending duration is preserved. The setting affects the moving arm layer. Standing draw has zero gait influence and stow uses its own contacts.
4. Assign the stance on the pawn's **Weapon Stance** component. In **Window → AME → Animation Transitions**, pick the same stance in the asset field to preview or edit its montage settings. Each workbench take uses the stance assigned to its standalone preview pawn. Normal moving takes use the recorder or gameplay PIE.
5. On the visible character's retarget Anim Blueprint, keep **Character Retargeter** and its unarmed idle profile for the baseline. Set **Default Equipped Retargeter** for ordinary equipped poses. When this rig needs different alignment for a set, name the stance’s **Equipped Pose Profile** and add the matching key and rig asset to **Equipped Retargeter By Profile**. Drafts and variants with the same key use the same alignment. An empty or unmapped key uses the rig’s default. The shared source graph and other characters' choices stay independent. A new visible rig needs its own compatible retarget, grip and mounts. If sockets or grip classes differ, use a stance variant referencing the same source montages.
6. Replay standing draw/stow at two facings, moving draw/stow at two stride phases, and automatic stow into sprint. Check both contacts and both settled states. Preserve the previous set and switch back to it once to verify isolation.

This interface covers the existing two-hand weapon transfers on the GASP CMC source skeleton. A different source skeleton needs corresponding slots and bone masks. A two-handed shared prop, a new contact sequence, or a different action may need different attachment semantics. The same diagnostic workflow still applies. The Grip and Jog Pose authoring panels currently target the Mechanic Girl review assets.

The set interface was exercised on Mechanic Girl with a disposable alternate stance. It used the root-motion-source version of the draw in the same slot, a 0.34 s left contact, 0.04 s follow-through and a different equipped retarget profile. The ordinary dagger stance then resolved its original montage and equipped retargeter in a fresh PIE session. A new visible skeleton still needs its own review.

## What went wrong in the dagger case

The earlier session contains three instructive results.

- The agent verified that the last authored frame played and automatic sprint resumed, then reported the shoulder handoff fixed. Those checks exercise clip playback and gameplay state. Neither measures what happens to the visible shoulder on the intervening frames.
- The user tried a five-second arm return and still saw the snap. Separate captures showed a chest timer could change the spine output. The useful next question was which chain still displaced the visible hand or shoulder. Continuing to tune separate duration controls cost iterations.
- The direct shoulder match measured under 0.5 mm of release shift at two facings while the hands moved farther from the sheath mounts. The player rejected it. A single joint target can pass while the kinetic chain loses its contact.

The accepted setup kept a live GASP destination in the final moving pose, used the two sheath contacts to settle the standing chest and pelvis, and returned each arm independently. Sampling beyond montage removal exposed a brief return of the armed idle torso that a clip-only check had missed. The result was accepted in normal-speed PIE. These observations identify errors in the investigation and its acceptance criteria. The transcript does not isolate model family or reasoning effort as their cause.
