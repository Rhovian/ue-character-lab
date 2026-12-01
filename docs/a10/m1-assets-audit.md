# A10 M1 non-animation asset slot

Script: `scripts/m1/a10_assets.py`. Branch `editor/a10/m1-assets`, base integration `78c9437`.
Lead reports that base builds green and has regenerated AME stubs. This script has not run in Unreal yet.
Run A10 first, then Core's assets referencing its engineer/input, then A20. A10 has no Core/A20 **asset**
prerequisite; its AME native classes are mandatory and fail preflight clearly if unavailable. Core/A20 must
check their referenced A10 asset paths exist before configuring their own assets; they must not create them.

## Lead command and scope

With PIE stopped, an exclusive editor slot, clean unrelated dirty packages and configured/verified LFS backup, run from
the dedicated lead editor checkout containing this script and base 78c9437 binaries:

```sh
scripts/editor-py scripts/m1/a10_assets.py
```

No build/reflection changes in this slot. Bound execution to five minutes; stop on exception, preserve the
output and inspect owned partial assets before rerunning. Script neither starts PIE nor loads/saves a level,
spawns actors, creates montage assets, runs editor processes or contacts MCP itself. Save/commit assets only
through the lead's editor-session handback. Do not discard unrelated editor dirtiness on cleanup.

Exactly seven reserved packages, also the complete forced-save order:

1. `/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay`
2. `/Game/AME/Engineer/Data/DA_EngineerMoveset`
3. `/Game/AME/Engineer/Input/IA_EngineerLight`
4. `/Game/AME/Engineer/Input/IA_EngineerHeavy`
5. `/Game/AME/Engineer/Input/IMC_EngineerCombat`
6. `/Game/AME/Engineer/BP_Engineer_CMC`
7. `/Game/AME/Combat/Fixtures/BP_TrainingTarget_M1`

Each is `Content/<path after /Game/>.uasset`. Script checks object package membership before mutation and
validates the entire save set before any explicit save. Each successful save prints `A10_SAVED_PACKAGE <path>`;
the final `A10_SAVED_PACKAGES [...]` is the exact complete list. A failure cannot falsely print a complete
success list. No directory-wide save or dependency save. No map/external actors reserved.

Reruns validate existing types/Blueprint parents, reuse one component of each required type, reject duplicate
components, replace only the owned context's mappings, and preserve any montage subsequently assigned to
the moveset. No deletion of unknown assets/components. The existing owned mesh copy is reused, never
reduplicated over manual sockets. Compile/save happens only on the two owned Blueprints. A failed run may
leave owned in-memory changes; this is not an atomic transaction and does not promise rollback.

Engineer: child of GASP `/Game/Blueprints/SandboxCharacter_CMC`, replicated CDO, copied hidden UEFN mesh,
original inherited animation class checked before/after compile, always-refresh bones/URO off. One shared
Core ASC with TeamId 0, max health/energy 100, startup light/heavy native abilities; one blade component points
to the moveset. The parent Blueprint/mesh/ABP/Mechanic Girl visual setup is not edited.

Moveset: light 20, heavy 40, chip 0.05, dagger_base/dagger_tip, radius 4; existing montage fields preserved.
Input: Boolean actions, no modifiers/triggers; Core already binds Started once per press. Provisional mappings
are LMB/X for light and RMB/Y for heavy (`Gamepad_FaceButton_Left`/`Top`). Context consumed at Core's existing
combat priority; device conflicts/feel still need the lead/operator check. GASP IMC_Sandbox is untouched.
Target: replicated plain Pawn Blueprint, no AI possession, capsule root (radius 35/half-height 90), Pawn
collision profile, visible engine cube (50x50x180 cm), no visual collision; TeamId 1 Core ASC, health/energy 100,
no startup abilities. No A11 enemy AI or alternate damage/defeat pipeline/graphs.

## One manual step, no graph editing

On the **copied mesh only** `/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay`, create mesh-only sockets
`dagger_base` and `dagger_tip` on `hand_r` in Skeletal Mesh Editor (use Create Mesh Socket / mesh-only mode,
not skeleton socket). Start base at the hand's held-blade origin and tip 25 cm along its local blade axis;
visually align both in the copied mesh preview. Enable Force Always Animated for the socket bone chain.
Save only this reserved mesh, preserving the source/shared skeleton. Record final bone and transforms in
lead evidence. The script prints `A10_MANUAL_REQUIRED ...` until both mesh-owned sockets exist and preserves
them on reruns. Gameplay is intentionally unavailable without sockets and later attack montages.

