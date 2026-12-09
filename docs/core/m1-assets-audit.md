# Core M1 asset slot: lead execution and audit

Source base: `78c9437` on `editor/core/m1-assets`. Run A10's non-animation asset slot and save it first,
then Core, then A20. The worker has not run this script in Unreal. Offline doubles are not editor evidence.

From the lead editor checkout, with this script available and the integration build loaded:

```sh
scripts/editor-py scripts/unreal/core_assets.py
```

Stop PIE; checkpoint dirty maps/unrelated assets; verify the existing LFS backup and disable editor source
control per the workflow before the slot. The script rejects unrelated dirty packages, but permits dirty
reserved Core content so a failed attempt can be corrected/rerun. It loads the existing L_Greybox if needed,
never creates/regenerates a level. A dirty map must be checkpointed even if it is L_Greybox.

The script checks A10's saved `BP_Engineer_CMC`, `IA_EngineerLight`, `IA_EngineerHeavy`, `IMC_EngineerCombat`,
the native AME classes and read-only GASP PC/input dependencies before creating assets. Core references no
A20 content assets, so the later A20 slot is not a prerequisite. Existing wrong-type/parent assets cause a
clear error. V / gamepad D-pad Down are the radial buttons: if either conflicts with the read-only Sandbox
or A10 context, preflight fails with the context path; coordinate a free binding rather than edit GASP.

## Mutation and save boundary

Only these packages may be saved, and only if changed:

- `/Game/AME/Core/BP_AMEPlayerController` (child of `/Game/Blueprints/PC_Sandbox`)
- `/Game/AME/Core/BP_AMEGameMode` (child of native `AMEGameMode`)
- `/Game/AME/Core/Input/IA_DroneRadial`
- `/Game/AME/Core/Input/IA_DroneSelect`
- `/Game/AME/Core/Input/IA_DroneMove`
- `/Game/AME/Core/Input/IA_DroneLift`
- `/Game/AME/Core/Input/IA_DroneLook`
- `/Game/AME/Core/Input/IMC_DroneCommands`
- `/Game/AME/Core/Input/IMC_DroneFlight`
- `/Game/AME/Test/L_Greybox` (only World Settings game-mode override)

Blueprint parent identity and each mutation target's exact package are checked. The controller receives
exactly one local Core component template; inherited Core templates or duplicates are rejected. No other
component templates, actor instances, graphs or external actors are edited. GASP, purchased assets,
DefaultLevel and A10 dependencies are read only. No broad save-level/save-all-dirty call is used.
Each successful native single-package save prints `CORE_M1_SAVED <package>`; finally, including on failure,
`CORE_M1_SAVED_PACKAGES <JSON list>` reports exactly the successfully saved packages. A clean second run
should print an empty list and create no components/modifiers. If an error occurs, inspect the traceback and
reported successes before rerunning; in-memory changes to reserved content may remain after a failed attempt.

## Regenerated stub and metadata audit

