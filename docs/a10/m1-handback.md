# A10 #12 M1 implementation and editor queue

Status: offline implementation against a proposed Core adapter. **M1 is not accepted.** No Unreal build,
asset authoring, input-device test, damage/defeat test, replication session or operator playtest has run.
Dispatch base: `745d3fc`, branch `pkg/a10/12-engineer-combat`; target `mechanic-girl-stand-in`.

## Source behavior

`Source/AME/Combat` adds `UAMEEngineerLightAttack` and `UAMEEngineerHeavyAttack`. Both use the same
server-only GAS path, `InstancedPerActor`, and the ASC's montage task. The owning client may request
activation; server termination policy prevents client-side cancellation of attack commitment. Authority
revalidates setup and `CanAttack`. A single blade component serializes light/heavy until completion or
interruption. Each activation commits GAS costs/cooldowns, if configured, before starting playback.

`UAMEEngineerMoveset` holds each move's montage, damage, startup, active duration, minimum recovery,
blade sockets and sweep radius. Montage time defines a half-open active interval, `[startup, startup + active)`.
The montage's remainder is recovery and must meet the configured minimum. M1 accepts one linear,
unit-rate `DefaultSlot` montage with root motion disabled. This is a proposed in-place placeholder default;
bounded movement/warping needs a later implementation and runtime evidence before enabling root motion.
There are no chains, buffering, defense, openings, dodge, lock-on or finisher rules in this milestone.

`UAMEBladeTraceComponent` reuses ACF 4.6 `UACMCollisionManagerComponent` sweeps and its per-trace per-swing
ignore list. It sets one trace, disables ACF auto-damage even when inherited Blueprint defaults request it,
and forwards only authority-observed active-window hits to the damage adapter. It traces Pawn object types.
The hidden `ACharacter::GetMesh()` must be the ASC actor-info skeletal mesh, have valid blade sockets and
always refresh its pose/bones. Collision-master tick prerequisites place sweeps after pose/window evaluation.
Closing a window, interruption and end-play prevent further damage. A skipped active interval produces no
catch-up damage, and a timeline rewind does not reopen a window. Attack completion releases the blade session;
GAS's task restores montage/root-motion state. CMC and GASP assets are not edited.

## Core dependency: agreement still required

The lead owns shared ASC initialization/replication, health/max-health, GAS damage and exactly-once defeat,
controller/input routing, and module declarations. No A10 health, tags or damage GameplayEffects are invented.

A rebindable `UAMECombatDamageAdapter` component exposes:

- `CanAttack(SourceASC)`: query authoritative shared GAS state, reject defeated/disabled sources.
- `ApplyHit(SourceASC, Hit, Damage, bHeavy)`: call the shared authoritative damage entry; validate target/team,
  update GAS health once, and orchestrate exactly-once defeat through Core. `bHeavy` is classification only;
  M1 does not implement a heavy finisher.

The base adapter returns false for both. Until the lead agrees the contract and A10 binds it, **attacks fail
closed and cannot damage anything**. Implement the agreed adapter in A10 without introducing Core files.
Human and AI must receive the same two native ability classes, granted on the server; callers use
`TryActivateAbilityByClass` on the same ASC. The ASC and its owner must replicate, actor info must be refreshed
on possession/replication, and the ASC must use the hidden mannequin mesh for montage playback.

The lead must add public AME module dependencies `GameplayAbilities`, `GameplayTags`, `GameplayTasks`,
`CollisionsManager` in its coordinated shared build change. `UACMCollisionsMasterComponent` belongs on the
lead's game mode. Source does not build on the dispatch base without those dependency declarations.
Do not merge the dependent A10 change before Core. Proposed opening tags remain deferred to M2/Core.

## Asset reservations requested (no binaries authored)

Reserve these exact paths before the lead authors them; names below are requests, not acquired locks:

