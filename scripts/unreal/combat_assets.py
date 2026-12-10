"""Lead only: scripts/editor-py scripts/unreal/combat_assets.py

Combat's seven reserved non-animation assets, or --engineer-only for the visual repair.
No levels, placed actors, montages, skeletons or other packages saved.
API/property audit and the single manual socket step: docs/a10/m1-assets-audit.md.
"""
import argparse
import json

import unreal

ENGINEER = "/Game/AME/Engineer/BP_Engineer_CMC"
MESH = "/Game/AME/Engineer/Meshes/SKM_Engineer_Gameplay"
MOVESET = "/Game/AME/Engineer/Data/DA_EngineerMoveset"
LIGHT = "/Game/AME/Engineer/Input/IA_EngineerLight"
HEAVY = "/Game/AME/Engineer/Input/IA_EngineerHeavy"
CONTEXT = "/Game/AME/Engineer/Input/IMC_EngineerCombat"
TARGET = "/Game/AME/Combat/Fixtures/BP_TrainingTarget"
RESERVED = (MESH, MOVESET, LIGHT, HEAVY, CONTEXT, ENGINEER, TARGET)
PARENT = "/Game/Blueprints/SandboxCharacter_CMC.SandboxCharacter_CMC_C"
SOURCE_MESH = "/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin"
CUBE = "/Engine/BasicShapes/Cube"
MECHANIC_GIRL = "/Game/AME/MechanicGirl/BP_MechanicGirl.BP_MechanicGirl_C"


def require(condition, message):
    if not condition:
        raise RuntimeError("Combat assets: " + message)


def owned(obj):
    require(obj is not None, "Missing owned object")
    require(obj.get_package().get_name() in RESERVED, "Refusing mutation outside reserved packages: " + obj.get_name())
    return obj


def configure(obj, **properties):
    owned(obj)
    for name, value in properties.items():
        obj.set_editor_property(name, value)


def asset(path, expected, factory=None):
    require(path in RESERVED, "Unreserved asset path: " + path)
    result = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if result is None:
        require(factory is not None, "Missing required asset: " + path)
        folder, name = path.rsplit("/", 1)
        result = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, expected, factory)
    require(isinstance(result, expected), "Wrong asset type or failed creation: " + path)
    return owned(result)


def blueprint(path, parent):
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent)  # transient factory, not an actor instance
    bp = asset(path, unreal.Blueprint, factory)
    require(unreal.BlueprintEditorLibrary.get_blueprint_parent_class(bp) == parent, "Unexpected parent: " + path)
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), "Blueprint compile failed: " + path)
    return bp


def component(bp, cls, name, parent_handle=None, existing_only=False):
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    handles = subsystem.k2_gather_subobject_data_for_blueprint(bp)
    matches = []
    for handle in handles:
        data = library.get_data(handle)
        if isinstance(library.get_associated_object(data), cls):
            matches.append((handle, library.get_object_for_blueprint(data, bp)))
    require(len(matches) <= 1, "Duplicate " + cls.__name__ + " components in " + bp.get_name())
    if matches:
        handle, obj = matches[0]
    else:
        require(not existing_only, "Required inherited component missing: " + name)
        require(bool(handles), "No Blueprint subobject root: " + bp.get_name())
        handle, reason = subsystem.add_new_subobject(unreal.AddNewSubobjectParams(
            parent_handle=parent_handle if parent_handle is not None else handles[0],
            new_class=cls, blueprint_context=bp))
        require(not str(reason), "Component creation failed: " + str(reason))
        require(library.is_handle_valid(handle), "Invalid new component handle: " + name)
        require(subsystem.rename_subobject(handle, name), "Component rename failed: " + name)
        obj = library.get_object_for_blueprint(library.get_data(handle), bp)
    return handle, owned(obj)


def asc(bp, team, abilities):
    _, value = component(bp, unreal.AMEAbilitySystemComponent, "AME_AbilitySystem")
    granted = list(value.get_editor_property("startup_abilities"))
    for ability in abilities:
        if ability.static_class() not in granted:
            granted.append(ability.static_class())
    configure(value, team_id=team, initial_max_health=100.0, initial_max_energy=100.0,
              startup_abilities=granted)


def inputs():
    actions = []
    for path in (LIGHT, HEAVY):
        value = asset(path, unreal.InputAction, unreal.InputAction_Factory())
        # Core binds Started: Boolean actions with no extra triggers fire once per press.
        configure(value, value_type=unreal.InputActionValueType.BOOLEAN, consume_input=True,
                  triggers=[], modifiers=[])
        actions.append(value)
    context = asset(CONTEXT, unreal.InputMappingContext, unreal.InputMappingContext_Factory())
    for action, keys in zip(actions, (("LeftMouseButton", "Gamepad_FaceButton_Left"),
                                     ("Gamepad_FaceButton_Top",)), strict=True):
        context.unmap_all_keys_from_action(action)
        for name in keys:
            key = unreal.Key()
            key.set_editor_property("key_name", name)  # transient struct
            context.map_key(action, key)
    return actions + [context]


