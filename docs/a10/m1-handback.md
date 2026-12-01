# A10 #12 M1 implementation and editor queue

Status: offline implementation bound to the final Core #16 API (`c19cb91`). **M1 is not accepted.** No Unreal build,
asset authoring, input-device test, damage/defeat test, replication session or operator playtest has run.
Dispatch base: `745d3fc`, branch `pkg/a10/12-engineer-combat`; target `mechanic-girl-stand-in`.

## Source behavior

`Source/AME/Combat` adds `UAMEEngineerLightAttack` and `UAMEEngineerHeavyAttack`. Both use the same
server-only GAS path, `InstancedPerActor`, and the ASC's montage task. The owning client may request
activation; server termination policy prevents client-side cancellation of attack commitment. Authority
revalidates setup and `CanAttack`. A single blade component serializes light/heavy until completion or
interruption. Each activation commits GAS costs/cooldowns, if configured, before starting playback.

`UAMEEngineerMoveset` holds each move's montage, damage, startup, active duration, minimum recovery,
blade sockets, sweep radius and outgoing block chip fraction (default 0.05). Montage time defines a half-open
active interval, `[startup, startup + active)`.
The montage's remainder is recovery and must meet the configured minimum. M1 accepts one linear,
unit-rate `DefaultSlot` montage with root motion disabled. This is a proposed in-place placeholder default;
bounded movement/warping needs a later implementation and runtime evidence before enabling root motion.
There are no chains, buffering, defense, openings, dodge, lock-on or finisher rules in this milestone.

`UAMEBladeTraceComponent` reuses ACF 4.6 `UACMCollisionManagerComponent` sweeps and its per-trace per-swing
ignore list. It sets one trace, disables ACF auto-damage even when inherited Blueprint defaults request it,
and forwards only authority-observed active-window hits to Core via `UAMEGameplayLibrary::ApplyDamage`.
It traces Pawn object types.
The hidden `ACharacter::GetMesh()` must be the ASC actor-info skeletal mesh, have valid blade sockets and
always refresh its pose/bones with update-rate optimization disabled. Collision-master tick prerequisites place sweeps after pose/window evaluation.
Closing a window, interruption and end-play prevent further damage. A skipped active interval produces no
catch-up damage, and a timeline rewind does not reopen a window. Attack completion releases the blade session;
GAS's task restores montage/root-motion state. CMC and GASP assets are not edited.

## Core dependency: final API confirmed, merge/build pending

A10 is bound to the lead-relayed Core #16 API at `c19cb91`, in `Core/AMEGameplayLibrary.h`:

```cpp
static bool CanAttack(UAbilitySystemComponent* SourceASC);
static bool ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction);
```

The blade component calls `CanAttack` on authority before attack activation and each valid trace hit, then
calls `ApplyDamage(SourceASC, Hit, Move.Damage, bHeavySwing, Move.BlockChipFraction)`. Core validates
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
`GameplayTags`, `GameplayTasks`, `CollisionsManager`. The A10 branch intentionally excludes Core: the
lead must merge Core #16 before this dependent branch can build. Do not merge Core into this PR branch.
Opening tags are `State.Combat.Opening.HeavyPunish` / `State.Combat.Opening.LightPunish`; M2 use is deferred.

## Asset reservations requested (no binaries authored)

Reserve these exact paths before the lead authors them; names below are requests, not acquired locks:

| Package path | Purpose |
| --- | --- |
| `/Game/AME/Engineer/BP_Engineer_CMC` | Child of `/Game/Blueprints/SandboxCharacter_CMC`, original ABP and visual copy preserved |
| `/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay` | Copy of UEFN mannequin skeletal mesh; add mesh-only blade sockets without changing the shared skeleton |
| `/Game/AME/Engineer/Data/DA_EngineerMoveset` | Native moveset data asset |
| `/Game/AME/Combat/Animation/AM_Engineer_Light_M1` | In-place UEFN-compatible light montage on DefaultSlot |
| `/Game/AME/Combat/Animation/AM_Engineer_Heavy_M1` | In-place UEFN-compatible heavy montage on DefaultSlot |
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

Prerequisites: Core #16 implementation landed with the relayed API and module dependencies; frozen A10 SHA
and asset reservations recorded; eligible cross-family review; exclusive editor slot
and lead-verified LFS backup. Use the editor-session branch/handback procedure. Only the lead performs these steps.

1. Fully restart/build via the README procedure, record SHA and complete build output. Stop on failure;
   confirm AME loads before dependent asset work. Do not use hot reload/Live Coding.
2. Create the reserved child, duplicate the hidden UEFN mesh, and add mesh-only `dagger_base`/`dagger_tip`
   sockets on the right-hand bone. Begin with a 25 cm blade span along the hand's actual held-blade axis;
   inspect the transform visually. Keep the original UEFN skeleton and GASP ABP. Select the copied hidden
   mesh on the child, set its visibility-based tick option to Always Tick Pose And Refresh Bones, and disable
   Enable Update Rate Optimizations on that mesh template.
3. Add one blade component and one Core `UAMEAbilitySystemComponent` to the child template. Assign the
   moveset on the blade component template, not on a placed instance (`EditDefaultsOnly`). Configure the ASC
   `StartupAbilities` with `UAMEEngineerLightAttack` and `UAMEEngineerHeavyAttack`, engineer `TeamId` 0.
   Core initializes actor info and grants on authority; `AAMEGameMode` hosts the collision master.
   Keep Mechanic Girl as the visual copy. Do not adopt an ACF character/movement/damage handler.
