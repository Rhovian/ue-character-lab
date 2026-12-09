# A20 M1 asset slot — one script and API audit

Script: `scripts/unreal/drone_assets.py`. Branch `editor/a20/m1-assets`, created from
`origin/mechanic-girl-stand-in` 78c9437858c02dd227579a48c0f63b4a67496424, then rebased onto
`pkg/a20/13-fix-statetree-task` 9f02e790677864913d76c0e355e03259d08f5817 as instructed.
No worker editor/UBT/MCP access or binary writes. Lead must review/merge/build the task-base fix
before this slot: the component schema rejects TaskBase-only tasks, requiring TaskCommonBase.
The fix changes no task behavior or API. Use the dedicated lead editor checkout and existing
asset reservation/LFS-backup procedure; never switch checkout under a live editor.

## Order and the one manual operation

A10 first (engineer/input/target), Core second, A20 last. The script checks the five A10 and nine
Core paths listed in DEPENDENCIES before any mutation, and reads only the four purchased Legacy
art assets. PIE must be stopped. Missing/wrong-type prerequisites give a clear error and
`A20_SAVED_PACKAGES=[]`.

**After the task fix is rebuilt**, create the one StateTree in the editor (or update that same tree):

1. At `/Game/AME/Drone/ST_DroneFlight`, create a StateTree with **StateTreeComponentSchema**;
   set **Context Actor Class = DroneCharacter** (native class, not BP_ProjectDrone).
2. Keep one root state, no child states. Add one **AME Drone Flight** task to that root;
   bind its **Drone** context field to schema context **Actor**. Compile successfully and save.

This is a single StateTree-editor setup operation, not a Blueprint graph edit. Python cannot
perform it using this build's exposed API: StateTreeFactory.SetSchemaClass is non-UFUNCTION,
its StateTreeSchemaClass has only UPROPERTY() (not editable), editor bindings are also non-editable,
and no StateTree compiler/binding-authoring function is exported. See native StateTreeFactory.h:26–31,
StateTreeEditorData.h:428–429 and StateTreeCompiler.h. StateTreeEditorData.get_editor_data exposes
read access only to the needed structure. No text-import/private-property bypass is attempted.
The script validates schema/context/root/native task but **cannot certify binding or compiled state**;
the lead's successful UI compile is required. It refuses a dirty/unsaved tree. It never resets,
rewrites or saves that tree, so reruns preserve the manual binding and compiled data.

Then the lead runs, from the dedicated checkout with compatible rebuilt source:

```sh
scripts/editor-py scripts/unreal/drone_assets.py
```

If the script commit is not checked out there, the equivalent worker-path invocation is:

```sh
scripts/editor-py /Users/tp/.niles/trees/Users/tp/code/ue-character-lab/pkg/a20/13-drone/scripts/unreal/drone_assets.py
```

Return the full output verbatim. The worker will not run either command.

## Owned effects and reruns

Only reserved packages:

- `/Game/AME/Drone/Data/DA_DroneTuning`: created as native DroneTuning if missing. Native constructor
  supplies the 13 M1 flight/nav defaults; existing operator tuning is preserved, not reset.
- `/Game/AME/Drone/BP_ProjectDrone`: native DroneCharacter child. Assigns Tuning on its CDO,
  Legacy skeletal body, Legacy gun/materials, no animation class; gun attaches to **skill_join**.
  That bone is present in the local purchased skeleton name table and is checked again on the
  loaded component with does_socket_exist. New BP uses zero local offsets/unit scale; existing
  visual offsets survive reruns. Visual alignment/rendering remains lead/operator verification.
  Native actor already owns ASC/camera/collision; script adds no duplicate components.
- `/Game/AME/Drone/ST_DroneFlight`: manual setup above, read/validate/assign only.

Autonomy's default component receives the tree with set_state_tree; native BeginPlay already starts
logic on authority. No Construction Script graph is needed. Auto-start remains false. Every mutable
CDO/component must have the BP's exact package prefix; a native/foreign inherited template or a
redirect to another package fails before mutation. Parent class is checked; no automatic reparenting.
Blueprint defaults are re-fetched and checked after compilation before any save.

Changed or already-dirty **owned tuning/BP** packages are saved individually. This lets reruns finish
a previous failed save while preserving tuning edits. Dirty-package enumeration is read-only; no
global save, folder save, level actor or other package mutation occurs. A clean rerun does not compile
or save. `A20_SAVED_PACKAGES=[...]` contains only successful saves, even on partial failure; a failed
BP save after tuning reports only tuning. Only these two packages can appear in the script's list;
the manual StateTree save is separate. No purchased asset, GASP, DefaultLevel or other package is saved.

## Regenerated stub audit

Read-only stub: `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`, generated for
built integration 78c9437 with AME classes. SHA256:
`a0fe93a89c5faa02a364fa10372e8be07793c35719edd173d6922ce10f4de414`.
Line numbers below refer to that file. The task-base rebuild changes inheritance eligibility;
it adds no Python API used by this script. Recheck this inventory if the rebuilt stub differs.

