"""Lead only: scripts/editor-py scripts/build_greybox.py [--view combat|drone|interaction].

Build /Game/AME/Test/L_Greybox, or position the editor camera for Saved/Reviews/5/<zone>.png.
Tracked so the greybox can be rebuilt. Only builder-tagged actors in this map are reconciled on rerun;
other packages' actors survive. Maintains its own traversable child Blueprint; never saves vendor
meshes/Blueprints, unrelated levels or config.
"""
import argparse
import importlib
import json
import sys
from itertools import product
from pathlib import Path

import unreal

MAP = "/Game/AME/Test/L_Greybox"
TRAVERSABLE = "/Game/AME/World/Greybox/BP_SuperGridTraversable"
SKY_MATERIAL = "/Game/AME/World/Greybox/M_GreyboxSky"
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
    existing = bp is not None
    if not bp:
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent)
        bp = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "BP_SuperGridTraversable", "/Game/AME/World/Greybox", unreal.Blueprint, factory)
    assert bp and unreal.BlueprintEditorLibrary.get_blueprint_parent_class(bp) == parent, "Unexpected child/parent"
    if existing:
        return bp.generated_class()  # existing shared asset: no compile/reinstancing on a layout rebuild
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


def sky_material():
    """Shared sky/floor colour, independent of the level's fixed exposure; owns only this material."""
    material = unreal.load_asset(SKY_MATERIAL) if unreal.EditorAssetLibrary.does_asset_exist(SKY_MATERIAL) else None
    if material:
        assert isinstance(material, unreal.Material), "Unexpected sky asset type"
        return material  # graph creation/compilation belongs to first creation, not actor rebuilds
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        "M_GreyboxSky", "/Game/AME/World/Greybox", unreal.Material, unreal.MaterialFactoryNew())
    assert isinstance(material, unreal.Material) and material.get_package().get_name() == SKY_MATERIAL
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    material.set_editor_property("is_sky", True)  # included in SkyLight real-time sky capture
    editing = unreal.MaterialEditingLibrary
    editing.delete_all_material_expressions(material)
    colour = editing.create_material_expression(material, unreal.MaterialExpressionConstant3Vector)
    colour.set_editor_property("constant", unreal.LinearColor(0.16, 0.30, 0.48, 1))
    inverse = editing.create_material_expression(material, unreal.MaterialExpressionEyeAdaptationInverse)
    # UE 5.8 MaterialEditingLibrary.cpp:46-55: empty input name selects the first input (LightValue).
    # MaterialExpressions.cpp:20235-20240 supplies Alpha=1: native full inverse-exposure compensation.
    assert editing.connect_material_expressions(colour, "", inverse, ""), "Sky colour connection failed"
    assert editing.connect_material_property(inverse, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    errors = list(editing.recompile_material(material))
    assert not errors, f"Sky material compile errors: {errors}"
    assert unreal.EditorAssetLibrary.save_loaded_asset(material), "Sky material save failed"
    return material


def fit_navigation_bounds(volume, state):
    # Native editor placement uses ActorFactoryBoxVolume::PostSpawnActor (ActorFactory.cpp:1905-1913)
    # to construct the brush. Read its bounds; never regenerate its model on an unchanged rebuild.
    brush = volume.get_editor_property("brush_component")
    assert brush, "NavMeshBoundsVolume has no brush component"
    _, extent, _ = unreal.SystemLibrary.get_component_bounds(brush)
    assert min(extent.x, extent.y, extent.z) > 0, "Editor factory did not build the navigation brush"
    target = unreal.Vector(6500, 3000, 1100)
    scale = volume.get_actor_scale3d()
    desired = unreal.Vector(scale.x * target.x / extent.x, scale.y * target.y / extent.y,
                            scale.z * target.z / extent.z)
    state.write(volume, scale, desired, volume.set_actor_scale3d)
    origin, extent, _ = unreal.SystemLibrary.get_component_bounds(brush)
    assert all(abs(getattr(extent, axis) - getattr(target, axis)) < 0.1 for axis in ("x", "y", "z"))
    notified = False
    if volume.get_package().get_name() in state.changed:
        navigation = unreal.NavigationSystemV1.get_navigation_system(volume)
        if navigation:
            # Actor scale setters do not call ANavMeshBoundsVolume::PostEditChangeProperty;
            # explicitly notify only on changes, using its native NavigationSystemV1 update path.
            navigation.on_navigation_bounds_updated(volume)
            notified = True
    return {"center_cm": [origin.x, origin.y, origin.z], "extent_cm": [extent.x, extent.y, extent.z],
            "package": volume.get_package().get_name(), "bounds_notified": notified}


def build(levels, editor, actors, reconcile):
    Reconcile, same = reconcile.Reconcile, reconcile.same
    saving = unreal.EditorLoadingAndSavingUtils
    # Native new_level/load_level discard the current map without saving (Python stub documentation).
    # Refuse unrelated dirty work; a partial build may leave our own map/actors dirty and is rerunnable.
    allowed = {MAP, TRAVERSABLE, SKY_MATERIAL}
    current = editor.get_editor_world()
    if current.get_package().get_name() == MAP:
        allowed.update(a.get_package().get_name() for a in actors.get_all_level_actors()
                       if a.get_level() == current.get_world_settings().get_level() and a.actor_has_tag(TAG))
    dirty = list(saving.get_dirty_map_packages()) + list(saving.get_dirty_content_packages())
    unrelated = [p.get_name() for p in dirty if p.get_name() not in allowed]
    assert not unrelated, "Save/revert unrelated dirty packages before building: " + ", ".join(unrelated)
    layout_actors, measured, dummy_meshes = [], {}, []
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

    sky_mesh = unreal.load_asset("/Engine/BasicShapes/Sphere")
    assert sky_mesh, "Missing engine sky backdrop mesh"
    game_mode = unreal.load_class(None, "/Game/Blueprints/GM_Sandbox.GM_Sandbox_C")
    dummy = unreal.load_class(None, "/Game/Levels/LevelPrototyping/TargetDummy.TargetDummy_C")
    assert game_mode and dummy, "Missing GM_Sandbox or GASP TargetDummy"
    if unreal.EditorAssetLibrary.does_asset_exist(MAP):
        if current.get_package().get_name() != MAP:
            assert levels.load_level(MAP), "Could not load greybox"
    else:
        assert levels.new_level(MAP, False), "Could not create greybox"
    traversable = traversable_child(meshes["Box"])
    sky_surface = sky_material()
    world = editor.get_editor_world()
    assert world.get_package().get_name() == MAP
    settings = world.get_world_settings()
    level = settings.get_level()
    state = Reconcile(actors, level, TAG, EXTERNAL)
    state.property(level, "use_external_actors", True)
    state.property(settings, "default_game_mode", game_mode)
    packages = state.packages
    packages[MAP] = world.get_package()

    def spawn(cls, name, position, rotation=(0, 0, 0), key=None):
        position = position if isinstance(position, unreal.Vector) else unreal.Vector(*position)
        actor = state.actor(cls, key or name, name, position, unreal.Rotator(*rotation))
        layout_actors.append(actor)
        return actor

    def actor_scale(actor, scale):
        state.write(actor, actor.get_actor_scale3d(), scale, actor.set_actor_scale3d)

    def collision_proxy(actor, origin, size, key):
        # AddNewSubobject's native instance path calls AddInstanceComponent/RegisterComponent, so the
        # shape is serialized in this actor's external package. SubobjectDataSubsystem.cpp:1155-1206.
        # Actor.AddComponentByClass is ScriptNoExport; use the exported editor instance API instead.
        shape = unreal.BoxComponent if key == "Box" else unreal.CapsuleComponent
        proxy = actor.get_component_by_class(shape)
        if not proxy:
            subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
            root = subsystem.k2_gather_subobject_data_for_instance(actor)[0]
            handle, reason = subsystem.add_new_subobject(unreal.AddNewSubobjectParams(
                parent_handle=root, new_class=shape))
            assert not str(reason), str(reason)
            library = unreal.SubobjectDataBlueprintFunctionLibrary
            proxy = library.get_associated_object(library.get_data(handle))
        assert isinstance(proxy, shape) and proxy.get_owner() == actor, "Collision proxy is not an actor instance"
        state.property(proxy, "mobility", unreal.ComponentMobility.STATIC, proxy.set_mobility)
        state.property(proxy, "relative_location", origin, lambda v: proxy.set_relative_location(v, False, True))
        # SceneComponent.set_world_scale3d cancels nonuniform parent scale natively. Capsule dimensions
        # are thus world centimetres, not distorted by the tall/thin visual mesh's actor scale.
        state.write(proxy, proxy.get_world_scale(), unreal.Vector(1, 1, 1), proxy.set_world_scale3d)
        if key == "Box":
            state.write(proxy, proxy.get_unscaled_box_extent(),
                        unreal.Vector(size[0] / 2, size[1] / 2, size[2] / 2), proxy.set_box_extent)
        else:
            if not (same(proxy.get_unscaled_capsule_radius(), size[0] / 2)
                    and same(proxy.get_unscaled_capsule_half_height(), size[2] / 2)):
                proxy.modify()
                proxy.set_capsule_size(size[0] / 2, size[2] / 2)
            assert abs(proxy.get_scaled_capsule_radius() - size[0] / 2) < 0.01, "Scaled trunk radius mismatch"
            assert abs(proxy.get_scaled_capsule_half_height() - size[2] / 2) < 0.01, "Scaled trunk height mismatch"
        state.write(proxy, proxy.get_collision_profile_name(), "BlockAll", proxy.set_collision_profile_name)
        state.property(proxy, "visible", False, proxy.set_visibility)
        proxy_counts["box" if key == "Box" else "capsule"] += 1

    def block(name, center, size, key="Box", rotation=(0, 0, 0), ground=False, stable=None):
        # Bounds/pivots are measured, not inferred from mesh names. Engine Transform handles rotations.
        # PythonStub Transform.transform_location supplies the scale/rotation operation; no custom matrix math.
        bounds = meshes[key].get_bounds()
        scale = unreal.Vector(size[0] / (2 * bounds.box_extent.x), size[1] / (2 * bounds.box_extent.y),
                              size[2] / (2 * bounds.box_extent.z))
        offset = unreal.Transform(rotation=unreal.Rotator(*rotation), scale=scale).transform_location(bounds.origin)
        position = unreal.Vector(*center) - offset
        if ground:
            transform = unreal.Transform(rotation=unreal.Rotator(*rotation), scale=scale)
            # Compute the final grounded pose BEFORE reconciliation; never move down/up on a no-op run.
            position.z = -min(transform.transform_location(bounds.origin + unreal.Vector(
                x * bounds.box_extent.x, y * bounds.box_extent.y, z * bounds.box_extent.z)).z
                for x, y, z in product((-1, 1), repeat=3))
        actor = spawn(unreal.StaticMeshActor, name, position, rotation, key=stable)
        component = actor.get_component_by_class(unreal.StaticMeshComponent)
        state.property(component, "static_mesh", meshes[key], component.set_static_mesh)
        state.write(component, component.get_collision_profile_name(), "NoCollision",
                    component.set_collision_profile_name)  # instance only; never change vendor BodySetup
        actor_scale(actor, scale)
        collision_proxy(actor, bounds.origin, size, key)
        return actor

    def sign(text, position, size=65, key=None):
        actor = spawn(unreal.TextRenderActor, text, position, (0, -90, 0), key=key)
        component = actor.get_component_by_class(unreal.TextRenderComponent)
        state.property(component, "text", text, component.set_text)
        state.property(component, "world_size", size, component.set_world_size)

    # Surrounding sky-coloured floor: top -60, ten cm below the decks' undersides (-50).
    # Its own box collider lets a pawn walk off the decks without changing their traversal geometry.
    ground = block("Sky-coloured surrounding ground", (3500, 0, -70), (200000, 200000, 20))
    ground_component = ground.get_component_by_class(unreal.StaticMeshComponent)
    state.write(ground_component, ground_component.get_material(0), sky_surface,
                lambda v: ground_component.set_material(0, v))
    bounds = sky_mesh.get_bounds()
    scale = unreal.Vector(500000 / bounds.box_extent.x, 500000 / bounds.box_extent.y, 500000 / bounds.box_extent.z)
    offset = unreal.Transform(scale=scale).transform_location(bounds.origin)
    dome = spawn(unreal.StaticMeshActor, "Sky-coloured horizon backdrop", unreal.Vector(3500, 0, 0) - offset)
    dome_component = dome.get_component_by_class(unreal.StaticMeshComponent)
    state.property(dome_component, "static_mesh", sky_mesh, dome_component.set_static_mesh)
    state.write(dome_component, dome_component.get_material(0), sky_surface,
                lambda v: dome_component.set_material(0, v))
    state.write(dome_component, dome_component.get_collision_profile_name(), "NoCollision",
                dome_component.set_collision_profile_name)
    actor_scale(dome, scale)
    for component in (ground_component, dome_component):
        state.property(component, "cast_shadow", False)
        state.property(component, "affect_distance_field_lighting", False)
        state.property(component, "affect_dynamic_indirect_lighting", False)
        state.property(component, "visible_in_ray_tracing", False)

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
    for index, (x, angle) in enumerate(((-1100, 10), (-200, 25), (700, 50))):
        block(f"Slope {angle} degrees", (x, 750, 0), (900, 400, 35),
              rotation=(angle, 90, 0), ground=True, stable=f"slope:{index}")
        sign(f"{angle} deg", (x - 180, 170, 80), 50, key=f"slope-sign:{index}")
    for index, x in enumerate((1320, 1680)):  # 120 cm clear gap, 900 cm long; an adult capsule can pass.
        block("Narrow passage wall", (x, -400, 125), (240, 900, 250), stable=f"passage:{index}")
    for index, x in enumerate((-1000, -100, 800)):
        target = spawn(dummy, "GASP TargetDummy + visible marker", (x, -650, 0), key=f"dummy:{index}")
        # The GASP asset references Cylinder/Sphere with MI_Transparent_Red, not a solid body.
        # Keep its Blueprint behaviour; pair it with a clearly marked, level-owned SuperGrid target.
        dummy_meshes.append({"class": target.get_class().get_path_name(), "meshes": [
            {"mesh": c.get_editor_property("static_mesh").get_path_name(),
             "visible": c.get_editor_property("visible"), "hidden_in_game": c.get_editor_property("hidden_in_game")}
            for c in target.get_components_by_class(unreal.StaticMeshComponent)
            if c.get_editor_property("static_mesh")]})
        block("Target body - SuperGrid marker", (x, -650, 100), (100, 70, 200), stable=f"target-body:{index}")
        sign("TARGET", (x - 100, -700, 240), 40, key=f"target-sign:{index}")

    traversal_rows = []
    # CMC chooser export:58,112,139: Hurdles/Vaults <=125 cm, <=60 deep; Mantles <=150,
    # Climb rows 150..275 cm. GASP selects the action from depth, far-side floor and movement state.
    block("Drone traversal approach floor", (4500, -2000, -25), (3000, 1000, 50))
    for zone, offset, y in (("Combat", 0, -1100), ("Drone approach", 4500, -2000)):
        for name, dx, height, depth in (("Hurdle", -900, 100, 40), ("Mantle", 0, 140, 200),
                                         ("Climb", 900, 250, 250)):
            x = offset + dx
            actor = spawn(traversable, f"{zone} {name} {height} cm", (x - 200, y - depth / 2, 0),
                          key=f"traversal:{zone}:{name}")
            actor_scale(actor, unreal.Vector(4, depth / 100, height / 100))
            ledges = list(actor.get_editor_property("Ledges"))
            assert len(ledges) == 4, "Inherited construction did not populate ledges"
            tops = [ledge.get_location_at_spline_point(i, unreal.SplineCoordinateSpace.WORLD).z
                    for ledge in ledges for i in range(ledge.get_number_of_spline_points())]
            assert tops and all(abs(z - height) < 0.1 for z in tops), "Scaled ledge height mismatch"
            traversal_rows.append({"zone": zone, "case": name, "height_cm": height, "depth_cm": depth,
                                   "ledges": len(ledges), "ledge_world_z": tops})
            sign(f"{name.upper()} {height}", (x - 150, y - depth / 2 - 100, 80), 35,
                 key=f"traversal-sign:{zone}:{name}")

    # ue-forest/scripts/pcg/biome_variants.py:163: observed 40–80 cm trunks.
    # ue-forest/scripts/pcg/canopy_gaps.py:26: measured typical 2–5 m spacing.
    # Bands sample that range; wider aisles between bands are deliberate course access, not an island-density claim.
    for band, (x, diameter, spacing, indices) in enumerate(((3500, 40, 200, range(-3, 4)),
                                                          (4300, 60, 350, range(-2, 3)),
                                                          (5300, 80, 500, range(-2, 3)))):
        for index in indices:
            block(f"Trunk d{diameter} spacing{spacing}", (x, index * spacing, 300),
                  (diameter, diameter, 600), "CylinderFull", stable=f"trunk:{band}:{index}")
    for index, y in enumerate((-900, 900)):
        block("Low overhang - 250 cm clear", (4050, y, 275), (700, 500, 50), stable=f"overhang:{index}")
    # Two openings, each 220 cm wide and 260 cm tall; floor access remains human-traversable.
    for index, y in enumerate((-420, 0, 420)):
        block("Opening structure post", (5650, y, 130), (400, 200, 260), stable=f"opening-post:{index}")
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

    # Zone footprint x[-2000,9000], y[-2500,1500], plus 10 m of surrounding walking ground.
    # z[-200,2000] encloses the lower ground (-60) and every raised greybox surface.
    nav_volume = spawn(unreal.NavMeshBoundsVolume, "Greybox ground navigation bounds", (3500, -500, 900),
                       key="navigation:ground-bounds")
    navigation_report = fit_navigation_bounds(nav_volume, state)

    sun = spawn(unreal.DirectionalLight, "Sun", (0, 0, 1200), (-45, -35, 0))
    sunlight = sun.get_component_by_class(unreal.DirectionalLightComponent)
    state.property(sunlight, "mobility", unreal.ComponentMobility.MOVABLE, sunlight.set_mobility)
    state.property(sunlight, "intensity", 2000, sunlight.set_intensity)
    state.property(sunlight, "atmosphere_sun_light", True)
    spawn(unreal.SkyAtmosphere, "Sky atmosphere", (0, 0, 0))
    sky = spawn(unreal.SkyLight, "Sky fill", (0, 0, 1000)).get_component_by_class(unreal.SkyLightComponent)
    state.property(sky, "mobility", unreal.ComponentMobility.MOVABLE, sky.set_mobility)
    state.property(sky, "real_time_capture", True)
    state.property(sky, "intensity", 0.5, sky.set_intensity)
    exposure = spawn(unreal.PostProcessVolume, "Fixed greybox exposure / no bloom", (0, 0, 0))
    state.property(exposure, "unbound", True)
    state.property(exposure, "priority", 1000)
    state.property(exposure, "blend_weight", 1)
    post = exposure.get_editor_property("settings")
    # UE 5.8 PostProcessEyeAdaptation.cpp:520-529: disabling physical camera exposure fixes EV100=0.
    # Bias -10 then sets a constant 1/1024 multiplier, independent of auto-adaptation and camera ISO.
    post_changed = False
    for name, value in {"auto_exposure_method": unreal.AutoExposureMethod.AEM_MANUAL,
                        "auto_exposure_apply_physical_camera_exposure": False,
                        "auto_exposure_bias": -10, "bloom_intensity": 0}.items():
        for prop, desired in (("override_" + name, True), (name, value)):
            if not same(post.get_editor_property(prop), desired):
                post.set_editor_property(prop, desired)
                post_changed = True
    if post_changed:
        exposure.modify()
        exposure.set_editor_property("settings", post)
    # Save only this map and the builder actors' external packages, including removed actors' packages.
    # EditorLoadingAndSavingUtils.save_packages handles native package saving; never save all dirty assets.
    state.finish()
    dirty = list(saving.get_dirty_map_packages()) + list(saving.get_dirty_content_packages())
    changed = {p.get_name(): p for p in dirty if p.get_name() in packages}
    # UE FileHelpers.cpp GetDirtyWorldPackages filters some empty packages; explicitly keep deletions.
    changed.update({p.get_name(): p for p in state.deleted_packages})
    changed_packages = list(changed.values())
    if changed_packages:
        assert saving.save_packages(changed_packages, True), "Greybox package save failed"
    content = Path(unreal.Paths.project_content_dir())
    external_names = [a.get_package().get_name() for a in layout_actors]
    assert all((content / (name.removeprefix("/Game/") + ".uasset")).is_file() for name in external_names)
    report = {"map": MAP, "game_mode": settings.get_editor_property("default_game_mode").get_path_name(),
              "navigation": navigation_report, "actors_created": state.created, "actors_reused": state.reused, "actors_removed": state.removed,
              "packages_saved": [p.get_name() for p in changed_packages], "external_actor_packages": external_names,
              "measured_mesh_bounds_cm": measured, "views": VIEWS,
              "collision": "per-instance box proxies; capsule trunk proxies with rounded ends; vendor meshes unchanged",
              "traversable_blueprint": TRAVERSABLE, "traversal": traversal_rows,
              "collision_proxy_counts": proxy_counts, "gasp_target_components": dummy_meshes,
              "target_bodies": "GASP TargetDummy instances paired with 100x70x200 cm SuperGrid markers",
              "sky_ground": {"material": SKY_MATERIAL, "colour_linear": [0.16, 0.30, 0.48],
                             "top_z_cm": -60, "size_cm": [200000, 200000], "collision": "BlockAll box",
                             "sky_radius_cm": 500000, "exposure_compensation": "EyeAdaptationInverse"},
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
        # editor-py execs from a queue file; explicitly resolve the project package, then reload edits.
        sys.path.insert(0, str(Path(unreal.Paths.project_dir()).resolve()))
        from scripts import greybox_reconcile
        importlib.reload(greybox_reconcile)
        build(levels, editor, unreal.get_editor_subsystem(unreal.EditorActorSubsystem), greybox_reconcile)
    assert editor.get_editor_world().get_package().get_name() == MAP, "Open L_Greybox for review"
    location, rotation = VIEWS[args.view or "combat"]
    editor.set_level_viewport_camera_info(unreal.Vector(*location), unreal.Rotator(*rotation))
    print(f"Review view: {args.view or 'combat'}; save capture to Saved/Reviews/5/{args.view or 'combat'}.png")


if __name__ == "__main__":
    main()
