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
SmartObjects, GameplayInteractions and Locomotor are enabled. GameplayAbilities is not. Mover, ChaosMover,
MoverExamples and NetworkPrediction must stay enabled (see `AGENTS.md`).

**Gameplay tags.** Only GASP's redirects; there are no project tags yet.

**Art track** (separate from gameplay): `/Game/AME/Character` (`BP_AME`, `SKM_AME`, `RTG_UEFN_to_AME`), the
Blender and MPFB scripts under `scripts/`, and outputs in ignored `runs/`.

**Purchased packs.** None of the combat, drone or enemy packs are in this project yet. Each still has to be added
from the Fab library and audited before its use is decided.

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

- Which system owns abilities, health, damage and status effects: ACF, GAS, or a combination. Waits on the ACF
  spike.
- Which AI system drives the enemy and the drone's solo behavior: Behavior Trees, StateTree or ACF's AI. Waits on
  the ACF spike and the drone-pack audit.
- Whether the co-op proof runs early or waits until G2.
- Ownership of code, content and level zones per package.

The project C++ module (`AME`) is ready for the drone pawn. If GAS is chosen, its attribute sets will use it
too, and ACF may need it if Fab provides no Mac build. No gameplay code or GameplayAbilities dependency is added yet.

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
