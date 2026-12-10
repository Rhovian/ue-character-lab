# Mechanic Girl animation iteration

Use CharacterLab and the Mechanic Girl visual in `L_Greybox`. The `AMEAnimationEditor` C++ module supplies
the Grip panel and Animation Transitions. Gameplay uses the `AME` runtime module and the authored Unreal assets.

## Grip and dagger placement

1. Open `AME/MechanicGirl/Review/RTG_MechanicGirl_EquippedDraft` in the Content Browser and click **Grip** on the
   IK Retargeter toolbar. Use the viewport to zoom and orbit around the hands.
2. Start with **Idle** and select **Left hand** or **Right hand**. Type a curl adjustment in degrees and press
   **Enter**. Click a finger name to expose Roll, Pitch, and Yaw for its three joints. The curl is measured against
   the saved pose and returns to zero when you save the new pose.
3. Type **Dagger position** in centimeters and **Dagger rotation** in degrees. The position is relative to the
   hand socket. **Show axes** marks the selected joint or dagger in the viewport. Red is X or Roll, green is Y
   or Pitch, and blue is Z or Yaw. White marks the curl axes. The arrow beside a field restores its last saved
   value. Resetting a curl restores all three joint rotations for that finger.
4. Use **Jog** to check the same grip during movement. Switch back to **Idle** to pause.
   Press **Save Grip and Dagger Draft** to save the finger sequence and both dagger transforms together.
   Use the Retargeter's own **Save** button for edits to arm chains, goals, and wrist alignment.

The equipped **Idle** and **Jog** previews use captured gameplay source clips in `AME/MechanicGirl/Review`.
**Jog** captures the forward 500 cm/s gait. Equipped jogging uses the full-body GASP CMC motion in every
direction, with the equipped retarget profile, finger grip, and hand-mounted daggers. In
`DA_EngineerWeaponStance`, leave **Armed Jog Blend Space** empty and **Armed Walk Weight** and
**Armed Run Weight** at zero for this setup. **Armed Idle Weight** controls the standing dagger pose.
An authored dagger walk can be tuned separately when it is added.

Hold **Run** (**Left Shift** on keyboard) during jog to stow the daggers and enter the faster unarmed GASP gait.
GASP's sprint check waits for stow to complete. Use normal PIE to test directional jog, the Run input, and the return to idle.

### Review the optional forward jog overlay

Open **Jog Pose** in the Grip panel to tune the forward **General Run** loop with the dagger grip visible.
Use **Forward tilt** for the torso pitch. Negative values bring the torso more upright. Use **Left arm swing**
and **Right arm swing** to reduce how far each arm moves around its average pose. A value of 100% keeps the
source motion. Enter a value to update the draft in the viewport.

**Play Source** and **Play Draft** switch between the clips at the same playhead position. Use the arrow beside
a field to restore its original value. **Save Jog Pose Draft** saves the numbers and animation keys to
`AS_MechanicGirl_ForwardJogPoseDraft` in the review folder.

**Save & Apply to Gameplay** copies the nine edited upper-body tracks into
`AME/Combat/Animation/AS_Engineer_ForwardJog` and sets that clip as the forward sample in
`BS_Engineer_ArmedJog`. The dagger stance uses GASP directly with its **Armed Jog Blend Space** unset.

### Apply an approved grip to gameplay

With PIE stopped, the Niles lead runs the following from the editor checkout after saving the Grip draft and
verifying the configured LFS backup.

```sh
scripts/editor-py scripts/unreal/apply_mechanic_girl_grip.py
```

This copies changed finger tracks from `AS_MechanicGirl_DaggerGripDraft` into
`AME/Combat/Animation/AS_EngineerGrip`. It copies changed hand-mounted transforms from
`DA_MechanicGirl_DaggerMountDraft` into `AME/Engineer/Data/DA_EngineerWeaponStance`. The command verifies
that the runtime grip graph still reads that sequence for both hands and leaves stowed offsets and transfer
times as authored. Rerunning it against already matching assets reports that gameplay is current.

The gameplay Anim Blueprint `AME/MechanicGirl/ABP_MechanicGirlRetarget` resolves its equipped Retargeter
from the visible rig’s stance overrides and its default equipped Retargeter. Saving equipped arm and wrist edits in that Retargeter supplies the settings on the next PIE run.
The unarmed branch uses `RTG_UEFN_to_MechanicGirl` and the approved idle-specific arm profile in the Anim
Blueprint. The idle profile fades out as the character moves and fades back in at rest, with offsets following
the character's heading. Keep stance-specific arm edits in the corresponding profile or Retargeter.

## Draw and stow transitions

Use the [handoff workflow](animation-handoffs.md) for normal-speed PIE capture, moving draw follow-through, and adding a stance set or visible rig.

1. Stop any regular PIE session and open **Window → AME → Animation Transitions**. Choose **Draw** or **Stow**.
2. Set **Blend duration (s)** and **Blend curve**. Draw applies these to the outgoing draw montage and the incoming
   armed idle montage. Stow applies them to the stow montage's blend out. On Stow, **Start before clip end (s)**
   controls how far before the end of the clip the blend out begins. These controls tune the montage handoff.
3. Use **Play Draft** to run a fresh standalone PIE take with the current values. **Play Saved** runs the same take
   with the montage settings already saved. Each runs the native stance ability. Draft values are applied to
   temporary copies for that take.
