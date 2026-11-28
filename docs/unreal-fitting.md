# Lead runbook: option 1, cleaned head with hair

The content-only project is `CharacterLab.uproject`, pinned to `/Users/Shared/Epic Games/UE_5.8` (installed build 5.8.4, CL58902052). No C++ is required for this test. No editor has been launched or contacted during setup, so native import, shader compilation, tracking, solving and rendered output remain unverified until the lead runs the steps below.

Only the Niles lead uses the editor and these tools. Close ue-forest first: both projects use the one loopback MCP listener at 127.0.0.1:8000. The worker does not run these commands. Configure LFS storage yourself before creating/saving UE binary assets; setup writes `.gitattributes` but does not change git config.

## Commands for the lead

```sh
scripts/editor.sh open
scripts/editor.sh status
scripts/editor-py scripts/unreal/preflight.py
EDITOR_PY_TIMEOUT=1800 scripts/editor-py scripts/unreal/import_heads.py
scripts/editor-py scripts/unreal/capture_fit.py --sources-only
# Inspect Saved/Fitting/captures/{proxy,reference}-{front,left,right}.png first.
EDITOR_PY_TIMEOUT=1800 scripts/editor-py scripts/unreal/fit_head.py
scripts/editor-py scripts/unreal/capture_fit.py
# Inspect result-front.png, result-left.png and result-right.png.
scripts/editor.sh close
```

`editor.sh` retains ue-forest's process-tree deadlines, listener ownership checks, fresh-log checks and bounded probes. Startup uses `-abslog` at `Saved/Logs/CharacterLab.log` and verifies the Python queue rather than loading a forest map. Build/hot/restart commands were removed because this project is content-only. `kill` remains an explicit last resort that loses unsaved work. No tool changes git config. Source: ue-forest commit `347cf2c64a3b448ecfae36f6eda673ca6b0b3871`.

The file queue starts from `Content/Python/init_unreal.py`, registered on editor ticks. Scripts and deferred capture requests report errors back to `editor-py`. A timeout does not prove queued/native work stopped: inspect status/log/results before resubmitting. The native conform wrapper blocks until its asynchronous solver completes; the lead's long timeout avoids blindly duplicating it.

## What the scripts do

- `preflight.py`: checks the live Python function/struct names and records their docstrings in `Saved/Fitting/runtime-api.json`, before a large import. It does not create assets.
- `import_heads.py`: creates/loads `/Game/AME/Fitting/L_FittingReview`; imports the cleaned proxy and textured original as static meshes. It retains the proxy's hair and full geometry. It verifies OBJ hashes from `unreal-fitting.json`, bakes the source-to-UE rotation, and checks imported bounds to 0.1cm before allowing further stages. Existing assets without matching saved import provenance are refused. Imported assets and the map are the only persistent objects in this stage.
- `capture_fit.py --sources-only`: uses temporary source actors, lights and SceneCapture2D to render front/left/right, with tick-based shader/exposure warmup. It checks render pixels for a near-blank image and exports PNGs plus exact camera metadata in `Saved/Fitting/sources.json`. Temporary actors are destroyed afterward. A shader/material failure must be resolved and the stage rerun; an existing PNG alone is not success.
- `fit_head.py`: uses the **proxy-front portrait**, not the 2D drawing, with the exact Unreal capture camera. It creates a fresh uniquely named MetaHuman Character via `MetaHumanCharacterFactoryNew`; registers editing; tracks facial contours; extracts proxy mesh data; sets `HEAD_ONLY`, head arrays and head mesh key, `auto_solve=True`, pipeline `head_only`, and no body mesh/joint estimation. It calls synchronous conform, canonicalizes the successful posed state and saves. It writes `Saved/Fitting/fit.json` as running/failed/solved and never treats a failed partial character as a result. No legacy Identity asset, rigging, cloud-texture request or DNA export is needed for this fit test.
- `capture_fit.py` after a solved fit adds front/left/right views of the transient preview actor's Face component. It uses the same FOV/distance scale as the source, recentered on the result face's current bounds after canonicalization. The JSON records this; these are not world-registered overlays. Private C++ preview-asset getters are avoided.

