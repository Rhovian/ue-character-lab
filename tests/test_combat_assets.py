"""Private Python doubles for combat asset ownership/reruns; never load Unreal or contact the editor."""
import contextlib
import importlib.util
import io
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/unreal/combat_assets.py"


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
    spec = importlib.util.spec_from_file_location("private_combat_assets", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, {"unreal": unreal}):
        spec.loader.exec_module(module)
    return module


class CombatAssetsTests(unittest.TestCase):
    def test_exact_save_set_and_foreign_write_guard(self):
        library = SimpleNamespace(save_loaded_asset=Mock(return_value=True))
        module = private_script(SimpleNamespace(EditorAssetLibrary=library))
        assets = [Props(path) for path in module.RESERVED]
        foreign = Props("/Game/Blueprints/SandboxCharacter_CMC")
        for invalid, engineer_only in ((assets + [foreign], False), (assets[:-1], False), (assets, True)):
            with self.subTest(packages=[obj.package for obj in invalid], engineer_only=engineer_only):
                with self.assertRaisesRegex(RuntimeError, "Unexpected save set"):
                    module.save_assets(invalid, engineer_only=engineer_only)
                library.save_loaded_asset.assert_not_called()
        with self.assertRaisesRegex(RuntimeError, "Refusing mutation outside"):
            module.configure(foreign, replicates=False)
        self.assertEqual(foreign.properties, {})
        for selected, engineer_only in ((assets, False), ([assets[-2]], True)):
            library.save_loaded_asset.reset_mock()
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                module.save_assets(selected, engineer_only=engineer_only)
            self.assertEqual([call.args[0] for call in library.save_loaded_asset.call_args_list], selected)
            printed = [line.removeprefix("COMBAT_SAVED_PACKAGE ") for line in output.getvalue().splitlines()
                       if line.startswith("COMBAT_SAVED_PACKAGE ")]
            self.assertEqual(printed, [obj.package for obj in selected])

    def test_rerun_retains_clips_and_authored_chain(self):
        tuned = {"damage": 20.0, "block_chip_fraction": 0.05}
        module = private_script(SimpleNamespace(DataAssetFactory=Mock(), AMEBladeMoveset=object,
                                                AMEBladeMove=lambda: Props(""), AMEBlade=lambda: Props("")))
        tuning = Props(module.MOVESET, heavy_chain=[], light_chain=[], blades=[])
        with patch.object(module, "asset", return_value=tuning):
            self.assertIs(module.moveset(), tuning)
            first = tuning.properties["light_chain"]
            self.assertEqual([step.properties for step in first], [tuned])
            # A second run leaves an authored chain alone, including a step tuned away from the defaults.
            first[0].properties.update(clip="light", damage=12.0)
            self.assertIs(module.moveset(), tuning)
        self.assertIs(tuning.properties["light_chain"], first)
        self.assertEqual(first[0].properties, tuned | {"clip": "light", "damage": 12.0})
        self.assertEqual([step.properties for step in tuning.properties["heavy_chain"]], [tuned | {"damage": 40.0}])
        self.assertEqual([edge.properties for edge in tuning.properties["blades"]],
                         [{"start": "dagger_base", "end": "dagger_tip", "radius": 4.0},
                          {"start": "dagger_base_l", "end": "dagger_tip_l", "radius": 4.0}])

    def test_visual_reuses_inherited_slot_and_keeps_hidden_mesh_separate(self):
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
        class Child(Props):
            def __init__(self, package):
                super().__init__(package, child_actor_class=None)
                self.set_child_actor_class = Mock(side_effect=lambda cls: self.properties.update(child_actor_class=cls))

        class Mesh(Props):
            pass

        module.unreal.ChildActorComponent = Child
        module.unreal.SkeletalMeshComponent = Mesh
        hidden = Mesh(module.ENGINEER, visible=True, hidden_in_game=False)
        hidden.get_name = lambda: "CharacterMesh0"
        hidden.set_visibility = Mock(side_effect=lambda value, propagate: hidden.properties.update(visible=value))
        hidden.set_hidden_in_game = Mock(side_effect=lambda value, propagate: hidden.properties.update(hidden_in_game=value))
        original = Child(module.ENGINEER)
        new = Child(module.ENGINEER)
        objects = {"existing": original, "new": new, "mesh": hidden, "root": Props(module.ENGINEER)}
        library.get_associated_object = objects.__getitem__
        library.get_object_for_blueprint = lambda data, bp: objects[data]
        library.get_variable_name = lambda data: "VisualOverride"
        library.get_parent_handle = lambda data: "mesh"
        visual_class = object()
        for _ in range(2):
            self.assertIs(module.engineer_visual(Props(module.ENGINEER), hidden, visual_class), original)
        subsystem.add_new_subobject.assert_not_called()
        original.set_child_actor_class.assert_called_once_with(visual_class)
        self.assertEqual(original.properties, {"child_actor_class": visual_class, "visible": True, "hidden_in_game": False})
        self.assertEqual(hidden.properties, {"visible": False, "hidden_in_game": True})
        hidden.set_visibility.assert_called_with(False, False)
        hidden.set_hidden_in_game.assert_called_with(True, False)
        subsystem.k2_gather_subobject_data_for_blueprint.return_value = ["root"]
        with self.assertRaisesRegex(RuntimeError, "Required inherited component missing"):
            module.engineer_visual(Props(module.ENGINEER), hidden, visual_class)
        subsystem.add_new_subobject.assert_not_called()
        subsystem.k2_gather_subobject_data_for_blueprint.return_value = ["existing", "new"]
        with self.assertRaisesRegex(RuntimeError, "Duplicate"):
            module.component(Props(module.ENGINEER), Child, "VisualOverride", existing_only=True)