| Package path | Purpose |
| --- | --- |
| `/Game/AME/Engineer/BP_Engineer_CMC` | Child of `/Game/Blueprints/SandboxCharacter_CMC`, original ABP and visual copy preserved |
| `/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay` | Copy of UEFN mannequin skeletal mesh; add mesh-only blade sockets without changing the shared skeleton |
| `/Game/AME/Engineer/Data/DA_EngineerMoveset` | Native moveset data asset |
| `/Game/AME/Combat/Animation/AM_Engineer_Light_M1` | In-place UEFN-compatible light montage on DefaultSlot |
| `/Game/AME/Combat/Animation/AM_Engineer_Heavy_M1` | In-place UEFN-compatible heavy montage on DefaultSlot |
| `/Game/AME/Combat/Fixtures/BP_EngineerDamageAdapter_M1` | A10 adapter to the agreed Core damage entry |
| `/Game/AME/Combat/Fixtures/BP_TrainingTarget_M1` | Passive fixture with shared Core ASC/health, no A11 pawn/AI |
| `/Game/AME/Engineer/Input/IA_EngineerLight` | Digital action, triggered once per press |
| `/Game/AME/Engineer/Input/IA_EngineerHeavy` | Digital action, triggered once per press |
| `/Game/AME/Engineer/Input/IMC_EngineerCombat` | Separate context; input routing owned by Core |

Each package path corresponds to `Content/<path after /Game/>.uasset`. No `.umap` or external-actor writes
are requested. Use transient PIE targets or unsaved owned test actors; permanent combat-zone placements need
an additional exact external-actor reservation and lead-owned level save. Preserve `DefaultLevel`.
If suitable attack sequences require retargeting/duplication, reserve their exact new paths before saving;
none were identified by an offline filename search. Do not use the spike jump loop as proof of melee feel.

## Lead queue A10-M1-01: build and author fixtures

Prerequisites: agreed Core adapter/input API implemented, Core landed and A10 updated, module dependencies
added; frozen A10 SHA and asset reservations recorded; eligible cross-family review; exclusive editor slot
and lead-verified LFS backup. Use the editor-session branch/handback procedure. Only the lead performs these steps.

1. Fully restart/build via the README procedure, record SHA and complete build output. Stop on failure;
   confirm AME loads before dependent asset work. Do not use hot reload/Live Coding.
2. Create the reserved child, duplicate the hidden UEFN mesh, and add mesh-only `dagger_base`/`dagger_tip`
   sockets on the right-hand bone. Begin with a 25 cm blade span along the hand's actual held-blade axis;
   inspect the transform visually. Keep the original UEFN skeleton and GASP ABP. Select the copied hidden
   mesh on the child and set its visibility-based tick option to Always Tick Pose And Refresh Bones.
3. Add one blade component and the agreed Core ASC/adapter components to the child template. Assign the
   moveset on the blade component template, not on a placed instance (`EditDefaultsOnly`). Core initializes
   actor info, grants both native abilities and sets up the game-mode collision master. Keep Mechanic Girl
   as the visual copy. Do not adopt an ACF character/movement/damage handler.
4. Author two readable, skeleton-compatible in-place montages. Use one `DefaultSlot`, rate scale 1, no
   section links/loops, no root motion, and no notify which starts a separate trace/damage path. Set light
   damage/startup/active/minimum recovery to 20 / 0.15 / 0.12 / 0.30; heavy to 40 / 0.30 / 0.18 / 0.50.
   The actual montage remainder is recovery. Ensure blend-out starts after the active window ends.
   These timings/damage are provisional operator-tuning values, not accepted balance.
5. Core routes the separate input context to the same GAS classes for keyboard/mouse and gamepad. Propose
   left/right mouse and gamepad X/Y as M1-only defaults; resolve existing GASP conflicts in Core before use.
   The AI fixture calls the same ASC activation functions without a player input path.
6. Create the passive target fixture with Core health 100 and a Pawn-object collision primitive; use Core's
   defeat event/tag, and instrument event counts without introducing another health model. Do not author A11 AI.
   Capture default/property exports and actual animation source paths, mesh/socket transforms and input bindings.

Bound the build with the existing editor script timeout. Bound asset inspection/authoring to 30 minutes;
hand back unfinished work instead of leaving an unrecorded dirty session. Save only reserved assets after
LFS checks, commit named paths on the session branch, record SHA/paths and LFS result, and return the editor
session handback to A10. Any new API or property needed beyond the audit below needs its own stub/metadata audit.

