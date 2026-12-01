"""Private editor doubles: identity, ownership and no-op writes; never import Unreal."""
import importlib.util
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch

from scripts.greybox_reconcile import Reconcile

TAG, EXTERNAL = "builder", "/external/"


def vector(x=0, y=0, z=0):
    return SimpleNamespace(x=x, y=y, z=z)


def actor(key=None, x=0, label="Block", owned=True, level="grey", cls="Mesh"):
    package = Mock()
    package.get_name.return_value = EXTERNAL + str(id(package))
    a = Mock()
    a.get_level.return_value = level
    a.actor_has_tag.return_value = owned
    a.is_package_external.return_value = True
    a.get_package.return_value = package
    a.get_class.return_value = cls
    a.get_actor_label.return_value = label
    a.get_actor_location.return_value = vector(x)
    a.get_actor_rotation.return_value = vector()
    props = {"tags": ([TAG] if owned else []) + ([TAG + ":key:" + key] if key else [])}
    a.get_editor_property.side_effect = props.__getitem__
    a.set_editor_property.side_effect = props.__setitem__
    a.set_actor_location.side_effect = lambda value, *_: setattr(a.get_actor_location, "return_value", value)
    return a


def private_builder(unreal):
    path = Path(__file__).resolve().parents[1] / "scripts/build_greybox.py"
    spec = importlib.util.spec_from_file_location("private_greybox_builder", path)
    module = importlib.util.module_from_spec(spec)
    with patch.dict(sys.modules, {"unreal": unreal}):
        spec.loader.exec_module(module)
    return module


class ReconcileTests(unittest.TestCase):
    def scene(self, *existing):
        subsystem = Mock()
        subsystem.get_all_level_actors.return_value = existing
        subsystem.destroy_actor.return_value = True
        return Reconcile(subsystem, "grey", TAG, EXTERNAL)

    def request(self, scene, key, x=0, label="Block", cls="Mesh"):
        return scene.actor(cls, key, label, vector(x), vector())

    def test_second_rebuild_retains_identity_without_any_mutation(self):
        a = actor("floor")
        for _ in range(2):
            scene = self.scene(a)
            self.assertIs(self.request(scene, "floor"), a)
            scene.finish()
            self.assertEqual(scene.changed, set())
            scene.subsystem.spawn_actor_from_class.assert_not_called()
            scene.subsystem.destroy_actor.assert_not_called()
        a.modify.assert_not_called()
        a.set_editor_property.assert_not_called()
        a.set_actor_label.assert_not_called()
        a.set_actor_location.assert_not_called()
        a.set_actor_rotation.assert_not_called()

    def test_moving_one_key_changes_only_that_actor_and_preserves_packages(self):
        a, b = actor("a"), actor("b", x=20)
        scene = self.scene(a, b)
        self.assertIs(self.request(scene, "a", 5), a)
        self.request(scene, "b", 20)
        scene.finish()
        self.assertEqual(scene.changed, {a.get_package().get_name()})
        a.set_actor_location.assert_called_once()
        b.modify.assert_not_called()
        scene.subsystem.spawn_actor_from_class.assert_not_called()
        scene.subsystem.destroy_actor.assert_not_called()

    def test_missing_and_obsolete_keys_do_not_touch_unowned_or_other_levels(self):
        stale, other, foreign = actor("old"), actor(owned=False), actor("elsewhere", level="other")
        new = actor("new")
        scene = self.scene(stale, other, foreign)
        scene.subsystem.spawn_actor_from_class.return_value = new
        self.assertIs(self.request(scene, "new"), new)
        scene.finish()
        scene.subsystem.destroy_actor.assert_called_once_with(stale)
        self.assertEqual(scene.deleted_packages, [stale.get_package()])
        scene.subsystem.spawn_actor_from_class.assert_called_once()
        other.modify.assert_not_called()
        foreign.modify.assert_not_called()
        with self.assertRaisesRegex(AssertionError, "do not own"):
            scene.remove(other)

    def test_legacy_repeated_labels_adopt_nearest_owned_actor_once(self):
        a, b, unowned = actor(x=0), actor(x=20), actor(x=1, owned=False)
        scene = self.scene(b, unowned, a)
        self.assertIs(self.request(scene, "west", 0), a)
        self.assertIs(self.request(scene, "east", 20), b)
        scene.finish()
        a.reset_mock()
        b.reset_mock()
        scene = self.scene(a, b, unowned)
        self.assertIs(self.request(scene, "east", 20), b)
        self.assertIs(self.request(scene, "west", 0), a)
        scene.finish()
        a.modify.assert_not_called()
        b.modify.assert_not_called()
        unowned.modify.assert_not_called()
        scene.subsystem.destroy_actor.assert_not_called()

    def test_class_change_replaces_only_that_key(self):
        old, neighbour, new = actor("a"), actor("b", x=20), actor("a", cls="Light")
        scene = self.scene(old, neighbour)
        scene.subsystem.spawn_actor_from_class.return_value = new
        self.assertIs(self.request(scene, "a", cls="Light"), new)
        self.request(scene, "b", 20)
        scene.finish()
        scene.subsystem.destroy_actor.assert_called_once_with(old)
        neighbour.modify.assert_not_called()

    def test_roundoff_and_equivalent_rotations_skip_writes_but_real_changes_do_not(self):
        a = actor("a")
        scene = self.scene(a)
        setter = Mock()
        self.assertFalse(scene.write(a, vector(0.123456), vector(0.123457), setter))
        self.assertTrue(scene.write(a, vector(0.123456), vector(0.13), setter))
        setter.assert_called_once()
        # Exact persisted ramp Euler representations versus the requested ones. Private quaternion
        # doubles return equivalent orientations without reproducing Unreal's quaternion math.
        for angle in (10, 25, 50):
            with self.subTest(ramp=angle):
                quaternion = Mock()
                quaternion.equals.side_effect = lambda other, tolerance: other == "same orientation"
                saved = SimpleNamespace(pitch=90, yaw=-angle, roll=0, quaternion=lambda q=quaternion: q)
                desired = SimpleNamespace(pitch=90, yaw=0, roll=angle, quaternion=lambda: "same orientation")
                different = SimpleNamespace(pitch=80, yaw=0, roll=angle, quaternion=lambda: "changed orientation")
                setter.reset_mock()
                a.modify.reset_mock()
                self.assertFalse(scene.write(a, saved, desired, setter))
                setter.assert_not_called()
                a.modify.assert_not_called()
                self.assertTrue(scene.write(a, saved, different, setter))
                setter.assert_called_once_with(different)

    def test_ambiguous_existing_or_requested_keys_fail_before_second_mutation(self):
        with self.assertRaisesRegex(AssertionError, "Duplicate builder key"):
            self.scene(actor("a"), actor("a"))
        scene = self.scene(actor("a"))
        self.request(scene, "a")
        with self.assertRaisesRegex(AssertionError, "duplicate key"):
            self.request(scene, "a")
        scene.subsystem.destroy_actor.assert_not_called()


