"""Lead only: scripts/editor-py scripts/unreal/drone_assets.py (PIE stopped).

Requires rebuilt CommonBase task fix and the one-time StateTree UI step documented in
docs/a20/m1-assets-api-audit.md. Python cannot set the factory schema, author bindings
or compile that tree. No Blueprint graph edit is needed: configure its component CDO.
Creates missing tuning/BP, repairs owned defaults, preserves existing tuning/visual offsets.
Prints DRONE_SAVED_PACKAGES with successful saves, including on partial failure.
"""

import json

ROOT = "/Game/AME/Drone"
BP = ROOT + "/BP_ProjectDrone"
TUNING = ROOT + "/Data/DA_DroneTuning"
TREE = ROOT + "/ST_DroneFlight"
RESERVED = frozenset((BP, TUNING, TREE))
ART = "/Game/AdvancedCompanionDroneSystem/Mesh/Drone/"
BODY = ART + "Legacy/SKM_LegacyDrone"
GUN = ART + "Legacy/SM_LegacySkillGun"
BODY_MATERIAL = ART + "Materials/Legacy/MI_LegacyDrone"
GUN_MATERIAL = ART + "Materials/Legacy/MI_LegacySkillGun"
GUN_BONE = "skill_join"  # Name present in the purchased Legacy skeleton; assert on loaded mesh too.
DEPENDENCIES = (
    "/Game/AME/Engineer/BP_Engineer_CMC",
    "/Game/AME/Engineer/Input/IA_EngineerLight",
    "/Game/AME/Engineer/Input/IA_EngineerHeavy",
    "/Game/AME/Engineer/Input/IMC_EngineerCombat",
    "/Game/AME/Combat/Fixtures/BP_TrainingTarget",
    "/Game/AME/Core/BP_AMEGameMode",
    "/Game/AME/Core/BP_AMEPlayerController",
    "/Game/AME/Core/Input/IMC_DroneCommands",
    "/Game/AME/Core/Input/IMC_DroneFlight",
    "/Game/AME/Core/Input/IA_DroneRadial",
    "/Game/AME/Core/Input/IA_DroneSelect",
    "/Game/AME/Core/Input/IA_DroneMove",
    "/Game/AME/Core/Input/IA_DroneLift",
    "/Game/AME/Core/Input/IA_DroneLook",
)
MANUAL = (
    f"Create/compile/save {TREE} in the StateTree editor: StateTreeComponentSchema, "
    "Context Actor Class=DroneCharacter, one root state with AME Drone Flight task, "
    "task Drone bound to Actor context. Then rerun this script. See docs/a20/m1-assets-api-audit.md."
)


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def owned(obj, package):
    require(package in RESERVED, f"Unreserved write target: {package}")
    require(obj and obj.get_path_name().split(".", 1)[0] == package,
            f"Refusing foreign/default-native object for {package}: {obj}")
    return obj