## Lead queue A10-M1-02: runtime and operator exchange

Prerequisites: successful build/fixture authoring, recorded tuning assets and Core contract. Run in
`/Game/AME/Test/L_Greybox`, preserving the baseline map. Use one listen server plus one owning client and
an observer if available; record exact process/net roles. Limit each run to two minutes and always stop PIE.

1. With both input devices, press light/heavy separately. Observe readable startup, active and recovery;
   held input must not retrigger through recovery. Press the other attack during recovery: no overlap/queue.
2. Move a target into the blade during startup, active and recovery in separate exchanges. Only the active
   window damages. Hold the blade through the same target for multiple active frames: one health decrease.
   Swing again after recovery: one more decrease. Sweep two eligible targets: each can take one hit.
3. From health 100: five light exchanges or three heavy exchanges defeat once (assuming Core clamps at zero).
   Damage after defeat produces no second defeat. Record server and observer health/defeat event counts.
   Interrupt/cancel or destroy the attacker mid-window; no later damage. Run a whiff, then repeat a valid swing
   to check cleanup. On an AI-controlled copy, activate the exact same native ability and verify the same damage.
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

## Audit of requested writes and APIs

Read-only audit source: `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, UE 5.8 headers
under `/Users/Shared/Epic Games/UE_5.8/Engine`, and installed ACF 4.6 source. This handback supplies **manual
editor steps**, not a Python script; there are no unaudited `unreal.*` calls to execute.

| Write / API | Audit and editability |
| --- | --- |
| Hidden mesh visibility-based tick option | Stub `SkinnedMeshComponent.visibility_based_anim_tick_option` read/write; native `SkinnedMeshComponent.h` UPROPERTY `EditAnywhere`, so template and instance permitted. Request template only. |
| Blade `Moveset` assignment | New A10 header explicitly `EditDefaultsOnly`; template only. Regenerate stub after build before any Python use. |
| Moveset light/heavy fields | New A10 headers explicitly `EditAnywhere`; asset editor data, not placed-actor instance writes. |
| Montage slot, section links, length | Stub `AnimMontage.slot_anim_tracks` editor property is read/write, native `SlotAnimTracks` BlueprintReadOnly and `CompositeSections` plain UPROPERTY; use Montage Editor UI, no direct Python/instance writes. `CompositeSection.next_section_name` is read-only in stub. |
| Montage rate | Inherited `AnimationAsset.rate_scale` editor property read/write; use asset defaults, not instance edits. |
| Root-motion setting | Stub `AnimSequence.enable_root_motion` editor property read/write, native `AnimSequence.h` asset setting. Use only owned duplicates/new assets; never disable it in a purchased/GASP source. M1 rejects a montage whose segments report root motion. |
| Blade sockets | Stub `SkeletalMeshSocket.socket_name` and `bone_name` are read-only. Use Skeletal Mesh Editor mesh-only socket authoring on the reserved copy; no Python direct writes and no shared skeleton save. Relative transforms are editor properties. |
| ACF trace setup | Source/public header exposes `SetupCollisionManager`, `SetTraceConfig`, `StartSingleTrace`, `StopSingleTrace`; source `UpdateCollisions` owns dedup and `bAutoApplyDamage` gates TakeDamage. C++ uses these calls and protected flags; no Python property mutation is requested. |
| GAS activation/playback | Local UE 5.8 `AbilitySystemComponent_Abilities.cpp` TryActivateAbility checks locally before server forwarding; authoritative recheck retained. `AbilityTask_PlayMontageAndWait.h` signature/delegates audited. It supplies montage replication/cancellation through ASC; runtime observer proof remains required. |
| Core ASC, input and training target state | No agreed classes/properties exist on this base. Blocked; lead must publish/audit them before authoring, not guess names or directly edit instance health. |

All Blueprint/component creation and save steps use the editor UI. If the lead converts these steps to a
script, audit each exact Python API against the regenerated local stub and each write against property flags
before running it; this manual audit is not authorization to invent Python calls.
