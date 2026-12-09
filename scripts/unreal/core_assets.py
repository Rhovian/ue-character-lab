"""Lead only: scripts/editor-py scripts/unreal/core_assets.py

The combat asset slot must be saved first. Stop PIE and checkpoint unrelated dirty packages.
Creates/updates only the nine reserved Core assets and L_Greybox's game-mode override.
API/property audit and the remaining runtime hookup: docs/core/m1-assets-audit.md.
"""
import json
import struct

import unreal

ROOT = "/Game/AME/Core"
MAP = "/Game/AME/Test/L_Greybox"
PC = ROOT + "/BP_AMEPlayerController"
GM = ROOT + "/BP_AMEGameMode"
INPUT = ROOT + "/Input/"
ACTIONS = ("Radial", "Select", "Move", "Lift", "Look")
CONTEXTS = ("Commands", "Flight")
OWNED = {PC, GM} | {INPUT + "IA_Drone" + name for name in ACTIONS} | {
    INPUT + "IMC_Drone" + name for name in CONTEXTS}
ENGINEER = "/Game/AME/Engineer/BP_Engineer_CMC"
COMBAT = "/Game/AME/Engineer/Input/"
SANDBOX_PC = "/Game/Blueprints/PC_Sandbox.PC_Sandbox_C"
SANDBOX_INPUT = "/Game/Input/IMC_Sandbox"
# UE 5.8 InputModifiers.h: LowerThreshold is float. Match its binary32 readback before Python equality.
STICK_DEAD_ZONE = struct.unpack("<f", struct.pack("<f", .2))[0]


def require(condition, message):
    if not condition:
        raise RuntimeError("Core assets: " + message)


def package_of(obj):
    return obj.get_package().get_name()


class Authoring:
    def __init__(self):
        self.dirty = {}
        self.saved = []
        self.tools = unreal.AssetToolsHelpers.get_asset_tools()

    def edit(self, obj, name, value, package):
        require(package in OWNED | {MAP} and package_of(obj) == package,
                "Refusing property write outside reservation: " + package)
        current = obj.get_editor_property(name)
        # UE 5.8 PyWrapperStruct.cpp RichCmp only uses registered operators; generic mapping structs lack ==.
        # StructBase.export_text (stub line 369) provides native value serialization without a custom parser.
        same = current.export_text() == value.export_text() if isinstance(current, unreal.StructBase) else current == value
        if not same:
            obj.modify()
            obj.set_editor_property(name, value)
            self.dirty[package] = obj.get_package()

    def asset(self, path, cls, factory):
        require(path in OWNED, "Unreserved asset: " + path)
        asset = unreal.load_asset(path) if unreal.EditorAssetLibrary.does_asset_exist(path) else None
        if asset is None:
            folder, name = path.rsplit("/", 1)
            asset = self.tools.create_asset(name, folder, cls, factory)
            require(asset is not None, "Could not create " + path)
            self.dirty[path] = asset.get_package()
        require(isinstance(asset, cls) and package_of(asset) == path, "Wrong asset type/package: " + path)
        return asset

    def blueprint(self, path, parent):
        factory = unreal.BlueprintFactory()
        factory.set_editor_property("parent_class", parent)  # transient factory, never a package save
        bp = self.asset(path, unreal.Blueprint, factory)
        require(unreal.BlueprintEditorLibrary.get_blueprint_parent_class(bp) == parent,
                "Unexpected Blueprint parent: " + path)
        return bp

    def compile(self, bp):
        if package_of(bp) in self.dirty:
            require(unreal.BlueprintEditorLibrary.compile_blueprint(bp), "Compile failed: " + package_of(bp))
        require(bp.generated_class() is not None, "No generated class: " + package_of(bp))

    def modifier(self, context, name, cls, **properties):
        # UObject's named-inner lookup preserves modifier identity on rerun; no duplicate instanced objects.
        modifier = unreal.find_object(context, name)
        if modifier is None:
            modifier = unreal.new_object(cls, outer=context, name=name)
        require(isinstance(modifier, cls), "Unexpected modifier class: " + name)
        for key, value in properties.items():
            self.edit(modifier, key, value, package_of(context))
        return modifier

    def save(self):
        # EditorLoadingAndSavingUtils.save_packages accepts an explicit list and returns one bool.
        # One package per call reports exact successes even if a later save fails; never save all dirty assets.
        for path, package in sorted(self.dirty.items()):
            require(path in OWNED | {MAP} and package.get_name() == path, "Unreserved save: " + path)
            require(unreal.EditorLoadingAndSavingUtils.save_packages([package], False), "Save failed: " + path)
            self.saved.append(path)
            print("CORE_SAVED " + path)


def key(name):
    result = unreal.Key()
    result.set_editor_property("key_name", name)
    require(unreal.InputLibrary.key_is_valid(result), "Unknown input key: " + name)
    return result