4. Author two readable, skeleton-compatible in-place montages. Use one `DefaultSlot`, rate scale 1, no
   section links/loops, no root motion, and no notify which starts a separate trace/damage path. Set light
   damage/startup/active/minimum recovery to 20 / 0.15 / 0.12 / 0.30; heavy to 40 / 0.30 / 0.18 / 0.50.
   Set both moves' block chip fractions to 0.05 (operator ruling); existing assets must be updated explicitly.
   The actual montage remainder is recovery. Ensure blend-out starts after the active window ends.
   These timings/damage are provisional operator-tuning values, not accepted balance.
5. Core routes the separate input context to the same GAS classes for keyboard/mouse and gamepad. Propose
   left/right mouse and gamepad X/Y as M1-only defaults; resolve existing GASP conflicts in Core before use.
   The AI fixture calls the same ASC activation functions without a player input path.
6. Create the passive target fixture with Core health 100, `TeamId` 1 and a Pawn-object collision primitive;
   use Core's defeat event/tag, and instrument event counts without introducing another health model. Do not author A11 AI.
   Capture default/property exports and actual animation source paths, mesh/socket transforms and input bindings.

Bound the build with the existing editor script timeout. Bound asset inspection/authoring to 30 minutes;
hand back unfinished work instead of leaving an unrecorded dirty session. Save only reserved assets after
LFS checks, commit named paths on the session branch, record SHA/paths and LFS result, and return the editor
session handback to A10. Any new API or property needed beyond the audit below needs its own stub/metadata audit.

Misconfiguration diagnostics: `LogAMECombat` emits Warning for missing blade/moveset, incorrect ASC mesh,
missing blade sockets, invalid trace radius/window, slot/rate/section/root-motion mismatch, hidden mesh tick/URO
configuration or missing collision master. It includes owner and light/heavy classification. Normal busy,
Core disabled/defeated, GAS activation/commit and Core damage rejections use Verbose; enable the category
with `log LogAMECombat Verbose` for these checks. Core remains responsible for damage/chip validation.
Use owned fixture defaults only to exercise one failure at a time, confirm the stated cause appears and no
attack starts, then restore the prior default before saving. Runtime diagnostics are not offline-verified.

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

## Audit of requested writes and APIs

Read-only audit source: `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, UE 5.8 headers
under `/Users/Shared/Epic Games/UE_5.8/Engine`, and installed ACF 4.6 source. This handback supplies **manual
editor steps**, not a Python script; there are no unaudited `unreal.*` calls to execute.

| Write / API | Audit and editability |
| --- | --- |
| Hidden mesh visibility-based tick option | Stub `SkinnedMeshComponent.visibility_based_anim_tick_option` read/write; native `SkinnedMeshComponent.h` UPROPERTY `EditAnywhere`, so template and instance permitted. Request template only. |
| Hidden mesh URO flag | Stub `enable_update_rate_optimizations` read/write; native SkinnedMeshComponent.h UPROPERTY `EditAnywhere`, so template and instance permitted. Request template false, with the always-refresh tick option. |
| Blade `Moveset` assignment | New A10 header explicitly `EditDefaultsOnly`; template only. Regenerate stub after build before any Python use. |
| Moveset light/heavy fields | New A10 headers explicitly `EditAnywhere`; asset editor data, not placed-actor instance writes. |
| Montage slot, section links, length | Stub `AnimMontage.slot_anim_tracks` editor property is read/write, native `SlotAnimTracks` BlueprintReadOnly and `CompositeSections` plain UPROPERTY; use Montage Editor UI, no direct Python/instance writes. `CompositeSection.next_section_name` is read-only in stub. |
| Montage rate | Inherited `AnimationAsset.rate_scale` editor property read/write; use asset defaults, not instance edits. |
| Root-motion setting | Stub `AnimSequence.enable_root_motion` editor property read/write, native `AnimSequence.h` asset setting. Use only owned duplicates/new assets; never disable it in a purchased/GASP source. M1 rejects a montage whose segments report root motion. |
| Blade sockets | Stub `SkeletalMeshSocket.socket_name` and `bone_name` are read-only. Use Skeletal Mesh Editor mesh-only socket authoring on the reserved copy; no Python direct writes and no shared skeleton save. Relative transforms are editor properties. |
| ACF trace setup | Source/public header exposes `SetupCollisionManager`, `SetTraceConfig`, `StartSingleTrace`, `StopSingleTrace`; source `UpdateCollisions` owns dedup and `bAutoApplyDamage` gates TakeDamage. C++ uses these calls and protected flags; no Python property mutation is requested. |
| GAS activation/playback | Local UE 5.8 `AbilitySystemComponent_Abilities.cpp` TryActivateAbility checks locally before server forwarding; authoritative recheck retained. `AbilityTask_PlayMontageAndWait.h` signature/delegates audited. It supplies montage replication/cancellation through ASC; runtime observer proof remains required. |
| Core ASC, input and training target state | Final API is agreed at Core c19cb91; native declarations/stub are not present on A10's base. Audit Core's final property metadata and regenerate the stub after build before authoring those defaults. Do not guess instance health writes. |

All Blueprint/component creation and save steps use the editor UI. If the lead converts these steps to a
script, audit each exact Python API against the regenerated local stub and each write against property flags
before running it; this manual audit is not authorization to invent Python calls.
