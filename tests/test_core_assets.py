"""Run the Core asset script against private editor doubles; never import or contact Unreal."""
import contextlib
import importlib.util
import io
import json
import struct
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/unreal/core_assets.py"
CORE = "/Game/AME/Core"
MAP = "/Game/AME/Test/L_Greybox"
ENGINEER = "/Game/AME/Engineer/BP_Engineer_CMC"
COMBAT = "/Game/AME/Engineer/Input/"


def editor_double():
    env = SimpleNamespace(assets={}, children={}, dirty=set(), writes=[], creates=[], saves=[], compiles=[], pie=False)

    class Package:
        def __init__(self, name):
            self.name = name

        def get_name(self):
            return self.name

    class Struct:
        def __init__(self, **props):
            self.props = props

        def get_editor_property(self, name):
            return self.props.get(name)

        def set_editor_property(self, name, value):
            self.props[name] = value

        def export_text(self):
            return json.dumps(self.props, sort_keys=True, default=lambda v: v.props if type(v) is Struct else id(v))

    class Object(Struct):
        def __init__(self, package="/Transient", **props):
            super().__init__(**props)
            self.package = package

        @classmethod
        def static_class(cls):
            return cls

        def get_package(self):
            return Package(self.package)

        def modify(self):
            env.dirty.add(self.package)

        def set_editor_property(self, name, value):
            env.writes.append((self.package, name))
            if name in {"lower_threshold", "upper_threshold"}:
                value = struct.unpack("<f", struct.pack("<f", value))[0]  # Native dead-zone property readback.
            super().set_editor_property(name, value)

    classes = {name: type(name, (Object,), {}) for name in (
        "InputAction", "InputMappingContext", "BlueprintFactory", "InputAction_Factory",
        "InputMappingContext_Factory", "AMEPlayerControlComponent", "AMEGameMode", "AMEHUD",
        "AMEBladeLightAttack", "AMEBladeHeavyAttack", "InputModifierNegate", "InputModifierSwizzleAxis",
        "InputModifierDeadZone", "InputModifierScalar", "InputModifierScaleByDeltaTime")}

    class Blueprint(Object):
        def __init__(self, package, parent=None):
            super().__init__(package)
            self.parent = parent
            self.components = []
            self.generated = SimpleNamespace(defaults=Object(package))

        def generated_class(self):
            return self.generated

    def create_asset(name, folder, cls, factory):
        path = folder + "/" + name
        asset = (Blueprint(path, factory.get_editor_property("parent_class")) if cls is Blueprint else cls(path))
        env.assets[path] = asset
        env.creates.append(path)
        return asset

    def gather(bp):
        return [SimpleNamespace(obj=bp.generated.defaults, bp=bp, inherited=False)] + bp.components

    def add_component(params):
        bp = params.props["blueprint_context"]
        component = params.props["new_class"](bp.package)
        handle = SimpleNamespace(obj=component, bp=bp, inherited=False)
        bp.components.append(handle)
        return handle, ""

    def new_object(cls, outer, name):
        result = cls(outer.package)
        env.children[(id(outer), name)] = result
        return result

    def save_packages(packages, only_dirty):
        if only_dirty:
            raise AssertionError("The script must report actual named saves, not skip-dirty success")
        for package in packages:
            env.saves.append(package.name)
            env.dirty.discard(package.name)
        return True

    def compile_blueprint(bp):
        env.compiles.append(bp.package)
        return True

    settings = Object(MAP, default_game_mode="OriginalGreyboxMode")
    world = Object(MAP)
    world.get_world_settings = lambda: settings
    env.world = world
    env.settings = settings
    levels = SimpleNamespace(is_in_play_in_editor=lambda: env.pie, load_level=lambda _: True)
    subobjects = SimpleNamespace(k2_gather_subobject_data_for_blueprint=gather, add_new_subobject=add_component)
    saving = SimpleNamespace(
        get_dirty_map_packages=lambda: [Package(p) for p in env.dirty if p == MAP],
        get_dirty_content_packages=lambda: [Package(p) for p in env.dirty if p != MAP],
        save_packages=save_packages)
    api = SimpleNamespace(
        **classes, Blueprint=Blueprint, StructBase=Struct, Key=Struct, EnhancedActionKeyMapping=Struct,
        InputMappingContextMappingData=Struct, AddNewSubobjectParams=Struct,
        Vector=lambda x, y, z: (x, y, z),
        InputActionValueType=SimpleNamespace(BOOLEAN="bool", AXIS1D="1d", AXIS2D="2d"),
        InputActionAccumulationBehavior=SimpleNamespace(CUMULATIVE="sum", TAKE_HIGHEST_ABSOLUTE_VALUE="highest"),
        DeadZoneType=SimpleNamespace(RADIAL="radial"), InputAxisSwizzle=SimpleNamespace(YXZ="yxz"),
        InputLibrary=SimpleNamespace(key_is_valid=lambda k: bool(k.get_editor_property("key_name"))),
        AssetToolsHelpers=SimpleNamespace(get_asset_tools=lambda: SimpleNamespace(create_asset=create_asset)),
        EditorAssetLibrary=SimpleNamespace(does_asset_exist=lambda p: p in env.assets),
        BlueprintEditorLibrary=SimpleNamespace(get_blueprint_parent_class=lambda bp: bp.parent,
                                              compile_blueprint=compile_blueprint),
        EditorLoadingAndSavingUtils=saving,
        SubobjectDataBlueprintFunctionLibrary=SimpleNamespace(
            get_data=lambda h: h, get_object=lambda d: d.obj, is_inherited_component=lambda d: d.inherited,
            get_object_for_blueprint=lambda d, _: d.obj),
        LevelEditorSubsystem="levels", UnrealEditorSubsystem="editor", SubobjectDataSubsystem="subobjects",
        get_editor_subsystem=lambda cls: levels if cls == "levels" else SimpleNamespace(get_editor_world=lambda: world),
        get_engine_subsystem=lambda _: subobjects,
        get_default_object=lambda cls: cls.defaults,
        new_object=new_object, find_object=lambda outer, name: env.children.get((id(outer), name)),
        load_asset=lambda p: env.assets.get(p), load_class=lambda *_: "GASP_PC_Class")
    env.assets[ENGINEER] = Blueprint(ENGINEER)
    for name, cls in (("IMC_EngineerCombat", api.InputMappingContext), ("IA_EngineerLight", api.InputAction),
                      ("IA_EngineerHeavy", api.InputAction)):
        env.assets[COMBAT + name] = cls(COMBAT + name)
    sandbox = "/Game/Input/IMC_Sandbox"
    env.assets[sandbox] = api.InputMappingContext(sandbox)
    for path in (sandbox, COMBAT + "IMC_EngineerCombat"):
        env.assets[path].props["default_key_mappings"] = Struct(mappings=[])
    env.assets[MAP] = world
    env.api = api
    return env