def tune(move, damage):
    move.set_editor_property("damage", damage)
    move.set_editor_property("block_chip_fraction", 0.05)
    return move


def blade(start, end):
    value = unreal.AMEBlade()
    value.set_editor_property("start", start)
    value.set_editor_property("end", end)
    value.set_editor_property("radius", 4.0)
    return value


def moveset():
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.AMEBladeMoveset)
    value = asset(MOVESET, unreal.AMEBladeMoveset, factory)
    # This script never creates/edits montages. An authored chain keeps its own tuning. A new moveset gets one
    # light and one heavy step to assign a clip to.
    for chain, damage in (("light_chain", 20.0), ("heavy_chain", 40.0)):
        if not value.get_editor_property(chain):
            configure(value, **{chain: [tune(unreal.AMEBladeMove(), damage)]})
    # Every strike traces both daggers.
    if not value.get_editor_property("blades"):
        configure(value, blades=[blade("dagger_base", "dagger_tip"), blade("dagger_base_l", "dagger_tip_l")])
    return value


def engineer_visual(bp, hidden, visual_class):
    # Read-only GASP assets reference GM_Sandbox -> AC_VisualOverrideManager -> SetChildActorClass.
    # Reuse its existing VisualOverride SCS slot; ChildActorComponent supplies spawn/attachment/cleanup.
    handle, visual = component(bp, unreal.ChildActorComponent, "VisualOverride", existing_only=True)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    data = library.get_data(handle)
    require(str(library.get_variable_name(data)) == "VisualOverride", "Unexpected GASP visual slot")
    parent = library.get_associated_object(library.get_data(library.get_parent_handle(data)))
    require(isinstance(parent, unreal.SkeletalMeshComponent) and parent.get_name() == hidden.get_name(),
            "GASP VisualOverride must remain attached to the hidden montage mesh")
    if visual.get_editor_property("child_actor_class") != visual_class:
        visual.set_child_actor_class(visual_class)
    configure(visual, visible=True, hidden_in_game=False)
    # Never propagate to the visual attached beneath this mesh. Always-refresh pose remains enabled.
    owned(hidden).set_visibility(False, False)
    hidden.set_hidden_in_game(True, False)
    return visual


def engineer(parent, mesh, tuning, visual_class):
    bp = blueprint(ENGINEER, parent)
    cdo = owned(unreal.get_default_object(bp.generated_class()))
    configure(cdo, replicates=True, replicate_movement=True)
    # Native Character mesh is a child CDO subobject, not the GASP parent's template.
    hidden = owned(cdo.get_editor_property("mesh"))
    original_anim = hidden.get_editor_property("anim_class")
    hidden.set_skeletal_mesh_asset(mesh)
    configure(hidden,
              visibility_based_anim_tick_option=unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES,
              enable_update_rate_optimizations=False)
    require(hidden.get_editor_property("anim_class") == original_anim, "Hidden mesh anim class changed")
    engineer_visual(bp, hidden, visual_class)
    asc(bp, 0, [unreal.AMEBladeLightAttack, unreal.AMEBladeHeavyAttack])
    _, blade = component(bp, unreal.AMEBladeTraceComponent, "AME_BladeTrace")
    configure(blade, moveset=tuning)
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), "Engineer final compile failed")
    final_mesh = unreal.get_default_object(bp.generated_class()).get_editor_property("mesh")
    require(final_mesh.get_skeletal_mesh_asset() == mesh, "Engineer mesh override lost during compile")
    require(final_mesh.get_editor_property("anim_class") == original_anim, "Engineer ABP override changed")
    require(not final_mesh.get_editor_property("enable_update_rate_optimizations"), "Engineer URO override lost")
    require(final_mesh.get_editor_property("visibility_based_anim_tick_option")
            == unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES, "Engineer pose tick override lost")
    _, final_visual = component(bp, unreal.ChildActorComponent, "VisualOverride", existing_only=True)
    require(final_visual.get_editor_property("child_actor_class") == visual_class, "Mechanic Girl override lost")
    require(final_mesh.get_editor_property("hidden_in_game") and not final_mesh.get_editor_property("visible"),
            "Hidden mannequin visibility override lost")
    return bp


def target(cube):
    bp = blueprint(TARGET, unreal.Pawn.static_class())
    cdo = owned(unreal.get_default_object(bp.generated_class()))
    configure(cdo, replicates=True, replicate_movement=True, auto_possess_ai=unreal.AutoPossessAI.DISABLED)
    capsule_handle, capsule = component(bp, unreal.CapsuleComponent, "AME_TargetCollision")
    capsule.set_capsule_size(35.0, 90.0, False)
    capsule.set_collision_profile_name("Pawn", False)
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    root = subsystem.k2_gather_subobject_data_for_blueprint(bp)[0]
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    if not library.is_root_component(library.get_data(capsule_handle)):
        require(subsystem.make_new_scene_root(root, capsule_handle, bp), "Could not set target capsule root")
    visual_handle, visual = component(bp, unreal.StaticMeshComponent, "AME_TargetVisual", capsule_handle)
    if not library.is_attached_to(library.get_data(visual_handle), capsule_handle):
        require(subsystem.attach_subobject(capsule_handle, visual_handle), "Could not attach target visual")
    # UE 5.8 StaticMeshComponent.cpp:2366 returns false for an already assigned mesh, not just errors.
    if visual.get_editor_property("static_mesh") != cube:
        require(visual.set_static_mesh(cube), "Could not assign target cube")
    configure(visual, relative_scale3d=unreal.Vector(0.5, 0.5, 1.8), relative_location=unreal.Vector(0, 0, 0))
    visual.set_collision_profile_name("NoCollision", False)
    asc(bp, 1, [])
    require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), "Target final compile failed")
    final_cdo = unreal.get_default_object(bp.generated_class())
    require(final_cdo.get_editor_property("replicates"), "Target replication default lost")
    require(final_cdo.get_editor_property("auto_possess_ai") == unreal.AutoPossessAI.DISABLED,
            "Target passive possession default lost")
    return bp