def required_asset(path, cls):
    asset = unreal.load_asset(path)
    require(isinstance(asset, cls) and package_of(asset) == path, "Run/save the combat assets first; missing/wrong asset: " + path)
    return asset


def preflight():
    for name in ("AMEGameMode", "AMEHUD", "AMEPlayerControlComponent", "AMEBladeLightAttack",
                 "AMEBladeHeavyAttack"):
        require(hasattr(unreal, name), "Missing built AME class: " + name)
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    require(not levels.is_in_play_in_editor(), "Stop PIE before authoring")
    saving = unreal.EditorLoadingAndSavingUtils
    dirty = list(saving.get_dirty_map_packages()) + list(saving.get_dirty_content_packages())
    unrelated = sorted(p.get_name() for p in dirty if p.get_name() not in OWNED)
    require(not unrelated, "Checkpoint dirty map/unrelated packages first: " + ", ".join(unrelated))
    engineer = required_asset(ENGINEER, unreal.Blueprint).generated_class()
    require(engineer is not None, "Compile/save the engineer before Core")
    combat = required_asset(COMBAT + "IMC_EngineerCombat", unreal.InputMappingContext)
    light = required_asset(COMBAT + "IA_EngineerLight", unreal.InputAction)
    heavy = required_asset(COMBAT + "IA_EngineerHeavy", unreal.InputAction)
    parent = unreal.load_class(None, SANDBOX_PC)
    require(parent is not None, "Missing GASP PC_Sandbox parent (read only)")
    sandbox = required_asset(SANDBOX_INPUT, unreal.InputMappingContext)
    # Only the radial button must be exclusive; Select deliberately shares non-consuming look axes.
    for context in (sandbox, combat):
        rows = context.get_editor_property("default_key_mappings").get_editor_property("mappings")
        used = {str(row.get_editor_property("key").get_editor_property("key_name")) for row in rows}
        require(not used.intersection({"V", "Gamepad_DPad_Down"}),
                "Radial V/D-pad Down conflict in " + package_of(context) + "; coordinate a free binding before rerun")
    for path in OWNED:
        if not unreal.EditorAssetLibrary.does_asset_exist(path):
            continue
        asset = unreal.load_asset(path)
        cls = unreal.Blueprint if path in {PC, GM} else (
            unreal.InputAction if "/IA_" in path else unreal.InputMappingContext)
        require(isinstance(asset, cls) and package_of(asset) == path, "Wrong asset type/package: " + path)
        if path in {PC, GM}:
            expected = parent if path == PC else unreal.AMEGameMode.static_class()
            require(unreal.BlueprintEditorLibrary.get_blueprint_parent_class(asset) == expected,
                    "Unexpected Blueprint parent: " + path)
    require(unreal.EditorAssetLibrary.does_asset_exist(MAP), "Missing L_Greybox; do not create/regenerate the level")
    editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    world = editor.get_editor_world()
    if package_of(world) != MAP:
        require(levels.load_level(MAP), "Could not load " + MAP)
        world = editor.get_editor_world()
    require(package_of(world) == MAP and package_of(world.get_world_settings()) == MAP,
            "World Settings must belong to the reserved L_Greybox map package")
    return parent, engineer, combat, light, heavy, world