def load_script(api):
    spec = importlib.util.spec_from_file_location("private_core_assets", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, {"unreal": api}):
        spec.loader.exec_module(module)
    return module


def run_script(script):
    output = io.StringIO()
    with contextlib.redirect_stdout(output):
        script.main()
    return json.loads(output.getvalue().split("CORE_SAVED_PACKAGES ")[-1])


class CoreAssetTests(unittest.TestCase):
    def test_reserved_assets_reconcile_without_duplicate_components_modifiers_or_noop_saves(self):
        # Existing greybox tests cover builder actors, not this Core slot's input/template/ownership contract.
        env = editor_double()
        script = load_script(env.api)
        expected = {CORE + "/" + name for name in ("BP_AMEPlayerController", "BP_AMEGameMode")} | {
            CORE + "/Input/" + name for name in ("IA_DroneRadial", "IA_DroneSelect", "IA_DroneMove", "IA_DroneLift",
                                                "IA_DroneLook", "IMC_DroneCommands", "IMC_DroneFlight")}
        self.assertEqual(set(run_script(script)), expected | {MAP})
        self.assertEqual(set(env.creates), expected)
        pc, gm = env.assets[script.PC], env.assets[script.GM]
        component = pc.components[0].obj
        self.assertTrue(component.props["replicates"])
        self.assertTrue(pc.generated.defaults.props["replicates"])
        self.assertIs(component.props["light_action"], env.assets[COMBAT + "IA_EngineerLight"])
        self.assertIs(gm.generated.defaults.props["default_pawn_class"], env.assets[ENGINEER].generated)
        self.assertIs(gm.generated.defaults.props["player_controller_class"], pc.generated)
        self.assertIs(env.settings.props["default_game_mode"], gm.generated)
        select = env.assets[CORE + "/Input/IA_DroneSelect"]
        self.assertFalse(select.props["consume_input"])
        for action in ("Move", "Lift"):
            self.assertEqual(env.assets[CORE + "/Input/IA_Drone" + action].props["accumulation_behavior"], "sum")
        flight = env.assets[CORE + "/Input/IMC_DroneFlight"]
        rows = flight.props["default_key_mappings"].props["mappings"]
        by_key = {row.props["key"].props["key_name"]: row for row in rows}
        self.assertEqual(len(rows), 11)
        self.assertEqual(by_key["S"].props["modifiers"][0].props, {"x": True, "y": True, "z": True})
        self.assertEqual(by_key["W"].props["modifiers"][0].props["order"], "yxz")
        self.assertEqual(by_key["Gamepad_Right2D"].props["modifiers"][1].props["scalar"], (90, 90, 90))
        self.assertIsInstance(by_key["Gamepad_Right2D"].props["modifiers"][2], env.api.InputModifierScaleByDeltaTime)
        self.assertEqual(by_key["Mouse2D"].props["modifiers"], [])
        self.assertTrue(all(p in expected | {MAP} for p, _ in env.writes if p != "/Transient"))
        def persistent_counts():
            return (len(env.creates), len(env.children), len(env.compiles),
                    sum(p != "/Transient" for p, _ in env.writes))

        count = persistent_counts()
        self.assertEqual(run_script(script), [])
        self.assertEqual(persistent_counts(), count)
        self.assertEqual(len(pc.components), 1)
        select.props["consume_input"] = True
        self.assertEqual(run_script(script), [CORE + "/Input/IA_DroneSelect"])
        self.assertFalse(select.props["consume_input"])

    def test_preflight_rejects_missing_dependencies_dirty_packages_conflicts_and_wrong_asset_types_before_writes(self):
        cases = ("missing_combat", "pie", "dirty_map", "dirty_vendor", "key_conflict", "wrong_core_type")
        for case in cases:
            with self.subTest(case=case):
                env = editor_double()
                script = load_script(env.api)
                if case == "missing_combat":
                    del env.assets[ENGINEER]
                elif case == "pie":
                    env.pie = True
                elif case.startswith("dirty_"):
                    env.dirty.add(MAP if case == "dirty_map" else "/Game/Purchased/KeepMe")
                elif case == "key_conflict":
                    context = env.assets["/Game/Input/IMC_Sandbox"]
                    context.props["default_key_mappings"].props["mappings"] = [
                        env.api.EnhancedActionKeyMapping(key=env.api.Key(key_name="V"))]
                else:
                    env.assets[script.PC] = env.api.InputAction(script.PC)
                with contextlib.redirect_stdout(io.StringIO()), self.assertRaisesRegex(RuntimeError, "Core assets:"):
                    script.main()
                self.assertEqual((env.creates, env.writes, env.saves), ([], [], []))