4. Use **Inspect Handoff → Inspect Draft** or **Inspect Saved** to pause shortly before the handoff. Use
   **Step Frame**, **Pause / Resume**, **Half speed**, or **Side camera** to inspect the motion. **Reset Draft**
   reloads the saved blend for the selected transition. When the take passes, use **Save Blend to Montages**.
   **Draw** and **Stow** select the transition.

The stance component uses elapsed montage time and its play rate to ease between the full unarmed and equipped
Retargeter outputs. Time this blend to finish with the transfer montage. The source montage crossfades into the destination animation. Each hand's post-process grip eases
in at that dagger's hand contact and eases out at release. The dagger changes sockets at contact so the handle
stays fixed to the correct hand or stow mount.
At standing stow, the unarmed idle arm correction follows the outgoing montage fade.
During standing stow, the neck and head follow GASP. The chest and clavicles settle onto the live GASP pose
between the first and second dagger contacts. Each authored arm continues moving relative to its shoulder.
During a running draw or stow, the final animation layer takes only the upper arms and their descendants
from the composed stance pose. GASP supplies the rest of the body through the montage fade.
Standing stow eases the hips and legs onto live locomotion by the last dagger contact. Each stowing arm
returns independently at its own contact. Unreal's Dead Blending node carries its outgoing motion
into the live destination pose. During a jogging draw or stow the approach also blends from the
current stride. The stance asset's per-hand transfer times drive both socket attachment and these
handoffs. Review each hand at contact as well as the feet after the second dagger is stowed.
To check both paths, stow once at rest, then hold forward and press **X** to draw and stow during the same jog.

## Gameplay review

- Press **X** in normal PIE to draw or stow. Compare the whole pose through the transition, including shoulders,
  elbows, wrists, and fingers. Replay from different angles and watch the moment the destination idle takes over.
- Check both unarmed idle and locomotion. Then check equipped idle, jog, airborne motion, and attack for
  the same saved grip and expected arm profile. Check automatic stow and acceleration on **Run**. Watch for finger penetration, handle gaps, and movement after
  the montage hands off.
- With daggers drawn, tap **Left Mouse** or **gamepad X** while standing or walking. The first tap plays
  `TwinDaggers_Attack9_1`, an overhead cut. Tap during it for `Attack3`, a roundhouse kick, then during the kick
  for `Attack8`, a dash thrust.
  Holding the button plays one swing. Stop tapping to play the current swing’s recovery. With movement
  input held, the engineer resumes walking afterward. The opener allows up to 225 cm/s on the ground.
- In `DA_EngineerMoveset`, **Light Chain** lists the three swings in order. Each step's **Join Time** uses
  montage seconds (0.5 and 0.644 for this set). Every attack must be readable: each of these three lands 0.3 seconds
  or more after its own windup starts, at authored speed (0.33, 0.41 and 0.30 seconds). The strike windows and joins
  are provisional until the contact frames are set. The kick's strike window traces `kick_base_r` to `kick_tip_r`, the
  right shin and foot, in place of the daggers. A queued swing waits for the outgoing blade window and trace to close before it starts.
- **Heavy Chain** in `DA_EngineerMoveset` is `TwinDaggers_Attack1_3`, a scissor cut, `Attack5_3`, a double overhead chop, and
  `SPAttack2`, a leaping dagger cut followed by a kick. A heavy deals more, so each one's first strike lands a little
  later than any light's: 0.47, 0.53 and 0.67 seconds after its windup starts, against 0.41 for the slowest light. The
  first gets there by a slowed windup alone (`SetMontageWindup` in the animation authoring library plays the clip up to
  the windup's end at its own rate), so its strike keeps its speed. `SPAttack2`'s strikes are the operator's contact
  frames in the 120 fps clip, 73-76 and 103-106. A strike that is not a blade names its own trace on its
  **AME Blade Live Window**: **Trace Start** and **Trace End** are `kick_base_r` and `kick_tip_r` on both kicks.
  The other strike windows and the joins are provisional until the visual pass.
- Operator playtest, 2026-12-05. Both heavy clips are accepted. **Right Mouse** from rest plays
  `TwinDaggers_Attack10` through `AM_Engineer_Heavy_Attack10` at 0.90×. A forward jog selects
  `TwinDaggers_SPAttack3_1` through `AM_Engineer_MovingHeavy_SPAttack3_1` at 1.00×.
  Both use the native heavy ability path. Hit windows are provisional.
- Both clips carry the source daggers’ hand-relative motion from `ik_hand_l/r` onto the gameplay
  `weapon_l/r` tracks. **AME Blade Motion** metadata applies the deltas to the saved grip and selects
  the right-weapon sweep sockets. The previous assignments remain available as `AM_Engineer_Heavy`
  and `AM_Engineer_MovingHeavy` in the same folder.
- After adding an **AME Blade Live Window** to a project attack montage, run the editor-only
  **Configure Blade Window** function to set the queued, unfiltered notify flags required by combat.
- The temporary camera fill used for grip review expires when PIE stops.
- The editor and runtime code live in `Source/AMEAnimationEditor/` and `Source/AME/Combat/` respectively.
  The lead uses `scripts/editor.sh restart` after C++ edits. Use Unreal asset APIs for authoring and
  Python for asset transfer or verification. Gameplay runs through the native classes and Anim Blueprints.
