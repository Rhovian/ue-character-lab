"""Lead only: scripts/editor-py scripts/build_greybox.py [--view combat|drone|interaction].

Build /Game/AME/Test/L_Greybox, or position the editor camera for Saved/Reviews/5/<zone>.png.
Tracked so the greybox can be rebuilt. Only builder-tagged actors in this map are replaced on rerun;
other packages' actors survive. Maintains its own traversable child Blueprint; never saves vendor
meshes/Blueprints, unrelated levels or config.
"""
import argparse
import json
import sys
from pathlib import Path

import unreal

MAP = "/Game/AME/Test/L_Greybox"
TRAVERSABLE = "/Game/AME/World/Greybox/BP_SuperGridTraversable"
EXTERNAL = "/Game/__ExternalActors__/AME/Test/L_Greybox/"
TAG = "AME_Greybox_Builder_5"
MESH_ROOT = "/Game/SuperGrid/StarterPack/Source/New/SuperGrid_"
VIEWS = {  # cm; Rotator(pitch, yaw, roll); lead takes the captures after the PIE movement check.
    "combat": ((0, -3200, 2400), (-35, 90, 0)),
    "drone": ((4500, -3000, 2300), (-38, 90, 0)),
    "interaction": ((7900, -1900, 1900), (-45, 90, 0)),
}


def traversable_child(mesh):
    """Preserve the GASP class cast, collision and ledge functions; edit only our child templates."""
    path = TRAVERSABLE
    parent = unreal.load_class(None, "/Game/Levels/LevelPrototyping/LevelBlock_Traversable.LevelBlock_Traversable_C")
    assert parent, "Missing GASP traversable parent"
    bp = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
    if not bp:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent)
        bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "BP_SuperGridTraversable", "/Game/AME/World/Greybox", unreal.Blueprint, factory)
    assert bp and unreal.BlueprintEditorLibrary.get_blueprint_parent_class(bp) == parent, "Unexpected child/parent"
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    handles = subsystem.k2_gather_subobject_data_for_blueprint(bp)
    visual = None
    for handle in handles:
        # UE 5.8 SubobjectData.cpp:256-294 creates CHILD overrides for inherited SCS components.
        component = library.get_object_for_blueprint(library.get_data(handle), bp)
        if not isinstance(component, (unreal.StaticMeshComponent, unreal.TextRenderComponent)):
            continue
        assert component.get_package().get_name() == path, "Refusing to edit a vendor component template"
        if component.get_name().startswith("SuperGridVisual"):
            visual = component
        else:
            component.set_visibility(False)  # inherited cube stays queryable via TraversalObjectPreset
            component.set_hidden_in_game(True)
    if not visual:
        handle, reason = subsystem.add_new_subobject(unreal.AddNewSubobjectParams(
            parent_handle=handles[0], new_class=unreal.StaticMeshComponent, blueprint_context=bp))
        assert not str(reason), str(reason)
        assert subsystem.rename_subobject(handle, "SuperGridVisual"), "Could not name visual component"
        visual = library.get_object_for_blueprint(library.get_data(handle), bp)
    assert visual.get_package().get_name() == path
    bounds = mesh.get_bounds()
    scale = unreal.Vector(50 / bounds.box_extent.x, 50 / bounds.box_extent.y, 50 / bounds.box_extent.z)
    visual.set_editor_property("static_mesh", mesh)
    visual.set_editor_property("relative_scale3d", scale)
    visual.set_editor_property("relative_location", unreal.Vector(50, 50, 50) - bounds.origin * scale)
    visual.set_collision_profile_name("NoCollision")
    assert unreal.BlueprintEditorLibrary.compile_blueprint(bp), "Traversable child compile failed"
    assert unreal.EditorAssetLibrary.save_loaded_asset(bp), "Traversable child save failed"
    return bp.generated_class()