The proxy OBJ is about 147MB / 2.53M triangles, and reference textures are 4K. Nanite, collision generation and lightmap UV generation are disabled for import. The input's assumed total height is about 30cm, not a measured scan. Original Y-up/+Z-front coordinates map to UE Z-up/+X-front: `(x,y,z) -> (z,-x,y)`. UE's legacy OBJ importer skips scene-axis conversion and flips Y; the import rotation is pitch0/yaw-90/roll90, with scale1. The runtime bounds gate catches an importer/binding mismatch. A visual front/profile check is still required to detect semantic facing/mirroring errors.

## API evidence checked locally

All paths below are relative to the installed engine's `Engine/` directory; header/example hashes and plugin checks are recorded in `reports/unreal-setup-validation.json`. Python stubs were not generated because that requires the editor; developer mode will generate them for the lead under ignored Intermediate/.

- `Plugins/MetaHuman/MetaHumanCharacter/Content/Python/examples/example_conform_from_custom_mesh.py`: asset factory, editing lifecycle, bool/out-param binding shapes, tracked image/camera requirements, synchronous conform and `commit_posed_state_as_a_pose`. This shipped example covers a combined body; our code deliberately switches to head-only arrays/key/pipeline.
- `.../Source/MetaHumanCharacterEditor/Public/MetaHumanCharacterEditorSubsystem.h`: UFUNCTIONs `TryAddObjectToEdit`, `IsObjectAddedForEditing`, `RemoveObjectToEdit`, `TrackFaceLandmarksFromImage`, `GetMeshDataForConforming`, `ConformToTargetMeshes`, `CommitPosedStateAsAPose`, `SpawnMetaHumanActor`. The `.cpp` wrapper validates editing registration and returns actual solver success.
- `Plugins/MetaHuman/MetaHumanCoreTechLib/Source/MetaHumanCoreTechLib/Public/MetaHumanConformTargetParams.h`: reflected `ConformTargetMesh`, `ConformTargetParams`, `TargetPartsType.HeadOnly`, image size and camera fields.
- `.../MetaHumanCharacterEditor/Private/Tools/MetaHumanCharacterEditorMeshImportTool.cpp`: HeadOnly resolves to pipeline `head_only`; the GUI obtains image curves before auto-solve.
- `.../MetaHumanCharacterEditor/Public/MetaHumanCharacterFactoryNew.h` and its `.cpp`: reflected factory initializes the character without a custom project module.
- `.../MetaHumanCharacterEditor/Public/MetaHumanCharacterEditorActor.h`: Face component is reflected; `SpawnMetaHumanActor` is exposed, while `TryGetCharacterPreviewAssets`/`GetFaceEditMesh` are not UFUNCTIONs.
- `Source/Editor/UnrealEd/Private/Fbx/{FbxMainImport,FbxUtilsImport}.cpp` and `Classes/Factories/{FbxImportUI,FbxStaticMeshImportData,FbxAssetImportData}.h`: explicit legacy FbxFactory OBJ import and axis/scale controls.
- `Source/Runtime/Engine/Classes/{Kismet/KismetRenderingLibrary,Components/SceneCaptureComponent,Components/SceneCaptureComponent2D}.h`: typed render targets, show-only capture, immediate capture, pixel read and PNG export. `KismetSystemLibrary.h` exposes component bounds for result framing.

Enabled plugins: MetaHumanCharacter, MetaHuman, PythonScriptPlugin, EditorScriptingUtilities, ModelContextProtocol, EditorToolset, ConfigSettingsToolset, PluginToolset, SlateInspectorToolset, MetaHumanGenerator. Creator's descriptor brings its CoreTech/RigLogic/GeometryScripting dependencies. Forest's broad AllToolsets and MCPClientToolset are explicitly disabled. No unrelated PCG/forest plugins are enabled.

## Numbered GUI checklist and precise API gaps