def make_input(edit):
    actions = {}
    for name in ACTIONS:
        action = edit.asset(INPUT + "IA_Drone" + name, unreal.InputAction, unreal.InputAction_Factory())
        value_type = (unreal.InputActionValueType.BOOLEAN if name == "Radial" else
                      unreal.InputActionValueType.AXIS1D if name == "Lift" else unreal.InputActionValueType.AXIS2D)
        accumulation = (unreal.InputActionAccumulationBehavior.CUMULATIVE if name in {"Move", "Lift"} else
                        unreal.InputActionAccumulationBehavior.TAKE_HIGHEST_ABSOLUTE_VALUE)
        for prop, value in {"value_type": value_type, "consume_input": name != "Select",
                            "accumulation_behavior": accumulation, "triggers": [], "modifiers": []}.items():
            edit.edit(action, prop, value, package_of(action))
        actions[name] = action
    contexts = {}
    for name in CONTEXTS:
        contexts[name] = edit.asset(INPUT + "IMC_Drone" + name, unreal.InputMappingContext,
                                    unreal.InputMappingContext_Factory())
    commands, flight = contexts["Commands"], contexts["Flight"]

    def mod(context, name, cls, **props):
        return edit.modifier(context, "AME_" + name, cls, **props)

    def deadzone(context):
        return mod(context, "DeadZone", unreal.InputModifierDeadZone,
                   lower_threshold=STICK_DEAD_ZONE, upper_threshold=1., type=unreal.DeadZoneType.RADIAL)

    def row(action, binding, modifiers=()):
        return unreal.EnhancedActionKeyMapping(action=actions[action], key=key(binding), modifiers=list(modifiers))

    select_dead = deadzone(commands)
    command_rows = [row("Radial", "V"), row("Radial", "Gamepad_DPad_Down"),
                    row("Select", "Mouse2D"), row("Select", "Gamepad_Right2D", [select_dead])]
    negate = mod(flight, "Negate", unreal.InputModifierNegate, x=True, y=True, z=True)
    swizzle = mod(flight, "Swizzle", unreal.InputModifierSwizzleAxis, order=unreal.InputAxisSwizzle.YXZ)
    stick_dead = deadzone(flight)
    scale = mod(flight, "LookRate", unreal.InputModifierScalar, scalar=unreal.Vector(90, 90, 90))
    time = mod(flight, "LookDeltaTime", unreal.InputModifierScaleByDeltaTime)
    flight_rows = [row("Move", "W", [swizzle]), row("Move", "S", [negate, swizzle]),
                   row("Move", "A", [negate]), row("Move", "D"), row("Move", "Gamepad_Left2D", [stick_dead]),
                   row("Lift", "SpaceBar"), row("Lift", "LeftControl", [negate]),
                   row("Lift", "Gamepad_RightTriggerAxis"), row("Lift", "Gamepad_LeftTriggerAxis", [negate]),
                   row("Look", "Mouse2D"), row("Look", "Gamepad_Right2D", [stick_dead, scale, time])]
    # UE 5.8 InputMappingContext.h: MapKey exposes one row; DefaultKeyMappings owns the complete mapping data.
    # Assign the documented struct rather than mutating Python copies of returned rows or deprecated Mappings.
    for context, rows in ((commands, command_rows), (flight, flight_rows)):
        edit.edit(context, "default_key_mappings", unreal.InputMappingContextMappingData(mappings=rows),
                  package_of(context))
    return actions, contexts


def controller_template(edit, bp):
    subsystem = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    library = unreal.SubobjectDataBlueprintFunctionLibrary
    handles = subsystem.k2_gather_subobject_data_for_blueprint(bp)
    matches = [h for h in handles if isinstance(library.get_object(library.get_data(h)),
                                               unreal.AMEPlayerControlComponent)]
    require(len(matches) <= 1, "Multiple Core controller components; reconcile before rerun")
    if not matches:
        require(bool(handles), "Missing controller Blueprint root")
        handle, reason = subsystem.add_new_subobject(unreal.AddNewSubobjectParams(
            parent_handle=handles[0], new_class=unreal.AMEPlayerControlComponent, blueprint_context=bp))
        require(not str(reason), "Could not add controller component: " + str(reason))
        edit.dirty[PC] = bp.get_package()
    else:
        handle = matches[0]
    data = library.get_data(handle)
    require(not library.is_inherited_component(data), "Core component must be local to the project controller child")
    component = library.get_object_for_blueprint(data, bp)
    require(isinstance(component, unreal.AMEPlayerControlComponent) and package_of(component) == PC,
            "Expected Core-owned component template (EditDefaultsOnly), not an instance or GASP template")
    return component


def author(edit):
    parent, engineer, combat, light, heavy, world = preflight()
    actions, contexts = make_input(edit)
    pc = edit.blueprint(PC, parent)
    component = controller_template(edit, pc)
    settings = {"replicates": True, "combat_context": combat, "light_action": light, "heavy_action": heavy,
                "light_ability": unreal.AMEBladeLightAttack.static_class(),
                "heavy_ability": unreal.AMEBladeHeavyAttack.static_class(),
                "command_context": contexts["Commands"], "drone_context": contexts["Flight"],
                "radial_action": actions["Radial"], "radial_select_action": actions["Select"],
                "flight_move_action": actions["Move"], "flight_lift_action": actions["Lift"],
                "flight_look_action": actions["Look"]}
    for name, value in settings.items():
        edit.edit(component, name, value, PC)
    require(pc.generated_class() is not None, "No initial player-controller generated class")
    edit.edit(unreal.get_default_object(pc.generated_class()), "replicates", True, PC)
    edit.compile(pc)
    gm = edit.blueprint(GM, unreal.AMEGameMode.static_class())
    require(gm.generated_class() is not None, "No initial game-mode generated class")
    defaults = unreal.get_default_object(gm.generated_class())
    for name, value in {"player_controller_class": pc.generated_class(), "default_pawn_class": engineer,
                        "hud_class": unreal.AMEHUD.static_class()}.items():
        edit.edit(defaults, name, value, GM)
    edit.compile(gm)
    edit.edit(world.get_world_settings(), "default_game_mode", gm.generated_class(), MAP)
    edit.save()


def main():
    edit = Authoring()
    try:
        author(edit)
    finally:
        print("CORE_SAVED_PACKAGES " + json.dumps(edit.saved))


if __name__ == "__main__":
    main()