def author(unreal):
    """API argument permits private offline doubles; the entry point uses real unreal."""
    saved = []
    try:
        require(not unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world(), "Stop PIE first")
        missing = [p for p in DEPENDENCIES if not unreal.EditorAssetLibrary.does_asset_exist(p)]
        require(not missing, "Run the combat, then the Core asset slots first. Missing: " + ", ".join(missing))

        def load(path, cls):
            asset = unreal.load_asset(path)
            require(isinstance(asset, cls), f"Missing/wrong type {cls.__name__}: {path}")
            return asset

        # All dependencies and manual work are checked before creating or modifying our assets.
        require(unreal.EditorAssetLibrary.does_asset_exist(TREE), MANUAL)
        tree = owned(load(TREE, unreal.StateTree), TREE)
        require(TREE not in {p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()},
                "Compile and save the manual StateTree first. " + MANUAL)
        data = unreal.StateTreeEditorData.get_editor_data(tree)
        require(data, MANUAL)
        schema = data.get_editor_property("schema")
        require(isinstance(schema, unreal.StateTreeComponentSchema), MANUAL)
        require(schema.get_editor_property("context_actor_class") == unreal.DroneCharacter.static_class(), MANUAL)
        roots = data.get_editor_property("sub_trees")
        require(len(roots) == 1, MANUAL)
        tasks = roots[0].get_editor_property("tasks")
        require(not roots[0].get_editor_property("children") and len(tasks) == 1, MANUAL)
        require("/Script/AME.DroneFlightTask" in tasks[0].get_editor_property("node").export_text(), MANUAL)
        # Binding/compiled-state validation has no exposed API; lead must compile successfully in UI.
        body = load(BODY, unreal.SkeletalMesh)
        gun_asset = load(GUN, unreal.StaticMesh)
        body_material = load(BODY_MATERIAL, unreal.MaterialInterface)
        gun_material = load(GUN_MATERIAL, unreal.MaterialInterface)
        tuning = owned(load(TUNING, unreal.DroneTuning), TUNING) if unreal.EditorAssetLibrary.does_asset_exist(TUNING) else None
        bp = owned(load(BP, unreal.Blueprint), BP) if unreal.EditorAssetLibrary.does_asset_exist(BP) else None
        if bp:
            require(unreal.BlueprintEditorLibrary.get_blueprint_parent_class(bp) == unreal.DroneCharacter.static_class(),
                    f"{BP} must directly derive from DroneCharacter")
        changed = set()
        if tuning is None:
            factory = unreal.DataAssetFactory()
            factory.set_editor_property("data_asset_class", unreal.DroneTuning.static_class())
            tuning = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                "DA_DroneTuning", ROOT + "/Data", unreal.DroneTuning.static_class(), factory)
            owned(tuning, TUNING)  # Native constructor supplies tuning defaults; preserve existing tuning on reruns.
            changed.add(TUNING)
        new_bp = bp is None
        if new_bp:
            bp = unreal.BlueprintEditorLibrary.create_blueprint_asset_with_parent(BP, unreal.DroneCharacter.static_class())
            owned(bp, BP)
            changed.add(BP)
        if new_bp or not bp.generated_class():
            require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), f"Initial compile failed: {BP}")
            changed.add(BP)

        def defaults():
            cdo = owned(unreal.get_default_object(bp.generated_class()), BP)
            components = [owned(cdo.get_editor_property(p), BP) for p in ("mesh", "gun", "autonomy")]
            return (cdo, *components)

        cdo, mesh, gun, autonomy = defaults()

        def edit(obj, current, value, setter):
            owned(obj, BP)
            if current != value:
                obj.modify()
                setter(value)
                changed.add(BP)

        def prop(obj, name, value):
            edit(obj, obj.get_editor_property(name), value, lambda v: obj.set_editor_property(name, v))

        prop(cdo, "tuning", tuning)  # EditDefaultsOnly: CDO, never a placed actor.
        edit(mesh, mesh.get_skeletal_mesh_asset(), body, mesh.set_skeletal_mesh_asset)
        prop(mesh, "animation_mode", unreal.AnimationMode.ANIMATION_BLUEPRINT)
        edit(mesh, mesh.get_editor_property("anim_class"), None, mesh.set_anim_instance_class)
        edit(gun, gun.get_editor_property("static_mesh"), gun_asset,
             lambda v: require(gun.set_static_mesh(v), "Gun mesh assignment rejected"))
        for component, material in ((mesh, body_material), (gun, gun_material)):
            # MeshComponent.h: OverrideMaterials must use SetMaterial (GC/render-thread safety).
            for index, override in enumerate(component.get_editor_property("override_materials")):
                if index > 0 and override is not None:
                    edit(component, override, None, lambda v, i=index, c=component: c.set_material(i, v))
            edit(component, component.get_material(0), material, lambda v, c=component: c.set_material(0, v))
        require(mesh.does_socket_exist(GUN_BONE), "Legacy body lacks required skill_join bone/socket")
        if gun.get_attach_parent() != mesh or str(gun.get_attach_socket_name()) != GUN_BONE:
            owned(mesh, BP)
            gun.modify()
            mesh.modify()
            rule = unreal.AttachmentRule.KEEP_RELATIVE
            require(gun.attach_to_component(mesh, GUN_BONE, rule, rule, rule, False), "Gun attachment rejected")
            changed.add(BP)
        if new_bp:
            for component in (mesh, gun):
                prop(component, "relative_location", unreal.Vector(0, 0, 0))
                prop(component, "relative_rotation", unreal.Rotator(0, 0, 0))
                prop(component, "relative_scale3d", unreal.Vector(1, 1, 1))
        reference = autonomy.get_editor_property("state_tree_ref")
        edit(autonomy, reference.get_editor_property("state_tree"), tree, autonomy.set_state_tree)
        edit(autonomy, autonomy.get_editor_property("start_logic_automatically"), False,
             autonomy.set_start_logic_automatically)
        if BP in changed:
            bp.modify()
            require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), f"Configured compile failed: {BP}")
        # Re-fetch after compilation/reinstancing: never save defaults that compilation lost.
        cdo, mesh, gun, autonomy = defaults()
        require(cdo.get_editor_property("tuning") == tuning and mesh.get_skeletal_mesh_asset() == body
                and gun.get_editor_property("static_mesh") == gun_asset, "Blueprint compile lost assigned defaults")
        require(gun.get_attach_parent() == mesh and str(gun.get_attach_socket_name()) == GUN_BONE,
                "Blueprint compile lost gun attachment")
        require(autonomy.get_editor_property("state_tree_ref").get_editor_property("state_tree") == tree
                and not autonomy.get_editor_property("start_logic_automatically"), "Blueprint compile lost StateTree reference")
        require(mesh.get_editor_property("anim_class") is None
                and mesh.get_editor_property("animation_mode") == unreal.AnimationMode.ANIMATION_BLUEPRINT
                and mesh.get_material(0) == body_material
                and gun.get_material(0) == gun_material, "Blueprint compile lost static Legacy visual defaults")
        # UE 5.8 EditorAssetLibrary.h:255–262 saves one whole package and returns
        # bool, with no multi-package transaction. A failed prior save can leave
        # correct dirty defaults: finish only our two packages on a rerun.
        dirty = {p.get_name() for p in unreal.EditorLoadingAndSavingUtils.get_dirty_content_packages()}
        for path, asset in ((TUNING, tuning), (BP, bp)):
            if path in changed or path in dirty:
                owned(asset, path)
                require(unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False), f"Save failed: {path}")
                saved.append(path)
    finally:
        print("DRONE_SAVED_PACKAGES=" + json.dumps(saved))
    return saved


if __name__ == "__main__":
    import unreal

    author(unreal)