class SharedAssetTests(unittest.TestCase):
    def test_existing_blueprint_and_material_do_not_compile_or_save(self):
        material_type = type("PrivateMaterial", (), {})
        material, blueprint, parent = material_type(), Mock(), object()
        unreal = Mock(Material=material_type)
        unreal.EditorAssetLibrary.does_asset_exist.return_value = True
        unreal.get_engine_subsystem.side_effect = AssertionError("Existing Blueprint must not edit templates")
        unreal.MaterialEditingLibrary.delete_all_material_expressions.side_effect = AssertionError(
            "Existing material must not rebuild its graph")
        unreal.load_class.return_value = parent
        unreal.BlueprintEditorLibrary.get_blueprint_parent_class.return_value = parent
        module = private_builder(unreal)
        unreal.load_asset.return_value = blueprint
        self.assertIs(module.traversable_child(object()), blueprint.generated_class.return_value)
        unreal.load_asset.return_value = material
        self.assertIs(module.sky_material(), material)
        unreal.BlueprintEditorLibrary.compile_blueprint.assert_not_called()
        unreal.get_engine_subsystem.assert_not_called()
        unreal.MaterialEditingLibrary.delete_all_material_expressions.assert_not_called()
        unreal.MaterialEditingLibrary.recompile_material.assert_not_called()
        unreal.EditorAssetLibrary.save_loaded_asset.assert_not_called()


    def test_navigation_brush_is_fitted_once_without_dirtying_or_notifying_on_rerun(self):
        unreal = Mock(Vector=vector)
        module = private_builder(unreal)
        volume = actor("navigation:ground-bounds", cls="NavMesh")
        volume.get_actor_location.return_value = vector(3500, -500, 900)
        volume.get_actor_scale3d.return_value = vector(1, 1, 1)
        volume.set_actor_scale3d.side_effect = lambda v: setattr(volume.get_actor_scale3d, "return_value", v)
        old_getter = volume.get_editor_property.side_effect
        brush = object()
        volume.get_editor_property.side_effect = lambda name: brush if name == "brush_component" else old_getter(name)

        def bounds(component):
            self.assertIs(component, brush)
            scale = volume.get_actor_scale3d()
            return volume.get_actor_location(), vector(80 * scale.x, 120 * scale.y, 200 * scale.z), 0

        unreal.SystemLibrary.get_component_bounds.side_effect = bounds
        subsystem = Mock()
        subsystem.get_all_level_actors.return_value = [volume]
        state = Reconcile(subsystem, "grey", TAG, EXTERNAL)
        result = module.fit_navigation_bounds(volume, state)
        self.assertEqual(result["center_cm"], [3500, -500, 900])
        self.assertEqual(result["extent_cm"], [6500, 3000, 1100])
        self.assertTrue(result["bounds_notified"])
        volume.set_actor_scale3d.assert_called_once()
        nav = unreal.NavigationSystemV1.get_navigation_system.return_value
        nav.on_navigation_bounds_updated.assert_called_once_with(volume)

        volume.modify.reset_mock()
        volume.set_actor_scale3d.reset_mock()
        unreal.NavigationSystemV1.get_navigation_system.reset_mock()
        nav.on_navigation_bounds_updated.reset_mock()
        state = Reconcile(subsystem, "grey", TAG, EXTERNAL)
        result = module.fit_navigation_bounds(volume, state)
        self.assertFalse(result["bounds_notified"])
        self.assertEqual(state.changed, set())
        volume.modify.assert_not_called()
        volume.set_actor_scale3d.assert_not_called()
        unreal.NavigationSystemV1.get_navigation_system.assert_not_called()
        nav.on_navigation_bounds_updated.assert_not_called()