def build(levels, editor, actors):
    saving = unreal.EditorLoadingAndSavingUtils
    # Native new_level/load_level discard the current map without saving (Python stub documentation).
    # Refuse unrelated dirty work; a partial build may leave our own map/actors dirty and is rerunnable.
    allowed = {MAP, TRAVERSABLE}
    current = editor.get_editor_world()
    if current.get_package().get_name() == MAP:
        allowed.update(a.get_package().get_name() for a in actors.get_all_level_actors()
                       if a.get_level() == current.get_world_settings().get_level() and a.actor_has_tag(TAG))
    dirty = list(saving.get_dirty_map_packages()) + list(saving.get_dirty_content_packages())
    unrelated = [p.get_name() for p in dirty if p.get_name() not in allowed]
    assert not unrelated, "Save/revert unrelated dirty packages before building: " + ", ".join(unrelated)
    created, measured, dummy_meshes = [], {}, []
    proxy_counts = {"box": 0, "capsule": 0}
    meshes = {key: unreal.load_asset(MESH_ROOT + key) for key in ("Box", "CylinderFull")}
    mesh_tools = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    for key, mesh in meshes.items():
        assert mesh, f"Missing SuperGrid {key}"
        bounds = mesh.get_bounds()
        extent = bounds.box_extent
        assert min(extent.x, extent.y, extent.z) > 0, f"Degenerate {key} bounds"
        measured[key] = {"origin": [bounds.origin.x, bounds.origin.y, bounds.origin.z],
                         "size": [2 * extent.x, 2 * extent.y, 2 * extent.z],
                         "source_simple_collision_count": mesh_tools.get_simple_collision_count(mesh)}

    game_mode = unreal.load_class(None, "/Game/Blueprints/GM_Sandbox.GM_Sandbox_C")
    dummy = unreal.load_class(None, "/Game/Levels/LevelPrototyping/TargetDummy.TargetDummy_C")
    assert game_mode and dummy, "Missing GM_Sandbox or GASP TargetDummy"
    if unreal.EditorAssetLibrary.does_asset_exist(MAP):
        assert levels.load_level(MAP), "Could not load greybox"
    else:
        assert levels.new_level(MAP, False), "Could not create greybox"
    traversable = traversable_child(meshes["Box"])
    world = editor.get_editor_world()
    assert world.get_package().get_name() == MAP
    settings = world.get_world_settings()
    level = settings.get_level()
    # Non-partitioned OFPA: Level.h bUseExternalActors applies to newly spawned actors.
    level.set_editor_property("use_external_actors", True)
    settings.set_editor_property("default_game_mode", game_mode)
    packages = {MAP: world.get_package()}
    for actor in actors.get_all_level_actors():
        if actor.get_level() == level and actor.actor_has_tag(TAG):
            package = actor.get_package()
            assert actor.is_package_external() and package.get_name().startswith(EXTERNAL)
            packages[package.get_name()] = package
            assert actors.destroy_actor(actor), "Could not remove builder actor"

    def spawn(cls, name, position, rotation=(0, 0, 0)):
        position = position if isinstance(position, unreal.Vector) else unreal.Vector(*position)
        actor = actors.spawn_actor_from_class(cls, position, unreal.Rotator(*rotation))
        assert actor, name
        assert actor.get_level() == level and actor.is_package_external(), f"Not external: {name}"
        actor.set_actor_label(name)
        actor.set_editor_property("tags", list(actor.get_editor_property("tags")) + [TAG])
        package = actor.get_package()
        assert package.get_name().startswith(EXTERNAL), package.get_name()
        packages[package.get_name()] = package
        created.append(actor)
        return actor

    def on_ground(actor):
        origin, extent = actor.get_actor_bounds(False)
        position = actor.get_actor_location()
        position.z -= origin.z - extent.z
        actor.set_actor_location(position, False, True)

    def collision_proxy(actor, origin, size, key):
        # AddNewSubobject's native instance path calls AddInstanceComponent/RegisterComponent, so the
        # shape is serialized in this actor's external package. SubobjectDataSubsystem.cpp:1155-1206.
        # Actor.AddComponentByClass is ScriptNoExport; use the exported editor instance API instead.
        subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
        root = subsystem.k2_gather_subobject_data_for_instance(actor)[0]
        shape = unreal.BoxComponent if key == "Box" else unreal.CapsuleComponent
        handle, reason = subsystem.add_new_subobject(unreal.AddNewSubobjectParams(parent_handle=root, new_class=shape))
        assert not str(reason), str(reason)
        library = unreal.SubobjectDataBlueprintFunctionLibrary
        proxy = library.get_associated_object(library.get_data(handle))
        assert isinstance(proxy, shape) and proxy.get_owner() == actor, "Collision proxy is not an actor instance"
        proxy.set_mobility(unreal.ComponentMobility.STATIC)
        proxy.set_relative_location(origin, False, True)
        # SceneComponent.set_world_scale3d cancels nonuniform parent scale natively. Capsule dimensions
        # are thus world centimetres, not distorted by the tall/thin visual mesh's actor scale.
        proxy.set_world_scale3d(unreal.Vector(1, 1, 1))
        if key == "Box":
            proxy.set_box_extent(unreal.Vector(size[0] / 2, size[1] / 2, size[2] / 2))
        else:
            proxy.set_capsule_size(size[0] / 2, size[2] / 2)
            assert abs(proxy.get_scaled_capsule_radius() - size[0] / 2) < 0.01, "Scaled trunk radius mismatch"
            assert abs(proxy.get_scaled_capsule_half_height() - size[2] / 2) < 0.01, "Scaled trunk height mismatch"
        proxy.set_collision_profile_name("BlockAll")
        proxy.set_visibility(False)
        proxy_counts["box" if key == "Box" else "capsule"] += 1

    def block(name, center, size, key="Box", rotation=(0, 0, 0), ground=False):
        # Bounds/pivots are measured, not inferred from mesh names. Engine Transform handles rotations.
        # PythonStub Transform.transform_location supplies the scale/rotation operation; no custom matrix math.
        bounds = meshes[key].get_bounds()
        scale = unreal.Vector(size[0] / (2 * bounds.box_extent.x), size[1] / (2 * bounds.box_extent.y),
                              size[2] / (2 * bounds.box_extent.z))
        offset = unreal.Transform(rotation=unreal.Rotator(*rotation), scale=scale).transform_location(bounds.origin)
        actor = spawn(unreal.StaticMeshActor, name, unreal.Vector(*center) - offset, rotation)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        assert component.set_static_mesh(meshes[key]), name
        component.set_collision_profile_name("NoCollision")  # instance only; never change vendor BodySetup
        actor.set_actor_scale3d(scale)
        collision_proxy(actor, bounds.origin, size, key)
        if ground:
            on_ground(actor)
        return actor

    def sign(text, position, size=65):
        actor = spawn(unreal.TextRenderActor, text, position, (0, -90, 0))
        component = actor.get_component_by_class(unreal.TextRenderComponent)
        component.set_text(text)
        component.set_world_size(size)

    # Separate decks with 6 m wide, flush connecting paths. All dimensions are centimetres.
    for name, center, size in (
        ("Combat floor", (0, 0, -25), (4000, 3000, 50)),
        ("Drone floor", (4500, 0, -25), (3000, 3000, 50)),
        ("Interaction floor", (8000, 0, -25), (2000, 2000, 50)),
        ("West link", (2500, 0, -25), (1000, 600, 50)),
        ("East link", (6500, 0, -25), (1000, 600, 50)),
    ):
        block(name, center, size)
    sign("COMBAT", (-1700, -1400, 150), 100)
    sign("DRONE COURSE", (3100, -1400, 150), 90)
    sign("INTERACTION", (7100, -900, 350), 80)
    spawn(unreal.PlayerStart, "PlayerStart - GASP", (-1800, -950, 110))
    # Thin tilted box decks avoid assuming a particular wedge mesh's uphill axis; 50 degrees is intentionally steep.
    for x, angle in ((-1100, 10), (-200, 25), (700, 50)):
        block(f"Slope {angle} degrees", (x, 750, 0), (900, 400, 35), rotation=(angle, 90, 0), ground=True)
        sign(f"{angle} deg", (x - 180, 170, 80), 50)
    for x in (1320, 1680):  # 120 cm clear gap, 900 cm long; an adult capsule can pass.
        block("Narrow passage wall", (x, -400, 125), (240, 900, 250))
    for x in (-1000, -100, 800):
        target = spawn(dummy, "GASP TargetDummy + visible marker", (x, -650, 0))
        # The GASP asset references Cylinder/Sphere with MI_Transparent_Red, not a solid body.
        # Keep its Blueprint behaviour; pair it with a clearly marked, level-owned SuperGrid target.
        dummy_meshes.append({"class": target.get_class().get_path_name(), "meshes": [
            {"mesh": c.get_editor_property("static_mesh").get_path_name(),
             "visible": c.get_editor_property("visible"), "hidden_in_game": c.get_editor_property("hidden_in_game")}
            for c in target.get_components_by_class(unreal.StaticMeshComponent)
            if c.get_editor_property("static_mesh")]})
        block("Target body - SuperGrid marker", (x, -650, 100), (100, 70, 200))
        sign("TARGET", (x - 100, -700, 240), 40)

    traversal_rows = []
    # CMC chooser export:58,112,139: Hurdles/Vaults <=125 cm, <=60 deep; Mantles <=150,
    # Climb rows 150..275 cm. GASP selects the action from depth, far-side floor and movement state.
    block("Drone traversal approach floor", (4500, -2000, -25), (3000, 1000, 50))
    for zone, offset, y in (("Combat", 0, -1100), ("Drone approach", 4500, -2000)):
        for name, dx, height, depth in (("Hurdle", -900, 100, 40), ("Mantle", 0, 140, 200),
                                         ("Climb", 900, 250, 250)):
            x = offset + dx
            actor = spawn(traversable, f"{zone} {name} {height} cm", (x - 200, y - depth / 2, 0))
            actor.set_actor_scale3d(unreal.Vector(4, depth / 100, height / 100))
            ledges = list(actor.get_editor_property("Ledges"))
            assert len(ledges) == 4, "Inherited construction did not populate ledges"
            tops = [ledge.get_location_at_spline_point(i, unreal.SplineCoordinateSpace.WORLD).z
                    for ledge in ledges for i in range(ledge.get_number_of_spline_points())]
            assert tops and all(abs(z - height) < 0.1 for z in tops), "Scaled ledge height mismatch"
            traversal_rows.append({"zone": zone, "case": name, "height_cm": height, "depth_cm": depth,
                                   "ledges": len(ledges), "ledge_world_z": tops})
            sign(f"{name.upper()} {height}", (x - 150, y - depth / 2 - 100, 80), 35)

    # ue-forest/scripts/pcg/biome_variants.py:163: observed 40–80 cm trunks.
    # ue-forest/scripts/pcg/canopy_gaps.py:26: measured typical 2–5 m spacing.
    # Bands sample that range; wider aisles between bands are deliberate course access, not an island-density claim.
    for x, diameter, spacing, indices in ((3500, 40, 200, range(-3, 4)),
                                           (4300, 60, 350, range(-2, 3)),
                                           (5300, 80, 500, range(-2, 3))):
        for index in indices:
            block(f"Trunk d{diameter} spacing{spacing}", (x, index * spacing, 300),
                  (diameter, diameter, 600), "CylinderFull")
    for y in (-900, 900):
        block("Low overhang - 250 cm clear", (4050, y, 275), (700, 500, 50))
    # Two openings, each 220 cm wide and 260 cm tall; floor access remains human-traversable.
    for y in (-420, 0, 420):
        block("Opening structure post", (5650, y, 130), (400, 200, 260))
    block("Opening structure lintel", (5650, 0, 300), (400, 1040, 80))

    for name, center, size in (
        ("Room north", (8000, 950, 150), (2000, 100, 300)),
        ("Room south", (8000, -950, 150), (2000, 100, 300)),
        ("Room east", (8950, 0, 150), (100, 2000, 300)),
        ("Entrance north", (7050, 600, 150), (100, 800, 300)),
        ("Entrance south", (7050, -600, 150), (100, 800, 300)),
        ("Relay placeholder", (8100, 0, 75), (200, 150, 150)),
        ("Closed door placeholder", (8880, 200, 115), (40, 200, 230)),
        ("Panel placeholder", (8860, -150, 140), (60, 100, 100)),
    ):
        block(name, center, size)
    sign("RELAY", (7990, -100, 180), 45)
    sign("DOOR / PANEL - NO LOGIC", (7800, 600, 350), 45)

    sun = spawn(unreal.DirectionalLight, "Sun", (0, 0, 1200), (-45, -35, 0))
    sunlight = sun.get_component_by_class(unreal.DirectionalLightComponent)
    sunlight.set_mobility(unreal.ComponentMobility.MOVABLE)
    sunlight.set_intensity(2000)
    sunlight.set_editor_property("atmosphere_sun_light", True)
    spawn(unreal.SkyAtmosphere, "Sky atmosphere", (0, 0, 0))
    sky = spawn(unreal.SkyLight, "Sky fill", (0, 0, 1000)).get_component_by_class(unreal.SkyLightComponent)
    sky.set_mobility(unreal.ComponentMobility.MOVABLE)
    sky.set_editor_property("real_time_capture", True)
    sky.set_intensity(0.5)
    exposure = spawn(unreal.PostProcessVolume, "Fixed greybox exposure / no bloom", (0, 0, 0))
    exposure.set_editor_property("unbound", True)
    exposure.set_editor_property("priority", 1000)
    exposure.set_editor_property("blend_weight", 1)
    post = exposure.get_editor_property("settings")
    # UE 5.8 PostProcessEyeAdaptation.cpp:520-529: disabling physical camera exposure fixes EV100=0.
    # Bias -10 then sets a constant 1/1024 multiplier, independent of auto-adaptation and camera ISO.
    for name, value in {"auto_exposure_method": unreal.AutoExposureMethod.AEM_MANUAL,
                        "auto_exposure_apply_physical_camera_exposure": False,
                        "auto_exposure_bias": -10, "bloom_intensity": 0}.items():
        post.set_editor_property("override_" + name, True)
        post.set_editor_property(name, value)
    exposure.set_editor_property("settings", post)
    # Save only this map and the builder actors' external packages, including removed actors' packages.
    # EditorLoadingAndSavingUtils.save_packages handles native package saving; never save all dirty assets.
    assert saving.save_packages(list(packages.values()), True), "Greybox package save failed"
    content = Path(unreal.Paths.project_content_dir())
    external_names = [a.get_package().get_name() for a in created]
    assert all((content / (name.removeprefix("/Game/") + ".uasset")).is_file() for name in external_names)
    report = {"map": MAP, "game_mode": settings.get_editor_property("default_game_mode").get_path_name(),
              "actors_created": len(created), "external_actor_packages": external_names,
              "measured_mesh_bounds_cm": measured, "views": VIEWS,
              "collision": "per-instance box proxies; capsule trunk proxies with rounded ends; vendor meshes unchanged",
              "traversable_blueprint": TRAVERSABLE, "traversal": traversal_rows, "collision_proxy_counts": proxy_counts, "gasp_target_components": dummy_meshes,
              "target_bodies": "GASP TargetDummy instances paired with 100x70x200 cm SuperGrid markers",
              "lighting": {"sun_lux": 2000, "sky_intensity": 0.5, "manual_exposure_bias": -10, "bloom": 0},
              "trunks_cm": [40, 60, 80], "within_band_spacing_cm": [200, 350, 500],
              "piemovement_and_captures": "lead verification required"}
    output = Path(unreal.Paths.project_saved_dir()) / "Reviews/5"
    output.mkdir(parents=True, exist_ok=True)
    (output / "layout.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--view", choices=tuple(VIEWS))
    args = parser.parse_args(sys.argv[1:])
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    assert not levels.is_in_play_in_editor(), "Stop PIE before building or positioning the review camera"
    if not args.view:
        build(levels, editor, unreal.get_editor_subsystem(unreal.EditorActorSubsystem))
    assert editor.get_editor_world().get_package().get_name() == MAP, "Open L_Greybox for review"
    location, rotation = VIEWS[args.view or "combat"]
    editor.set_level_viewport_camera_info(unreal.Vector(*location), unreal.Rotator(*rotation))
    print(f"Review view: {args.view or 'combat'}; save capture to Saved/Reviews/5/{args.view or 'combat'}.png")


if __name__ == "__main__":
    main()
