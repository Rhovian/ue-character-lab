"""Private Python doubles for A10 ownership/reruns; never load Unreal or contact the editor."""
import contextlib
import importlib.util
import io
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/m1/a10_assets.py"


class Props:
    def __init__(self, package, **properties):
        self.package = package
        self.properties = properties

    def get_package(self):
        return SimpleNamespace(get_name=lambda: self.package)

    def get_name(self):
        return self.package.rsplit("/", 1)[-1]

    def get_editor_property(self, name):
        return self.properties[name]

    def set_editor_property(self, name, value):
        self.properties[name] = value


def private_script(unreal):
    spec = importlib.util.spec_from_file_location("private_a10_assets", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, {"unreal": unreal}):
        spec.loader.exec_module(module)
    return module


class A10AssetsTests(unittest.TestCase):
    def test_exact_save_set_and_foreign_write_guard(self):
        library = SimpleNamespace(save_loaded_asset=Mock(return_value=True))
        module = private_script(SimpleNamespace(EditorAssetLibrary=library))
        assets = [Props(path) for path in module.RESERVED]
        foreign = Props("/Game/Blueprints/SandboxCharacter_CMC")
        for invalid in (assets + [foreign], assets[:-1]):
            with self.subTest(packages=[obj.package for obj in invalid]):
                with self.assertRaisesRegex(RuntimeError, "Unexpected save set"):
                    module.save_assets(invalid)
                library.save_loaded_asset.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "Refusing mutation outside"):
            module.configure(foreign, replicates=False)
        self.assertEqual(foreign.properties, {})
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            module.save_assets(assets)
        self.assertEqual([call.args[0] for call in library.save_loaded_asset.call_args_list], assets)
        printed = [line.removeprefix("A10_SAVED_PACKAGE ") for line in output.getvalue().splitlines()
                   if line.startswith("A10_SAVED_PACKAGE ")]
        self.assertEqual(printed, list(module.RESERVED))

    def test_rerun_retains_montages_and_reapplies_tuning(self):
        module = private_script(SimpleNamespace(DataAssetFactory=Mock(), AMEEngineerMoveset=object))
        light_montage, heavy_montage = object(), object()
        moves = [Props(module.MOVESET, montage=value) for value in (light_montage, heavy_montage)]
        tuning = Props(module.MOVESET, light=moves[0], heavy=moves[1])
        with patch.object(module, "asset", return_value=tuning):
            for _ in range(2):
                self.assertIs(module.moveset(), tuning)
        for move, montage, damage in zip(moves, (light_montage, heavy_montage), (20.0, 40.0), strict=True):
            self.assertEqual(move.properties, {"montage": montage, "damage": damage, "block_chip_fraction": 0.05,
                                               "blade_start": "dagger_base", "blade_end": "dagger_tip",
                                               "trace_radius": 4.0})

    def test_rerun_reuses_single_component_and_rejects_duplicates(self):
        # A mutant which ignores an existing component takes a fully valid mocked creation path;
        # the identity assertion fails rather than the test failing on a missing mock/API.
        subsystem = SimpleNamespace(k2_gather_subobject_data_for_blueprint=Mock(return_value=["existing"]),
                                    add_new_subobject=Mock(return_value=("new", "")),
                                    rename_subobject=Mock(return_value=True))
        library = SimpleNamespace(get_data=lambda value: value, is_handle_valid=lambda value: True)
        module = private_script(SimpleNamespace(get_engine_subsystem=lambda _: subsystem,
                                                SubobjectDataSubsystem=object,
                                                SubobjectDataBlueprintFunctionLibrary=library,
                                                AddNewSubobjectParams=lambda **kwargs: kwargs))
        original, new = Props(module.ENGINEER), Props(module.ENGINEER)
        objects = {"existing": original, "new": new}
        library.get_associated_object = objects.__getitem__
        library.get_object_for_blueprint = lambda data, bp: objects[data]
        for _ in range(2):
            self.assertIs(module.component(Props(module.ENGINEER), Props, "ASC")[1], original)
        subsystem.add_new_subobject.assert_not_called()
        subsystem.k2_gather_subobject_data_for_blueprint.return_value = ["existing", "new"]
        with self.assertRaisesRegex(RuntimeError, "Duplicate"):
            module.component(Props(module.ENGINEER), Props, "ASC")
