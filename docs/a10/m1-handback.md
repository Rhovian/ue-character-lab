# A10 #12 M1 implementation and editor queue

Status: integration `78c9437` builds green per lead; its regenerated stub includes AME. **M1 is not accepted.**
Asset authoring, input-device test, damage/defeat test, replication and operator playtest remain pending.
Original dispatch base: `745d3fc`; target `mechanic-girl-stand-in`. Non-animation slot branch:
`editor/a10/m1-assets`, based on `78c9437`. Run `scripts/editor-py scripts/m1/a10_assets.py` (lead only);
see [the full script/API audit and one manual socket step](m1-assets-audit.md). Montages stay deferred. After the lead reported the missing visual in session 2c6812e, rerun with
`--engineer-only` to set the inherited VisualOverride slot to BP_MechanicGirl; only the engineer Blueprint saves.

## Source behavior

`Source/AME/Combat` adds `UAMEEngineerLightAttack` and `UAMEEngineerHeavyAttack`. Both use the same
server-initiated GAS path, `InstancedPerActor`, and the ASC's montage task. The owning client plays
the server-approved montage for CMC movement prediction. Authority owns costs, hits and termination and
revalidates setup and `CanAttack`. A single blade component serializes light/heavy until completion or
interruption. Each activation commits GAS costs/cooldowns, if configured, before starting playback.