Why manual: regenerated `SkeletalMeshSocket.socket_name`/`bone_name` are read-only; native SocketName and
BoneName are VisibleAnywhere. Bone/transform callables exist, but no direct safe name setter. The exposed
`SkeletalMeshEditorSubsystem.rename_socket` also modifies matching shared-skeleton sockets/preview attachment
references (SkeletalMeshEditorSubsystem.cpp:607-697). That API cannot guarantee this slot's owned-mesh-only
mutation boundary. The script does not call it or attempt to override read-only properties. No Blueprint
graph edit is required for Core ASC lookup, input routing or passive defeat handling.

The two montage reservations remain **skipped**: `/Game/AME/Combat/Animation/AM_Engineer_Light_M1` and
`AM_Engineer_Heavy_M1`. Later animation/notify work still follows `m1-handback.md`; no jump-loop substitute.

## Audit: exact regenerated stub and native metadata

Read-only stub `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, SHA256
`a0fe93a89c5faa02a364fa10372e8be07793c35719edd173d6922ce10f4de414`.
Native headers/source under `/Users/Shared/Epic Games/UE_5.8/Engine`; AME headers at integration 78c9437.
Below covers every Unreal call and property write in the script. No Unreal imported during offline audit.
Python properties marked BlueprintReadOnly in the stub are written only through audited `set_editor_property`
when native flags permit it; direct Python attribute assignment is not used.

| API / construction | Stub anchor and use |
| --- | --- |
| `load_asset(name)`, `load_class(None, name)` | Global defs 847531/847519; source/reference reads only. Blueprint class path is fully qualified. |
| `get_default_object(Class)`, `Pawn.static_class()` | Global 847549 / _ObjectBase 215; only child Blueprint CDOs mutated, package-checked. |
| `get_engine_subsystem(SubobjectDataSubsystem)` | Global 847711; editor subsystem operations always pass explicit owning Blueprint context. |
| Object `get_package().get_name()`, `get_name()`, `get_outer()` | _ObjectBase 225-255; ownership checks/read-only names. |
| Object/Struct `get_editor_property` / `set_editor_property` | _ObjectBase 285/290, StructBase 354/359; exact write flags below. |
| `EditorAssetLibrary.does_asset_exist`, `duplicate_asset(source,dest)`, `save_loaded_asset(obj, only_if_is_dirty=False)` | 418660/418619/418311; duplicate only reserved mesh, save only validated seven packages. No checkout/save-directory method. |
| `AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)` | Helpers 282127; AssetTools interface create_asset 387766; overwrite not requested. |
| `BlueprintFactory()`, `DataAssetFactory()`, `InputAction_Factory()`, `InputMappingContext_Factory()` | Stub classes 569370/569604/498007/498033; factories are transient editor objects. |
| `BlueprintEditorLibrary.get_blueprint_parent_class(bp)`, `compile_blueprint(bp)` | 391606/391883; only owned child/target passed. Boolean compile success required. |
| Blueprint `generated_class()` | 423857; required before child CDO access. |
| Subobject library `get_data`, `get_associated_object`, `get_object_for_blueprint`, `is_handle_valid` | Class 560526, methods 560806/560834/560749/560642; reusable templates retrieved for that Blueprint and package-checked. Native SubobjectData.cpp:256-294 creates child overrides for inherited SCS components; no parent template edit. |
| Subsystem `k2_gather_subobject_data_for_blueprint`, `add_new_subobject(AddNewSubobjectParams(...))`, `rename_subobject` | 758155/758394/758097; AddNewSubobjectParams 178446 provides parent_handle/new_class/blueprint_context. Reuse existing matching class; reject duplicates. |
| Library `is_root_component`, `is_attached_to`; subsystem `make_new_scene_root`, `attach_subobject` | Class 560526, methods 560564/560694; subsystem 758126/758380. Operate on target's SCS only; skip already-correct relationships. |
| `Character.get_editor_property("mesh")`, `SkeletalMeshComponent.set_skeletal_mesh_asset(mesh)`, `get_skeletal_mesh_asset()` | Character mesh read-only property 604658; component APIs 829597/830315; owned child CDO's native mesh only. Readback after compile detects lost overrides. |
| `CapsuleComponent.set_capsule_size(35,90,False)` | 782871; template shape initialization, not a placed actor. |
| Primitive `set_collision_profile_name(name,False)` | 618718; owned capsule Pawn and visual NoCollision. |
| `StaticMeshComponent.set_static_mesh(cube)` | 789627; only called when asset differs (native SetStaticMesh returns false for unchanged mesh). |
| `Key()`, `Vector(x,y,z)` | Key class 138003, Vector constructor 86121; transient value construction. |
| Context `unmap_all()` / `map_key(action,key)` | InputMappingContext 471937; native mapping API used, not deprecated mappings array writes. |
| `SkeletalMesh.find_socket_and_index(name)` | 622512; tuple's first item inspected, socket outer must be owned mesh. No socket mutation API called. |
| Native AME/Pawn/component class references and enum values | AME classes at 373176/584347/584396/584432/683575; Pawn/Capsule/StaticMesh classes and InputActionValueType.BOOLEAN, AutoPossessAI.DISABLED, VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES all present. |

| Every property write | Stub + native flags / permitted target |
| --- | --- |
| Factory `parent_class`, `data_asset_class` | Factory stubs read/write; BlueprintFactory.h:25 and DataAssetFactory.h:19 EditAnywhere. Transient factories only. |
| CDO `replicates`, `replicate_movement` | Actor stub editor properties read/write; Actor.h bReplicates/bReplicateMovement EditDefaultsOnly. Child CDOs only, never instances. |
| Target CDO `auto_possess_ai` | Pawn stub read/write; Pawn.h:123 EditAnywhere. Owned target CDO -> DISABLED. |
| Hidden mesh `visibility_based_anim_tick_option`, `enable_update_rate_optimizations` | SkinnedMeshComponent stub read/write; native header EditAnywhere. Owned native CDO subobject only. |
| ASC `team_id`, `initial_max_health`, `initial_max_energy`, `startup_abilities` | AMEAbilitySystemComponent stub 683575 lists read/write; AME header marks all EditDefaultsOnly. Owned Blueprint component templates only; not transient placed actors. |
| Blade `moveset` | AMEBladeTraceComponent stub 584347 read/write editor property; AME header EditDefaultsOnly. Owned template only. |
| Moveset `light`, `heavy` | AMEEngineerMoveset stub 373176 read/write editor properties; native EditAnywhere. Asset only. |
| Move struct `damage`, `block_chip_fraction`, `blade_start`, `blade_end`, `trace_radius` | AMEAttackMove stub 57305 read/write editor properties; native EditAnywhere. Read-modify-write struct copy; montage field not changed. |
| Actions `value_type`, `consume_input`, `triggers`, `modifiers` | InputAction stub 471796 read/write editor props; InputAction.h EditAnywhere (triggers/modifiers Instanced). Owned assets only, empty arrays. |
| Context `mapping_profile_overrides` | InputMappingContext stub 471937 read/write; native InputMappingContext.h:109 EditAnywhere. Owned context only. |
| Key `key_name` | Key stub 138003 read/write; native InputCoreTypes.h:120 EditAnywhere; transient struct. |
| Visual `relative_scale3d`, `relative_location` | SceneComponent stub read/write; SceneComponent.h RelativeScale3D/RelativeLocation EditAnywhere/BlueprintReadOnly. Owned template only. |

Callable writes additionally covered by API table: mesh assignment, target capsule size/collision profiles,
visual mesh assignment, input mapping, Blueprint/SCS creation/root/attachment/naming and asset duplication.
No direct writes to skeleton, socket names/bones, animation class, generated graphs, CMC movement or Core defaults.

## Evidence requested after run

Return full command output and changed binary paths, exact saved list, Blueprint compile results, manual socket
completion/bone/transforms, LFS backup/object result and session commit SHA. Verify rerunning does not add ASC,
blade/capsule/visual components, duplicate mappings or clear future montage assignments. No runtime combat
claim: the two montages are absent, and native attack validation intentionally rejects that setup. Core can
reference the engineer and input assets immediately after successful saves. Continue Core then A20 slots.