There are no mandatory GUI solve clicks on the exposed-API happy path; the scripts cover import, character creation, tracking, head-only solve and captures. The following are the GUI-only or human-review fallbacks for this content-only setup:

1. **Core Data / initialization:** if factory/editing registration fails because Creator data is absent, use Epic Games Launcher → UE5.8 → Options → MetaHuman Creator Core Data, install it, then reopen the project. Unreal's asset API does not install Launcher components. Handle any first-launch project/plugin dialogs before the queue can tick. Mac binaries being present does not prove Core Data loads.
2. **Axes and scale review:** inspect the three source captures. If the numeric bounds gate fails, inspect Static Mesh import settings and correct the rotation/scale, then deliberately reimport and update the manifest/provenance. Do not run the solve on an unverified facing or mirrored head. The API can set import transforms; semantic orientation acceptance requires a person looking.
3. **If face tracking fails or follows the bad eyes/hair:** open the new MHC asset → Import → From Custom Mesh → Head And Body → select `SM_AME_HeadProxy` in the **Head** slot, leaving Body empty. Use Manual Solve Actions → Trace Facial Features, then edit eyelid/lip curves in 2D View and rerun the head solve. Supplying curves to the solver is exposed; the interactive contour-tool actions/control-point UI and their human-correct placements are not automated by these scripts. `CommitTargetMeshTrackingResults` lacks UFUNCTION, so don't assume script curves are persisted into the GUI.
4. **Reopening for inspection/refinement:** manually reselect the same head mesh in the Import tool. `LastTargetMeshKey` is not Python-settable, explicitly called out in Epic's shipped Python example. This GUI selection is needed to restore that import-tool view; it is not required to run `conform_to_target_meshes` with a supplied head key.
5. **Accept/reject the fit visually:** inspect source and result front/left/right. Hair, thick brows and damaged eyes remain part of option1 and can bias the fit. Review geometry/refinement near these regions before accepting or rigging. Solver success is only a recorded native return value, not likeness/animation acceptance. Rigging/assembly/texture download are intentionally outside this test, even though separate APIs exist for some of them.

If live preflight reveals a missing binding or an unexpected preview actor class, stop and return `Saved/Fitting/runtime-api.json`, the queue traceback and `Saved/Logs/CharacterLab.log`. Do not invent another API signature or launch a second fit. No native fitting/capture result is claimed by the offline setup gates.


## Capture exposure correction (lead rerun required)

The first lead-run captures were blown out; the old eight-color check mistook bloom gradients for useful detail. Capture now sets manual exposure, disables physical-camera exposure, fixes exposure compensation at -3 stops, disables bloom, and explicitly uses inverse-square candela lights at key10/fill3/rim6 instead of three lights at1500 with unspecified units. FinalColorLDR/ACES and the exact existing camera are retained. UE5.8 Scene.h, LocalLightComponent.h, PointLightComponent.h and SceneCaptureComponent2D.h were checked for the new settings/setters. This preset has not been rendered live by the worker.

Rerun only `scripts/editor-py scripts/unreal/capture_fit.py --sources-only`; no editor restart, reimport or solve is required. Fresh-siblings reloads the changed modules. Each PNG is decoded through PromotedFrameUtils, using the same pixels that fitting will consume. Failure PNGs are retained for inspection, with sibling `<name>.quality.json` diagnostics. The capture rejects >10% whole-frame near-white clipping, >8% central-ROI clipping, near-white low-contrast faces, blank frames and insufficient central contrast. Thresholds are diagnostics, not semantic landmark/likeness proof; inspect all six images before fitting.

Capture marks sources/review metadata running at request start, so a failed replacement cannot leave an earlier passed record active. fit_head.py independently validates the decoded portrait before character creation/tracking, preventing an old passed sources.json from bypassing the new image checks. No Saved files or live editor state were modified by this worker.

Regression fixtures copy the exact two reported bad PNGs plus a readable Blender head PNG into tests/fixtures/captures. Four focused tests verify both real failures (which the old color-count check accepted), a bright low-contrast frame without hard clipping, readable input and flat/dark input. reports/capture-quality-regression.json records their measured diagnostics.