`UAMEEngineerMoveset` holds each move's montage, damage, blade sockets, sweep radius and outgoing block
chip fraction (default 0.05). Startup, blade-live interval and recovery are authored on the montage:
`UAMEBladeWindowNotifyState` (editor name **AME Blade Live Window**) starts/stops the ACF trace through
`NotifyBegin` / `NotifyEnd`. Montage tail after that state is recovery until GAS completion. There are no
startup/active/minimum-recovery fields or sampled timing helper.
CMC applies authored translation and rotation from the linear `DefaultSlot` montage at full translation scale.
The swing holds locomotion and facing through blend-out and also supports legacy in-place clips. The original handback covered single swings. The standing/walking three-hit light combo and its input
buffer are documented in the [gameplay review](animation-iteration.md#gameplay-review). The operator brought single-target
lock-on forward for the first exchange. See [the lock-on playtest](#lock-on-playtest).

`UAMEBladeTraceComponent` reuses ACF 4.6 blade sweeps and its per-trace per-swing ignore list. It disables
ACF auto-damage even when inherited Blueprint defaults request it, and forwards authority-observed live
trace hits to Core. Native notify callbacks accept only the authoritative hidden mannequin and the captured
active GAS montage; visual-copy, preview, client and unrelated animation callbacks cannot start gameplay
traces. Ability completion/interruption and end-play also stop traces, even if a notify end is missed.

The montage must contain exactly one directly authored native blade window, with queued dispatch,
no LOD/request filtering, dedicated-server triggering enabled and follower triggering disabled. This uses
UE's queued notify lifecycle for crossed intervals instead of sampling the current montage position. The
collision master waits for the hidden mesh tick. Without physics blending, queued callbacks and refreshed
sockets precede sweeps; physics blending dispatches in EndPhysics and may shift the window one frame later.
UE queues an interval crossed inside one update and starts its state; a notify-end callback retires it on a
subsequent notify update. Frame-rate quantization and refreshed-pose sweeps are therefore part of the lead's
hitch test, not an offline claim of continuous collision coverage. ACF's first sweep remains a current-pose
sweep; it cannot reconstruct unsampled intermediate blade poses. No project catch-up damage is synthesized.
The hidden mesh must always refresh bones and disable update-rate optimization. CMC, GASP assets and ABP
remain intact; GAS task completion restores montage/root-motion state.

## Core dependency: merged and integration built; asset/runtime work pending

A10 uses `Core/AMEGameplayLibrary.h` from Core #17, merged at `9212b89` (implementation initially
`eab5eff`; `c19cb91` was the earlier documentation-only API clarification):

```cpp
static bool CanAttack(UAbilitySystemComponent* SourceASC);
static bool ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction);
```

The blade component calls `CanAttack` on authority before attack activation; each live trace hit calls `ApplyDamage(SourceASC, Hit, Move.Damage, bHeavySwing, Move.BlockChipFraction)`. Core validates
source/target authority, team, live state and tuning, applies its GAS effect, clamps health and latches defeat.
No extra damage adapter component or Blueprint is required.
No A10 health, tags, damage effects or Core files are added. Both moves snapshot chip tuning from the data
asset with the rest of the move at activation. Core alone rejects invalid damage/chip at hit application.
The operator ruled neutral-block chip at 5%; the default is 0.05 and remains asset-tunable. Core owns its
matching API default; A10 passes its move value explicitly. M1 implements neither blocking input nor
opening application/consumption; a Core blocking-tag fixture can exercise the shared chip seam.

Human and AI receive the same two native ability classes in Core ASC `StartupAbilities`, granted on authority.
The ASC and owner must replicate; Core initializes/refreshes actor info using the hidden mannequin mesh.
Core's explicit `UAMEAbilitySystemComponent::Find(Actor)` supports the Blueprint engineer without a native
ability-system interface. A10 continues using the explicit ASC passed by GAS. Core `CanAttack` may query
replicated state on clients; A10 still permits local activation forwarding and performs full server validation.
Core emits `OnDefeated` once on authority; observers verify replicated attributes/tags, not a duplicate delegate.

Core owns controller/input routing and the game mode's `UACMCollisionsMasterComponent`. It references A10's
Engineer/Input assets below. Core's final contract includes public module dependencies `GameplayAbilities`,
`GameplayTags`, `GameplayTasks`, `CollisionsManager`. Core #17 merged at `9212b89`; the lead reports combined Core/A10/A20 integration `78c9437` built green.
The current editor-slot branch is based on that integration. Runtime/operator checks are still pending.
Opening tags are `State.Combat.Opening.HeavyPunish` / `State.Combat.Opening.LightPunish`; M2 use is deferred.

## Asset reservations requested (no binaries authored)

Reserve these exact paths before the lead authors them; names below are requests, not acquired locks:

| Package path | Purpose |
| --- | --- |
| `/Game/AME/Engineer/BP_Engineer_CMC` | Child of `/Game/Blueprints/SandboxCharacter_CMC`, original ABP and visual copy preserved |
| `/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay` | Copy of UEFN mannequin skeletal mesh; add mesh-only blade sockets without changing the shared skeleton |
| `/Game/AME/Engineer/Data/DA_EngineerMoveset` | Native moveset data asset |
| `/Game/AME/Combat/Animation/AM_Engineer_Light_M1` | UEFN-compatible light montage on DefaultSlot |
| `/Game/AME/Combat/Animation/AM_Engineer_Heavy_M1` | UEFN-compatible heavy montage on DefaultSlot |
| `/Game/AME/Combat/Fixtures/BP_TrainingTarget_M1` | Passive fixture with shared Core ASC/health, no A11 pawn/AI |
| `/Game/AME/Engineer/Input/IA_EngineerLight` | Digital action, triggered once per press |
| `/Game/AME/Engineer/Input/IA_EngineerHeavy` | Digital action, triggered once per press |
| `/Game/AME/Engineer/Input/IMC_EngineerCombat` | Separate context; input routing owned by Core |

Each package path corresponds to `Content/<path after /Game/>.uasset`. No `.umap` or external-actor writes
are requested. Use transient PIE targets or unsaved owned test actors; permanent combat-zone placements need
an additional exact external-actor reservation and lead-owned level save. Preserve `DefaultLevel`.
If suitable attack sequences require retargeting/duplication, reserve their exact new paths before saving;
none were identified by an offline filename search. Do not use the spike jump loop as proof of melee feel.

## Lead queue A10-M1-01: author non-animation assets, then defer montages

Prerequisites: green combined integration `78c9437` and regenerated AME stub; frozen editor-slot script SHA
and asset reservations recorded; eligible cross-family review; exclusive editor slot
and lead-verified LFS backup. Use the editor-session branch/handback procedure. Only the lead performs these steps.

1. The lead has built integration `78c9437` green. Confirm AME loads and run the non-animation script first,
   using [the audit/run handback](m1-assets-audit.md). Steps 2/3/5/6 below describe its target configuration;
   only mesh-only socket creation remains manual. Skip step 4 until the operator supplies animations.
2. Create the reserved child, duplicate the hidden UEFN mesh, and add mesh-only `dagger_base`/`dagger_tip`
   sockets on the right-hand bone. Begin with a 25 cm blade span along the hand's actual held-blade axis;
   inspect the transform visually. Keep the original UEFN skeleton and GASP ABP. Select the copied hidden
   mesh on the child, set its visibility-based tick option to Always Tick Pose And Refresh Bones, and disable
   Enable Update Rate Optimizations on that mesh template.
3. Add one blade component and one Core `UAMEAbilitySystemComponent` to the child template. Assign the
   moveset on the blade component template, not on a placed instance (`EditDefaultsOnly`). Configure the ASC
   `StartupAbilities` with `UAMEEngineerLightAttack` and `UAMEEngineerHeavyAttack`, engineer `TeamId` 0.
   Core initializes actor info and grants on authority; `AAMEGameMode` hosts the collision master.
   Use the inherited VisualOverride child-actor slot default BP_MechanicGirl, hiding only the master mesh. Do not adopt an ACF character/movement/damage handler.
4. Use the two full-length, skeleton-compatible root-motion clips at segment rate 0.9 on one `DefaultSlot`,
   montage rate scale 1, with unlinked sections and automatic blend-out starting at clip end. Keep exactly one
   **AME Blade Live Window** state directly on each montage's notify track **BladeLive**, as specified below.
   Do not add ACF collision notifies or another
   damage/trace path. Damage is light 20 / heavy 40; both move chip fractions are 0.05 (operator ruling).
   Startup/recovery are adjusted by moving/resizing the notify or editing montage length, never data timings.
   Ensure blend-out starts after the blade window. Existing assets need explicit notify/chip updates.
5. Core routes the separate input context to the same GAS classes for keyboard/mouse and gamepad. Propose
   left/right mouse and gamepad X/Y as M1-only defaults; resolve existing GASP conflicts in Core before use.
   The AI fixture calls the same ASC activation functions without a player input path.
6. Create the passive target fixture with Core health 100, `TeamId` 1 and a Pawn-object collision primitive;
   use Core's defeat event/tag, and instrument event counts without introducing another health model. Do not author A11 AI.
   Capture default/property exports and actual animation source paths, mesh/socket transforms and input bindings.

Exact M1 notify authoring requests (seconds, montage-local time, unit playback rate):

| Reserved montage | Notify class / track | Begin | End (duration) | Initial montage length / recovery tail |
| --- | --- | --- | --- | --- |
| `/Game/AME/Combat/Animation/AM_Engineer_Light_M1` | `/Script/AME.AMEBladeWindowNotifyState` / `BladeLive` | 0.15 | 0.27 (0.12) | 0.57 / 0.30 |
| `/Game/AME/Combat/Animation/AM_Engineer_Heavy_M1` | `/Script/AME.AMEBladeWindowNotifyState` / `BladeLive` | 0.30 | 0.48 (0.18) | 0.98 / 0.50 |

Use Montage Tick Type **Queued**, Notify Filter Type **No Filtering**,
Can Be Filtered Via Request **false**, Trigger On Dedicated Server **true**, Trigger On Follower **false**.
Use trigger weight threshold 0.00001 (`ZERO_ANIMWEIGHT_THRESH`); validation accepts finite 0 through that
value and rejects higher thresholds that can silently suppress delivery. Ensure the montage is visibly
weighted by the active interval. Notify Trigger Chance is ignored by UE for notify states and is not validated.
These placements/recovery lengths are initial feel proposals; only the 5% chip value is operator-ruled.
Record actual notify start/end offsets, track, class, filter flags and montage blend/length in properties.json.
Changing a notify's position/duration changes startup/active/recovery without recompiling. No notify Blueprint
asset is needed; save only the two reserved montage .uassets and other already reserved owned assets.

Bound the build with the existing editor script timeout. Bound asset inspection/authoring to 30 minutes;
hand back unfinished work instead of leaving an unrecorded dirty session. Save only reserved assets after
LFS checks, commit named paths on the session branch, record SHA/paths and LFS result, and return the editor
session handback to A10. Any new API or property needed beyond the audit below needs its own stub/metadata audit.

Misconfiguration diagnostics: `LogAMECombat` emits Warning for missing blade/moveset, incorrect ASC mesh,
missing blade sockets, invalid trace radius/notify placement or flags, slot/rate/section/root-motion mismatch,
hidden mesh tick/URO
configuration or missing collision master. It includes owner and light/heavy classification. Normal busy,
Core disabled/defeated, GAS activation/commit and Core damage rejections use Verbose; enable the category
with `log LogAMECombat Verbose` for these checks. Core remains responsible for damage/chip validation.
Use owned fixture defaults only to exercise one failure at a time, confirm the stated cause appears and no
attack starts, then restore the prior default before saving. Specifically set Can Be Filtered Via Request
true and Trigger Weight Threshold 1.0 in separate trials: each must name that setting in its warning and
reject activation; restore false and 0.00001 afterward. Runtime diagnostics are not offline-verified.

## Lead queue A10-M1-02: runtime and operator exchange

Prerequisites: successful build/fixture authoring, recorded tuning assets and Core contract. Run in
`/Game/AME/Test/L_Greybox`, preserving the baseline map. Use one listen server plus one owning client and
an observer if available; record exact process/net roles. Limit each run to two minutes and always stop PIE.

1. With both input devices, press light/heavy separately. Observe readable startup, active and recovery;
   held input must not retrigger through recovery. Press the other attack during recovery: no overlap/queue.
   Compare idle and held lateral input on the floor, at the target and against a blocking wall. Check capsule
   travel, facing and visible foot contact through GAS completion, including the 0.25 s blend-out. Repeat while
   strafing and turning the camera. Hold and release movement across completion and interruption, and verify
   the remote owner and authority agree. Confirm both 0.9× segments and the visible-hand dagger grip.
2. Move a target into the blade during startup, active and recovery in separate exchanges. Only the active
   window damages. Hold the blade through the same target for multiple active frames: one health decrease.
   Swing again after recovery: one more decrease. Sweep two eligible targets: each can take one hit.
   With LogAMECombat Verbose, verify one Blade notify begin and one end per uninterrupted swing; start must
   not repeat every active frame. Verify observer/Mechanic Girl copies do not produce authoritative begins.
   Hitch regression: use PIE frame stepping with a recorded authority advance from light 0.14 to 0.34 and
   heavy 0.29 to 0.49, with a target overlapping the final refreshed blade pose. Both cross the live interval while
   the montage remains active. Alternatively cap authority at `t.MaxFPS 2` before activating each move and
   capture a first update spanning the notify interval but ending before montage completion; reset `t.MaxFPS 0`
   afterward. If the actual delta completes the whole montage, record that case separately and repeat with a
   shorter cap interval. Record actual delta/positions, begin/end log order and one health decrease; recovery
   updates must stop the trace and do no further damage. This is a requested lead-run check, not a passed test.
   A moving blade's entirely unsampled path is a separate low-frame-rate collision limitation; report it rather
   than claiming notify delivery reconstructs the animation between poses.
3. From health 100: five light exchanges or three heavy exchanges defeat once (assuming Core clamps at zero).
   Damage after defeat produces no second defeat. Record server health/defeat event counts and observer
   replicated health/State.Defeated.
   Interrupt/cancel or destroy the attacker mid-window; no later damage. Run a whiff, then repeat a valid swing
   to check cleanup. On an AI-controlled copy, activate the exact same native ability and verify the same damage.
   For the API seam fixture only, apply Core State.Blocking on authority and verify 1/2 chip damage for the
   default light/heavy, then remove the tag. This does not accept blocking gameplay or M2 defense.
4. Owning client requests an attack without supplying targets/damage; authority awards the hit. A non-owning
   client must not activate another pawn or award health/defeat. Observe matching montage and health on the
   other client. Record startup/end recovery and confirm no client termination shortens commitment.
5. After each attack and interruption, walk/run/sprint/crouch/traverse a LevelBlock_Traversable, inspect
   Mechanic Girl's pose and confirm the pawn still uses CharacterMovementComponent and SandboxCharacter_CMC_ABP.
   Also run the README DefaultLevel baseline smoke separately. Record pre-existing log errors separately.

Record `runs/a10-m1/build.log`, `properties.json`, `runtime.md`, and video/captures under `runs/a10-m1/`.
`runtime.md` must include tested SHA, Core dependency SHA, assets/tuning, role/device, expected/actual health,
defeat counts, each case's result, and observed CMC/ABP/pose. These are requested outputs, not existing evidence.
Operator signs off readability, hit feel and recovery on both devices, or records exact tuning adjustments and
repeats the exchange. A passing build/offline test does not accept M1. Stop PIE and remove only owned transient
fixtures; do not save the level or discard unrelated dirty assets.

## Mechanic Girl unarmed arm retarget

- Operator playtest, 2026-12-02. Passed unarmed idle while orbiting the camera and unarmed locomotion while running around.
- Lead verification. The idle correction followed the character at four headings. Its weight reached zero during walking and equipped idle and returned to full after stopping and stowing.
- Gameplay now references the approved equipped Retargeter and blends into it during draw and out during stow.
  See [the animation iteration guide](animation-iteration.md) for authoring, applying saved grips, and gameplay review.

## Mechanic Girl locomotion baseline

Operator playtest, 2026-12-05. Locomotion passed both unarmed and with daggers equipped. Use this version as the movement baseline when reviewing subsequent animation changes. The dagger stance uses 0.12 s of moving-draw follow-through per hand. See the [animation handoff workflow](animation-handoffs.md) for the comparison procedure.

## Lock-on playtest

Open `L_Greybox` and press **Play**. The saved **Dagger Training Target** stands three meters in front of **PlayerStart - GASP**. Stop and press Play again for a fresh 100 HP target after defeat. Its external actor package is `/Game/__ExternalActors__/AME/Test/L_Greybox/5/MV/60VWEPP3TGHDU3ANKDBYB3`.

Press **F** or **left-stick click** to acquire a visible hostile near the center of the camera. A white diamond marks the lock. Circle with lateral movement, approach for a moving heavy, or stop for a standing light. Press the same button to return to free control. Try this with the daggers both drawn and sheathed. Losing sight, exceeding retention range, target defeat, or a possession change releases the lock.

For remapping, edit `IA_EngineerLockOn` in `/Game/AME/Engineer/Input/IMC_EngineerCombat`. On `BP_Engineer_CMC → CombatLockOn`, the initial acquisition and retention ranges are 15 m and 18 m. Camera follow speed and pitch offset are editable there. GASP still supplies the stride and CMC turning. Attack montages keep their existing movement and facing commitment.

Lead PIE check, 2026-12-05, on the local editor checkout based on `b2a22baa` with the pending A10 changes. Circling at full lateral input reached 350 cm/s with daggers drawn and sheathed. A standing light took the target from 100 to 80 HP and a forward approach selected `AM_Engineer_MovingHeavy`. The owner, server, and observer agreed on the target and its release. UE asserted in `SceneViewport.cpp:196` as the multiplayer preview window closed after that check. The editor reopened and the DefaultLevel smoke passed with walk/jog/sprint at 200/500/700 cm/s, crouch, and hurdle traversal. Local evidence is under `runs/a10-lock-on/` in the lead workspace.

Operator playtest, 2026-12-05. Locked-on circling, character facing and camera tracking felt good against the passive training target.

## Audit of requested writes and APIs

Read-only audit source: `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, UE 5.8 headers
under `/Users/Shared/Epic Games/UE_5.8/Engine`, and installed ACF 4.6 source. The non-animation script and every call/write are audited in [m1-assets-audit.md](m1-assets-audit.md).
The following table also records the later manual montage authoring audit; no montage Python is requested.

| Write / API | Audit and editability |
| --- | --- |
| Hidden mesh visibility-based tick option | Stub `SkinnedMeshComponent.visibility_based_anim_tick_option` read/write; native `SkinnedMeshComponent.h` UPROPERTY `EditAnywhere`, so template and instance permitted. Request template only. |
| Hidden mesh URO flag | Stub `enable_update_rate_optimizations` read/write; native SkinnedMeshComponent.h UPROPERTY `EditAnywhere`, so template and instance permitted. Request template false, with the always-refresh tick option. |
| Blade `Moveset` assignment | New A10 header explicitly `EditDefaultsOnly`; template only. Regenerate stub after build before any Python use. |
| Moveset light/heavy fields | New A10 headers explicitly `EditAnywhere`; asset editor data, not placed-actor instance writes. |
| Montage slot, section links, length | Stub `AnimMontage.slot_anim_tracks` editor property is read/write, native `SlotAnimTracks` BlueprintReadOnly and `CompositeSections` plain UPROPERTY; use Montage Editor UI, no direct Python/instance writes. `CompositeSection.next_section_name` is read-only in stub. |
| Montage rate | Inherited `AnimationAsset.rate_scale` editor property read/write; use asset defaults, not instance edits. |
| Root-motion setting | Stub `AnimSequence.enable_root_motion` editor property read/write, native `AnimSequence.h` asset setting. Enable extraction on the owned sequences. The hidden mesh uses Root Motion From Montages Only. |
| Blade sockets | Stub `SkeletalMeshSocket.socket_name` and `bone_name` are read-only. Use Skeletal Mesh Editor mesh-only socket authoring on the reserved copy; no Python direct writes and no shared skeleton save. Relative transforms are editor properties. |
| Blade notify callbacks / event settings | UE 5.8 AnimNotifyState.h exposes the EventReference overloads used by the native class. AnimTypes.h declares MontageTickType, filter/request/server/follower/weight settings EditAnywhere/BlueprintReadWrite; the local stub lists corresponding AnimNotifyEvent properties read/write. Author times/duration and track in Montage Editor UI; no direct Duration property write or placed-instance edit. Regenerate stub after building the new native class before any Python use. |
| ACF trace setup | Source/public header exposes `SetupCollisionManager`, `SetTraceConfig`, `StartSingleTrace`, `StopSingleTrace`; source `UpdateCollisions` owns dedup and `bAutoApplyDamage` gates TakeDamage. C++ uses these calls and protected flags; no Python property mutation is requested. |
| GAS activation/playback | Local UE 5.8 `AbilitySystemComponent_Abilities.cpp` TryActivateAbility checks locally before server forwarding; authoritative recheck retained. `AbilityTask_PlayMontageAndWait.h` signature/delegates audited. It supplies montage replication/cancellation through ASC; runtime observer proof remains required. |
| Core ASC, input and training target state | Core #17 is merged at 9212b89 and included in green 78c9437; the regenerated stub and Core default flags are audited in m1-assets-audit.md. Do not guess instance health writes. |

Non-animation Blueprint/component creation and scoped saves use the tracked script. Later montage/notify
authoring remains an editor UI step. Any future Python extension needs a fresh exact API/property audit.