| Calls used (including inherited methods) | Stub evidence |
| --- | --- |
| Object.static_class, get_name, get_path_name, modify, get/set_editor_property | 215, 250, 265, 275, 285–290 |
| StructBase.get_editor_property, export_text | 354, 369 |
| load_asset, get_default_object, get_editor_subsystem | 847531, 847549, 847717 |
| UnrealEditorSubsystem.get_game_world | 767286; read-only PIE guard |
| EditorAssetLibrary.does_asset_exist, save_loaded_asset | 418660, 418311; save only exact allowed roots |
| EditorLoadingAndSavingUtils.get_dirty_content_packages | 360320; enumeration only |
| AssetToolsHelpers.get_asset_tools; AssetTools.create_asset | 282138, 387766; explicit name/path/class/factory, overwrite default false |
| DataAssetFactory constructor and data_asset_class | 569604; transient factory, EditAnywhere native factory header |
| BlueprintEditorLibrary.create_blueprint_asset_with_parent, get_blueprint_parent_class, compile_blueprint | 391869, 391606, 391883; bool compilation result checked |
| Blueprint.generated_class | 423857; fresh CDO fetched after compile |
| StateTreeEditorData.get_editor_data | 354806; reads only |
| SkeletalMeshComponent.get/set_skeletal_mesh_asset, set_anim_instance_class | 830315, 829597, 829791; template, no live anim evaluation |
| StaticMeshComponent.set_static_mesh | 789627; returned bool checked |
| Component.get_material/set_material | inherited rendering API 466306/466108 and 619365/618419; positional index/material args |
| SceneComponent.does_socket_exist, get_attach_parent, get_attach_socket_name, attach_to_component | 464591, 464573, 464564, 464203; attachment explicitly supports unregistered components, weld=false |
| StateTreeComponent.set_state_tree, set_start_logic_automatically | 635797, 635807; template logic is stopped, no StartLogic call |
| Vector, Rotator; AnimationMode.ANIMATION_BLUEPRINT; AttachmentRule.KEEP_RELATIVE | 86105, 85253, 9443, 9729; reflected constructors/enums, no asset side effect |

Types used in isinstance/static_class checks are exported: DroneCharacter (683821), DroneTuning
(373331), Blueprint (423673), StateTree (559912), StateTreeComponentSchema (481313), SkeletalMesh
(622115), StaticMesh (465981) and MaterialInterface (302996). These checks load/read dependencies without modifying them.

### Every property read/write and instance/template rule

| Property | Access/owner and metadata audit |
| --- | --- |
| DataAssetFactory.data_asset_class | Write transient factory only; stub 569604 RW; native UDataAssetFactory.h EditAnywhere, not DisableEditOnInstance. |
| DroneCharacter.tuning | Write child Blueprint CDO only; stub 683821 RW. Source DroneCharacter.h EditDefaultsOnly (DisableEditOnInstance). Never a placed/PIE actor. |
| DroneCharacter.mesh/gun/autonomy | Read only (VisibleAnywhere/BlueprintReadOnly). Never replace these component pointers. Each pointed object must be owned by the BP package before any setter. |
| Component.relative_location/relative_rotation/relative_scale3d | New BP component templates only; stub SceneComponent 463785 RW; native SceneComponent.h:138–150 EditAnywhere. Existing offsets preserved. |
| SkeletalMeshComponent.animation_mode | Child template write; stub 828777 RW; native SkeletalMeshComponent.h:693 EditAnywhere. Static reference-pose intent, no animation asset. |
| SkeletalMeshComponent.anim_class | Read; write through set_anim_instance_class(None). Native property at :394 EditAnywhere/Setter, not instance-disabled. No pack ABP assignment. |
| SkeletalMesh asset / StaticMeshComponent.static_mesh | Read/write via native owning setters; stub static_mesh RW. Default components, not purchased mesh objects. |
| Component.override_materials | Read only as a list; actual changes use set_material(index, value/None). Native MeshComponent.h:29–31 explicitly warns against direct array writes due GC/render thread. |
| Attach parent/socket | Read getters; update through attach_to_component on two verified BP-owned templates, not private attachment fields. Native Gun is already mesh-parented; select skill_join bone; weld=false. |
| StateTreeComponent.state_tree_ref / StateTreeReference.state_tree | Read (stub 635747 / 177997). SetStateTree owns updates; native component header :172 EditAnywhere. |
| StateTreeComponent.start_logic_automatically | Read, update through setter; native header :186 EditAnywhere. Not forced on a running component. |
| EditorData.schema/sub_trees; schema.context_actor_class; root.tasks/children; editor node.node | Read only. Stub 354722, 481313, 354832, 177629. No schema replacement, root insertion, node or binding writes. EditorData schema is EditDefaultsOnly; SubTrees/EditorBindings lack editable flags, another reason not to bypass the UI. |

Native source audited under `/Users/Shared/Epic Games/UE_5.8`; project metadata from the rebased
Drone headers. Blueprint compilation and CDO property persistence still require the actual lead run;
private offline doubles prove guard/idempotence/save-list behavior, not engine serialization.
InstancedStruct.cpp:295–306 confirms export_text prefixes the script-struct path used for task validation.
EditorAssetLibrary.h:255–262 documents whole-package saves and a bool result; the script handles
partial failure explicitly because no multi-package transaction is provided by that call.