Audited read only: `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, regenerated after
integration `78c9437`, plus matching installed UE 5.8 headers and Python bridge source. Line numbers below
refer to that regenerated stub (not the older numbers in the original manual handback).
Stub SHA256: `a0fe93a89c5faa02a364fa10372e8be07793c35719edd173d6922ce10f4de414`.

| API / constructor used | Stub location / contract checked |
| --- | --- |
| `Object.get_package/get_name/get_editor_property/set_editor_property/modify` | `_ObjectBase` lines 245–290; setter issues editor pre/post notifications. `modify()` is called before changed persistent fields. |
| `StructBase.get_editor_property/set_editor_property/export_text` | lines 354–377. Native export compares mapping/vector values without a custom parser. UE `PyWrapperStruct.cpp` RichCmp uses only registered operators; generic mapping structs have no equality operator. |
| `load_asset`, `load_class`, `get_default_object` | lines 847531, 847519, 847549. Native ability/HUD/game-mode `static_class()` uses `_ObjectBase` line 215. |
| `new_object`, `find_object` | lines 847501, 847507. Named modifiers have the owning Core context as Outer; reused by exact name/type on rerun. |
| `AssetToolsHelpers.get_asset_tools`, `AssetTools.create_asset` | lines 282127 onward, 387766. Explicit factory/type/path; no overwrite flag. Existing assets loaded/type-checked first. |
| `BlueprintFactory`, input-action/context factories | lines 569370, 498007, 498033; UObject constructor line 195. `Blueprint.generated_class()` at 423857. |
| `BlueprintEditorLibrary.get_blueprint_parent_class/compile_blueprint` | lines 391606, 391883. Compile returns bool; compile only changed Core Blueprints. |
| `get_engine_subsystem`, `get_editor_subsystem` | lines 847711, 847717. Only SubobjectDataSubsystem, LevelEditorSubsystem and UnrealEditorSubsystem. |
| `SubobjectDataSubsystem.k2_gather_subobject_data_for_blueprint/add_new_subobject` | lines 758155, 758394; add returns `(handle, fail_reason)`. `AddNewSubobjectParams` constructor 178464 always receives `blueprint_context`, never actor-instance context. |
| `SubobjectDataBlueprintFunctionLibrary.get_data/get_object/get_object_for_blueprint/is_inherited_component` | lines 560806, 560763, 560749, 560629. Inspect without creating inherited overrides; edit only local Core component returned for the child Blueprint. |
| `LevelEditorSubsystem.is_in_play_in_editor/load_level` | lines 727517, 727505; stop PIE and use existing map only. `UnrealEditorSubsystem.get_editor_world` at 767295; `World.get_world_settings` at 305539. |
| `EditorLoadingAndSavingUtils.get_dirty_map_packages/get_dirty_content_packages/save_packages` | lines 360308, 360320, 360160. Save accepts explicit package list and bool `only_dirty`; use one known changed package with `False` per call to report actual success. No save-all helper. |
| `Key()`, `InputLibrary.key_is_valid` | lines 138003/138016, 435479. KeyName set on a new standalone struct; actual key identifiers verified against UE InputCoreTypes.cpp. |
| `EnhancedActionKeyMapping`, `InputMappingContextMappingData` constructors | lines 116054, 116277. Complete structs assigned to `default_key_mappings`, not deprecated mappings or a Python copy of MapKey's return. |
| `Vector(x,y,z)`, enums | Vector 86121; InputActionValueType 17098, InputActionAccumulationBehavior 17068, InputAxisSwizzle 17120, DeadZoneType 17012. |

Every property write, including constructor fields:

| Target and fields | Regenerated stub and actual metadata / edit scope |
| --- | --- |
| Transient Blueprint factory `parent_class` | BlueprintFactory 569388; `BlueprintFactory.h` ParentClass is EditAnywhere. Temporary factory only. |
| Key struct `key_name` | Key 138014; `InputCoreTypes.h` KeyName is EditAnywhere. No existing asset Key mutated. |
| Input actions `value_type`, `consume_input`, `accumulation_behavior`, `triggers`, `modifiers` | InputAction 471816–471838; `InputAction.h` fields EditAnywhere; Triggers/Modifiers Instanced. Own data assets only. Select does not consume input; Move/Lift are Cumulative; no action-level triggers/modifiers. |
| Context `default_key_mappings`; mapping structs `action`, `key`, `modifiers`, default empty `triggers` | InputMappingContext 471937 and EnhancedActionKeyMapping 116027 / mapping-data 116263. `InputMappingContext.h` DefaultKeyMappings and nested Mappings are EditAnywhere; mapping Modifiers EditAnywhere/Instanced in EnhancedActionKeyMapping.h. Whole owned struct assignment. |
| Negate `x/y/z`; Swizzle `order`; DeadZone `lower_threshold/upper_threshold/type`; Scalar `scalar` | classes 472154, 472381, 472065, 472269; `InputModifiers.h` fields EditAnywhere. Modifiers are owned by Core contexts. ScaleByDeltaTime 472302 has no configurable fields. |
| Core component `combat_context`, `command_context`, `drone_context`, `light_action`, `heavy_action`, `radial_action`, `radial_select_action`, `flight_move_action`, `flight_lift_action`, `flight_look_action`, `light_ability`, `heavy_ability` | AMEPlayerControlComponent 373244 editor-property list; `Source/AME/Core/AMEPlayerControlComponent.h`: all EditDefaultsOnly. Write SCS component template via Blueprint context, never an instance. Local template creation follows UE SubobjectDataSubsystem.cpp AddNewSubobject → SimpleConstructionScript.CreateNode. |
| Core component `replicates`; controller CDO `replicates` | ActorComponent stub 296912 / Actor 294903; `ActorComponent.h` bReplicates and `Actor.h` bReplicates are EditDefaultsOnly. Template/CDO only; no instance setter bypass. |
| Game-mode CDO `player_controller_class`, `default_pawn_class`, `hud_class` | GameModeBase 607527, 607453, 607481; `GameModeBase.h` properties EditAnywhere. Core child CDO only, selecting A10 engineer and Core controller/native HUD. |
| Greybox World Settings `default_game_mode` | WorldSettings 627730; `WorldSettings.h` DefaultGameMode EditAnywhere (instance editable). Verify both world and settings package are exactly L_Greybox before mutation/save. If externally packaged, stop rather than guess a hashed path. |

Editability is based on the C++ flags, not the stub's `[Read-Write]` label alone: the Python bridge's
`PyWrapperObject.cpp` calls `PropertyAccessUtil::IsObjectTemplate` and passes that to editor-property access.
The Core component and replication fields therefore require the template/CDO contexts used here. Read-only
runtime Engineer/Drone/radial fields are never assigned. No Python graph-editing workaround is needed for
these asset settings.

## Remaining runtime hookup and lead acceptance

No manual asset-authoring edits are required for the requested settings. Pair registration is a separate
runtime step after A20's fixture exists: on authority, after both BeginPlay and engineer possession, obtain
the player's `AMEPlayerControlComponent`, call `RegisterDrone` with that specific A20 fixture, and assert
true. The fixture must start inside CommandRange of the engineer follow point. This script deliberately
cannot call runtime registration in the editor world; A20's later fixture/initialization slot must provide
that server hookup (or the lead supplies the exact fixture reference in the greybox Level Blueprint).

Lead checks created Blueprint compilation/template values and exact saved paths, runs the script twice
(second saved list empty), then checks engineer locomotion, radial selection/look balance and direct-flight
movement/look with keyboard/mouse and gamepad. Verify pitch and gamepad look rate with the operator.
No animation acceptance is claimed. Record editor output verbatim plus branch/SHA and binary/LFS saves;
worker waits for that output before claiming the slot succeeded.

## Lead rerun correction

The first lead run succeeded at `2c6812e`. A second run saved only Commands/Flight contexts, with identical
file bytes afterwards. Both contain a dead-zone modifier: UE `InputModifiers.h` declares LowerThreshold as
float, so 0.2f reads back to Python as 0.20000000298023224, which is unequal to Python's requested 0.2.
That marked each context dirty despite setting the same stored value. The script now normalizes the requested
threshold to binary32 using Python's struct module before comparison. The existing rerun test now models
native float-property readback and reproduces this exact pair of extra saves without the normalization.
Whole-mapping export comparison is unchanged; no differing export token was captured to implicate it.
The corrected script still awaits an optional native rerun; this harmless extra-save issue does not block the slot.
