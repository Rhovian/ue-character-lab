# A00: baseline, decisions and ownership

**Status:** 2026-11-30. Open questions and remaining work are tracked on the [A00 map](https://github.com/Rhovian/ue-character-lab/issues/1).
**Phase:** Exploration (Project AME ROADMAP §0). Gameplay is prototyped here in greybox; the island stays in ue-forest.

Facts in §1–3 were initially observed on disk. The default visual and §5 verification results incorporate
the lead's live-editor observations and the operator's locomotion check on 2026-11-30.

## 1. Environment

- UE 5.8.4 (CL 58902052) at `/Users/Shared/Epic Games/UE_5.8`, macOS on an M2 Max. CharacterLab targets Metal SM5
  and SM6. ue-forest already builds C++ on this machine with the Xcode command-line toolchain.
- One editor and one MCP listener (`127.0.0.1:8000`); CharacterLab and ue-forest take turns. Only the Niles lead
  drives the editor.
- Live Coding is Windows-only. Header or reflection changes need a full editor restart.

## 2. ue-character-lab (gameplay prototype)

**Project.** `CharacterLab.uproject` has the minimal runtime C++ module `AME` and game/editor targets for UE 5.8.
GASP for 5.8 was migrated whole: 2,346 assets, no broken references (`runs/gasp/migrate-plan.json`).

**Locomotion baseline.** `Content/Levels/DefaultLevel.umap` (GASP's greybox sample level) is the project's default
game and editor startup map. It uses `GM_Sandbox` through its World Settings.

| Role | Asset |
| --- | --- |
| Game mode | `/Game/Blueprints/GM_Sandbox`: cycles pawns (`SandboxCharacter_CMC`, `SandboxCharacter_Mover`) and visual overrides (`BP_Manny`, `BP_Quinn`, `BP_MechanicGirl`, `BP_AME`) |
| Player controller | `/Game/Blueprints/PC_Sandbox` |
| Pawn | `/Game/Blueprints/SandboxCharacter_CMC`: CharacterMovementComponent, motion matching (PoseSearch, Chooser), Motion Warping, traversal (`AC_TraversalLogic`), smart-object animation, Gameplay Cameras (`CameraAsset_SandboxCharacter`) |
| Animation blueprint | `/Game/Blueprints/SandboxCharacter_CMC_ABP`: one full-body `DefaultSlot` for montages |
| Skeleton | `SK_UEFN_Mannequin` (`/Game/Characters/UEFN_Mannequin`) |
| Stand-in visual | `/Game/AME/MechanicGirl/BP_MechanicGirl`: an Actor whose `SK_MechanicGirl_01` copies the mannequin's pose at runtime through `ABP_GenericRetarget` |
| Input | `/Game/Input/IMC_Sandbox` with GASP's actions (move, look, jump, sprint, walk, crouch, strafe, aim, interact, traverse, takedown, ragdoll, next pawn, next visual) |

**Consequence:** Mechanic Girl is not the pawn. Gameplay runs on the hidden UEFN mannequin and its ABP, and the
stand-in follows it. Combat animations must therefore be retargeted to `SK_UEFN_Mannequin` and played on the
CMC ABP. The ABP carries Epic's note: "Montage root motion and warping will not affect trajectory generation."
**Verified (lead, 2026-11-30):** `GM_Sandbox` defaults to `BP_MechanicGirl` (`DDCvar.VisualOverride 0`).

**Greybox kit.** `/Game/Levels/LevelPrototyping`: `LevelBlock`, `LevelBlock_Traversable`, `LevelButton`,
`TargetDummy`, `Teleporter_*`, plus materials and meshes.

**Plugins of note.** PoseSearch, Chooser, MotionWarping, AnimationWarping, AnimationLocomotionLibrary,
SmartObjects, GameplayInteractions and Locomotor are enabled. ACF and GameplayAbilities are explicitly enabled. Mover, ChaosMover,
MoverExamples and NetworkPrediction must stay enabled (see `AGENTS.md`).

**Gameplay tags.** Only GASP's redirects; there are no project tags yet.

**Art track** (separate from gameplay): `/Game/AME/Character` (`BP_AME`, `SKM_AME`, `RTG_UEFN_to_AME`), the
Blender and MPFB scripts under `scripts/`, and outputs in ignored `runs/`.

**Purchased packs.** ACF 4.6 is installed as a project plugin (`Plugins/ACF`), restored from spike commit `19d2e99`.
Other pack imports and audits are separate work.

## 3. ue-forest (world, for A40 and A50)

- `Forest/Forest.uproject`, C++ module `Forest` (depends on PCG, EnhancedInput, Water, SunPosition).
- Map `/Game/L_vilm`: World Partition with external actors. The default game mode is `ForestGameMode`, whose
  pawn `AForestCharacter` is an asset-free first-person walker for scenery (walk 300, sprint 650, wade 100 cm).
- Vegetation is placed by the project's own partitioned PCG placement graph, which replaced Biome Core in #266. The
  graphs are built by `scripts/pcg/*.py` through `scripts/editor-py`.
- **Candidate route for A40:** the existing `ForestFootpath_ShoreLake`. It is a 3 m vegetation-free corridor that
  follows a coastline inset and moves inland off steep ground (`scripts/pcg/shore_path.py`). Fixed review views
  are in `scripts/review/poses.py`.
- **Known limit:** PIE runs below 30 fps on this machine (issue #227).

## 4. Decisions

### Decided (creator, 2026-11-30)

- **Stand-in.** Mechanic Girl stays a visual copy of GASP's hidden UEFN mannequin; she is not the pawn. Her mesh uses
  Epic's UE5 mannequin skeleton, while GASP's animation and motion-matching data are built for the UEFN skeleton,
  and Epic handles Manny and Quinn the same way. Gameplay logic (hits, sockets, montages) runs on the hidden pawn.
- **Engineer pawn.** A child Blueprint of `SandboxCharacter_CMC`. GASP's own assets are not edited.
- **Gameplay foundation (#9, operator approved).** GAS owns abilities, attributes (health and drone energy),
  damage/defeat, cooldowns/costs and status effects as one server-authoritative model. GameplayAbilities is
  explicitly enabled. Human and AI controllers for the engineer, drone and enemies call the same abilities;
  drone abilities are limited by energy or cooldowns. Build replication from the start; the full co-op proof
  remains deferred.
- **ACF's role (#9).** The project plugin is a library behind project-owned glue: ability/statistics
  components and selected combo-section, hit-window trace and lock-on code, possibly equipment.
  Damage entry/defeat orchestration and AI are project-owned, using GAS for the shared state model.
  GASP's movement and ABP stay in place. The spike demonstrated this component/action path; selective reuse
  avoids adopting ACF's coupled character/AI stack and keeps one authority for gameplay state.
- **Drone opening (#9).** Disrupt applies a visible, tagged opening effect on an enemy through GAS.
  Any weapon ability can query it, including the engineer's dagger abilities.
- **Animation.** Motion matching owns locomotion. Attacks, dodges and hit reactions are montages on the CMC ABP's
  `DefaultSlot`, using root motion and bounded Motion Warping. The combat work validates the exit back to
  locomotion, given Epic's known trajectory issue.
- **Drone.** A project-owned C++ pawn. The drone pack supplies its mesh, VFX and audio. The pack's pawn or companion
  logic is adopted only if its audit shows control works the same whether a person or the AI is flying it. Human
  and AI control call the same abilities.
- **Test level.** One greybox level, `/Game/AME/Test/L_Greybox`, with zones for combat, drone flight and device
  interactions, saved one file per actor. `DefaultLevel` stays as the untouched locomotion baseline.
- **Content.** Gameplay content lives under `/Game/AME`, which doesn't collide with ue-forest, so it can move there
  at integration without path changes. GASP assets, GASP's input asset (`IMC_Sandbox`) and purchased packs are never
  edited; work through child assets, wrappers and separate input contexts.
- **Mover.** The Mover plugins stay enabled; removing them is deferred (see `AGENTS.md`).

### Open (tickets on the [A00 map](https://github.com/Rhovian/ue-character-lab/issues/1))

- Which project-owned AI implementation drives the enemy and drone's solo behavior: Behavior Trees or StateTree.
  The drone-pack audit still informs this choice.
- Timing and scope of the deferred full co-op proof.
- Ownership of code, content and level zones per package.

The project C++ module (`AME`) is available for the drone pawn and project-owned GAS/ACF glue. ACF and
GameplayAbilities are explicitly enabled; gameplay wiring remains future work.

## 5. Build and test

Offline (any agent):

```sh
uv sync
uv run python -m unittest discover -s tests -v
ruff check .
```

Editor (lead only): `scripts/editor.sh open | close | status | build | restart`. `build` requires the editor
closed and runs UBT `CharacterLabEditor Mac Development -NoHotReload`; `restart` closes, builds and reopens.

**Verified reproduction (lead and operator, 2026-11-30):**

1. The lead opened CharacterLab with `scripts/editor.sh open` and checked the startup log and Map Check.
2. In `DefaultLevel`, the lead set `DDCvar.PawnClass 0` and started PIE, confirming possession of
   `SandboxCharacter_CMC_C` with `BP_MechanicGirl` attached. The default visual was already Mechanic Girl.
3. The operator walked, ran, sprinted, crouched and traversed a `LevelBlock_Traversable`: "movement works".
   The same actions worked on Mover. CMC felt different even with `DDCvar.LocomotionSetupCMC 1`
   (Mover's setup); the operator chose to stay on CMC. Strafe was not separately reported as checked.

For subsequent runs, `DefaultEngine.ini` now declares `DDCvar.PawnClass` with default `0` (CMC), replacing
the original `-1` (Mover). No console selection is needed in a fresh session; confirm the possessed pawn
before testing. The persisted-default change still needs the lead's restart/PIE confirmation.
The locomotion setup cvars are unchanged.

**Log and module results (lead, 2026-11-30):**

- Startup had no missing plugin, class or package errors; Map Check reported 0 errors and 0 warnings.
  Startup warnings were the `idevice_id` launch failure (iOS tool, Bad CPU type), audio sample-rate query
  and MCP licence notice.
- At PIE start, one `LoadErrors` line reported `/Game/IdaFaber/Meshes/Girl/SKEL_UE5_F` depending on
  `/Engine/EngineMeshes/Humanoid`, absent in UE 5.8. This purchased-pack dependency is unrelated to the
  cleanup and remains unfixed; the log is not fully clean at PIE start.
- Engine plugin MetaHumanSDK still loads via EnabledByDefault and pulls in RigLogic. The project does
  not reference MetaHumanSDK; this behavior was not changed.
- After adding AME, the lead ran `scripts/editor.sh restart`: it built and loaded AME with the same
  startup log results above.

## 6. ACF foundation spike (#7, `acf-spike`, 2026-11-30)

**Spike complete: source review plus a passing minimal editor probe, run by the lead.** ACF 4.6 builds on this Mac:
the lead reports
`Result: Succeeded` in 284 seconds with 0 warnings, and `Mounting Project plugin AscentCombatFramework`.
GameplayAbilities, GameFeatures, MetaHuman, AllToolsets and MCPClientToolset also mount. One new log error
reports missing Asset Manager settings for `GameFeatureData`; ACF's plugin `Config/DefaultGame.ini:12`
contains the intended rule, but effective project settings still need attention.

The lead ran `scripts/editor-py runs/acf-spike/probe.py` on UE `5.8.4-58902052+++UE5+Release-5.8`:
exit 0, three passing cases, no probe exceptions, and PIE stopped successfully. Human (`PC_Sandbox_C`)
and AI (`AIController`) instances of a `SandboxCharacter_CMC` child activated the same `ACFActionAbility`
and played a transient `DefaultSlot` montage. Both retained `/Script/Engine.CharacterMovementComponent`
and `SandboxCharacter_CMC_ABP_C` before/after. An AI-controlled plain Pawn activated the same ability class
without animation. All three ASCs were GAS components. The fixture animation was the UEFN jump fall loop;
this proves the tested activation/playback path, not attack quality, actual input/BT wiring, damage/defeat,
attribute changes, visual pose correctness, root-motion recovery, drone flight or replication.

Source findings: ACF's ASC extends GAS and accepts ordinary character owners
(`Plugins/ACF/Source/ActionsSystem/Public/Components/ACFAbilitySystemComponent.h:32`). Its generic montage
path uses GAS and the avatar's existing anim instance (`ActionsSystem/Private/ACFGameplayAbility.cpp:273`,
relative to the same ACF Source root). Compatible montages can target GASP's `DefaultSlot`.
The supplied ACF character installs its own movement component (`AscentCombatFramework/Private/Actors/ACFCharacter.cpp:64`);
its initializer and combat AI cast to that character. Component reuse therefore needs explicit project glue,
not a change to GASP's parent, movement or ABP. ACF supplies combo/notify, collision, equipment, status and AI
systems, but the engineer moveset, damage forwarding, game-mode collision master, camera/AI integration and
opening rules remain project work.

Replication must be built from the start per the operator's ruling; the full co-op proof remains deferred.
ACF uses GAS prediction/replication and replicated components, but damage handler `LastDamageReceived` is
declared with `ReplicatedUsing` and omitted from its lifetime registration
(`AscentCombatFramework/Public/Components/ACFDamageHandlerComponent.h:212`,
`AscentCombatFramework/Private/Components/ACFDamageHandlerComponent.cpp:142`). Remote hit reactions need an
explicit check; standalone playback cannot prove networking.

Recommendation: preserve GASP CMC/ABP, use a single server-authoritative GAS foundation and selectively reuse
ACF through project-owned glue, starting with the tested component/action path. Do not adopt ACF's complete
character/AI stack on the engineer. The operator adopted this direction in #9 (see §4).
The seven-question resolution draft with source references is `runs/acf-spike/resolution.md`; full runtime
results are `runs/acf-spike/probe.json`. Only `/Game/AME/Test/Spike/BP_ACFProbe_CMC` and `BP_ACFProbe_Pawn`
were saved. Actors/montages existed only in PIE; no GASP, ACF or stand-in assets were modified.
Remove those two child fixtures when discarding the throwaway spike; no permanent integration was made.