def save_assets(objects, engineer_only=False):
    expected = (ENGINEER,) if engineer_only else RESERVED
    require(tuple(obj.get_package().get_name() for obj in objects) == expected, "Unexpected save set")
    for obj in objects:
        owned(obj)
        require(unreal.EditorAssetLibrary.save_loaded_asset(obj, only_if_is_dirty=False),
                "Save failed: " + obj.get_package().get_name())
        print("COMBAT_SAVED_PACKAGE " + obj.get_package().get_name())
    print("COMBAT_SAVED_PACKAGES " + json.dumps(list(expected)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engineer-only", action="store_true", help="Update/save only the existing engineer Blueprint")
    args = parser.parse_args()
    # Combat runs first. No dependency on Core or drone *assets*: only their already-built shared native Core classes.
    for name in ("AMEAbilitySystemComponent", "AMEBladeTraceComponent", "AMEBladeMoveset",
                 "AMEBladeLightAttack", "AMEBladeHeavyAttack"):
        require(hasattr(unreal, name), "Regenerated AME stub/module required; missing unreal." + name)
    parent = unreal.load_class(None, PARENT)
    visual_class = unreal.load_class(None, MECHANIC_GIRL)
    require(visual_class is not None, "Missing Mechanic Girl visual: " + MECHANIC_GIRL)
    if args.engineer_only:
        require(parent is not None, "Missing GASP CMC parent: " + PARENT)
        # Existing dependencies only: no tuning/input/mesh/target mutation in this repair mode.
        asset(ENGINEER, unreal.Blueprint)
        bp = engineer(parent, asset(MESH, unreal.SkeletalMesh), asset(MOVESET, unreal.AMEBladeMoveset), visual_class)
        save_assets([bp], engineer_only=True)
        print("COMBAT_VISUAL_CONFIGURED: inherited VisualOverride -> BP_MechanicGirl; lead PIE verification pending.")
        return
    source = unreal.load_asset(SOURCE_MESH)
    cube = unreal.load_asset(CUBE)
    require(parent is not None, "Missing GASP CMC parent: " + PARENT)
    require(isinstance(source, unreal.SkeletalMesh), "Missing UEFN source mesh: " + SOURCE_MESH)
    require(isinstance(cube, unreal.StaticMesh), "Missing engine cube: " + CUBE)
    # Preflight every existing destination before modifying any of them.
    types = (unreal.SkeletalMesh, unreal.AMEBladeMoveset, unreal.InputAction, unreal.InputAction,
             unreal.InputMappingContext, unreal.Blueprint, unreal.Blueprint)
    for path, cls in zip(RESERVED, types, strict=True):
        if unreal.EditorAssetLibrary.does_asset_exist(path):
            existing = asset(path, cls)
            if path in (ENGINEER, TARGET):
                expected = parent if path == ENGINEER else unreal.Pawn.static_class()
                require(unreal.BlueprintEditorLibrary.get_blueprint_parent_class(existing) == expected,
                        "Unexpected existing Blueprint parent: " + path)
    if not unreal.EditorAssetLibrary.does_asset_exist(MESH):
        require(unreal.EditorAssetLibrary.duplicate_asset(SOURCE_MESH, MESH) is not None, "Mesh copy failed")
    mesh = asset(MESH, unreal.SkeletalMesh)
    require(mesh.get_editor_property("skeleton") == source.get_editor_property("skeleton"), "Mesh skeleton mismatch")
    tuning = moveset()
    input_assets = inputs()
    engineer_bp = engineer(parent, mesh, tuning, visual_class)
    target_bp = target(cube)
    objects = [mesh, tuning, *input_assets, engineer_bp, target_bp]
    save_assets(objects)
    sockets = {name: mesh.find_socket_and_index(name)[0] for name in ("dagger_base", "dagger_tip")}
    missing = [name for name, socket in sockets.items() if socket is None or socket.get_outer() != mesh]
    if missing:
        print("COMBAT_MANUAL_REQUIRED mesh-only right-hand sockets: " + ", ".join(missing))
    print("COMBAT_READY_FOR_CORE: seven assets saved; montages skipped; combat acceptance pending animation/socket slots.")


if __name__ == "__main__":
    main()
