"""Private authoring doubles: no Unreal import, editor, MCP or binary writes."""

import contextlib
import io
import types
import unittest

from scripts.unreal import drone_assets as slot


class Object:
    def __init__(self, path, api=None, **props):
        self.path, self.api, self.props = path, api, props

    @classmethod
    def static_class(cls):
        return cls

    def get_path_name(self):
        return self.path

    def get_editor_property(self, key):
        return self.props[key]

    def set_editor_property(self, key, value):
        self.props[key] = value

    def modify(self):
        self.api.modified.append(self.path)
        self.api.dirty.add(self.path.split(".", 1)[0])


class Material(Object):
    pass


class SkeletalMesh(Object):
    pass


class StaticMesh(Object):
    pass


class Tuning(Object):
    pass


class Drone(Object):
    pass


class Schema(Object):
    pass


class Tree(Object):
    pass


class Blueprint(Object):
    def generated_class(self):
        return self


class Factory(Object):
    def __init__(self):
        super().__init__("/Engine/Transient.Factory")


class Component(Object):
    def get_skeletal_mesh_asset(self):
        return self.props["skeletal_mesh_asset"]

    def set_skeletal_mesh_asset(self, value):
        self.props["skeletal_mesh_asset"] = value

    def set_static_mesh(self, value):
        self.props["static_mesh"] = value
        return True

    def set_anim_instance_class(self, value):
        self.props["anim_class"] = value

    def get_material(self, index):
        values = self.props["override_materials"]
        return values[index] if index < len(values) else None

    def set_material(self, index, value):
        values = self.props["override_materials"]
        values.extend([None] * (index + 1 - len(values)))
        values[index] = value

    def does_socket_exist(self, name):
        return name == "skill_join" and self.get_skeletal_mesh_asset() is not None

    def get_attach_parent(self):
        return self.props["parent"]

    def get_attach_socket_name(self):
        return self.props["socket"]

    def attach_to_component(self, parent, socket, *_args):
        self.props.update(parent=parent, socket=socket)
        return True

    def set_state_tree(self, tree):
        self.props["state_tree_ref"].props["state_tree"] = tree

    def set_start_logic_automatically(self, value):
        self.props["start_logic_automatically"] = value


class EditorDouble:
    def __init__(self):
        self.modified, self.saved, self.created = [], [], []
        self.dirty = {"/Game/Other/Dirty"}
        self.compile_count, self.lose_defaults, self.save_failure = 0, False, None
        self.assets = {path: Object(path + ".Asset") for path in slot.DEPENDENCIES}
        self.assets.update({path: cls(path + ".Asset") for path, cls in (
            (slot.BODY, SkeletalMesh), (slot.GUN, StaticMesh),
            (slot.BODY_MATERIAL, Material), (slot.GUN_MATERIAL, Material), (slot.TREE, Tree),
        )})
        self.tree_data = Object("tree data", schema=Schema("schema", context_actor_class=Drone), sub_trees=[
            Object("root", children=[], tasks=[Object("task", node=types.SimpleNamespace(
                export_text=lambda: "/Script/AME.DroneFlightTask"))]),
        ])
        self.api = types.SimpleNamespace(
            DroneCharacter=Drone, DroneTuning=Tuning, StateTree=Tree, Blueprint=Blueprint,
            SkeletalMesh=SkeletalMesh, StaticMesh=StaticMesh, MaterialInterface=Material,
            StateTreeComponentSchema=Schema, UnrealEditorSubsystem=object,
            StateTreeEditorData=types.SimpleNamespace(get_editor_data=lambda _: self.tree_data),
            DataAssetFactory=Factory, Vector=lambda *v: v, Rotator=lambda *v: v,
            AnimationMode=types.SimpleNamespace(ANIMATION_BLUEPRINT=0),
            AttachmentRule=types.SimpleNamespace(KEEP_RELATIVE=0),
            get_editor_subsystem=lambda _: types.SimpleNamespace(get_game_world=lambda: None),
            load_asset=self.assets.get, get_default_object=lambda bp: bp.props["cdo"],
            EditorAssetLibrary=types.SimpleNamespace(does_asset_exist=lambda p: p in self.assets,
                                                   save_loaded_asset=self.save),
            EditorLoadingAndSavingUtils=types.SimpleNamespace(get_dirty_content_packages=lambda: [
                types.SimpleNamespace(get_name=lambda p=p: p) for p in self.dirty]),
            AssetToolsHelpers=types.SimpleNamespace(get_asset_tools=lambda: self),
            BlueprintEditorLibrary=types.SimpleNamespace(create_blueprint_asset_with_parent=self.blueprint,
                                                        get_blueprint_parent_class=lambda bp: bp.props["parent"],
                                                        compile_blueprint=self.compile),
        )

    def blueprint(self, path, parent):
        self.created.append(path)
        self.dirty.add(path)
        component_props = {"relative_location": (0, 0, 0), "relative_rotation": (0, 0, 0), "relative_scale3d": (1, 1, 1)}
        mesh = Component(path + ".CDO:Mesh", self, skeletal_mesh_asset=None, anim_class=None,
                         animation_mode=0, override_materials=[], **component_props)
        gun = Component(path + ".CDO:Gun", self, static_mesh=None, override_materials=[],
                        parent=mesh, socket="None", **component_props)
        autonomy = Component(path + ".CDO:Autonomy", self, state_tree_ref=Object("ref", state_tree=None),
                             start_logic_automatically=False)
        cdo = Drone(path + ".CDO", self, mesh=mesh, gun=gun, autonomy=autonomy, tuning=None)
        bp = Blueprint(path + ".BP", self, parent=parent, cdo=cdo)
        self.assets[path] = bp
        return bp

    def create_asset(self, name, directory, cls, _factory):
        path = directory + "/" + name
        self.created.append(path)
        self.dirty.add(path)
        self.assets[path] = cls(path + ".Data", self, speed=500)
        return self.assets[path]

    def compile(self, bp):
        self.compile_count += 1
        if self.lose_defaults and self.compile_count >= 2:
            bp.props["cdo"].props["tuning"] = None
        return True

    def save(self, asset, only_if_is_dirty):
        assert only_if_is_dirty is False
        if asset.path.split(".", 1)[0] == self.save_failure:
            return False
        self.saved.append(asset.path.split(".", 1)[0])
        self.dirty.discard(asset.path.split(".", 1)[0])
        return True

    def run(self):
        with contextlib.redirect_stdout(io.StringIO()) as output:
            result = slot.author(self.api)
        return result, output.getvalue()


class DroneAssetTests(unittest.TestCase):
    def test_create_rerun_and_repair_save_only_owned_assets_preserving_tuning(self):
        editor = EditorDouble()
        result, output = editor.run()
        self.assertEqual(result, [slot.TUNING, slot.BP])
        self.assertIn('DRONE_SAVED_PACKAGES=["/Game/AME/Drone/Data/DA_DroneTuning",', output)
        editor.assets[slot.TUNING].props["speed"] = 123  # Operator retuning survives rerun.
        cdo = editor.assets[slot.BP].props["cdo"]
        cdo.props["gun"].props["relative_location"] = (4, 5, 6)
        result, output = editor.run()
        self.assertEqual(result, [])
        self.assertIn("DRONE_SAVED_PACKAGES=[]", output)
        self.assertEqual(editor.compile_count, 2)
        cdo.props["mesh"].props["skeletal_mesh_asset"] = None  # Repair an owned drift.
        self.assertEqual(editor.run()[0], [slot.BP])
        self.assertEqual(editor.assets[slot.TUNING].props["speed"], 123)
        self.assertEqual(cdo.props["gun"].props["relative_location"], (4, 5, 6))
        self.assertTrue(all(p.startswith(slot.BP + ".") for p in editor.modified))
        self.assertNotIn(slot.TREE, editor.saved)  # Manual tree is validated/read, never overwritten.

    def test_failures_stop_foreign_writes_and_report_partial_saves(self):
        for case, message in (("dependency", "Missing:"), ("manual", "Create/compile/save"),
                              ("redirect", "Refusing foreign"), ("template", "Refusing foreign"),
                              ("compile", "lost assigned defaults"), ("parent", "must directly derive"), ("save", "Save failed")):
            with self.subTest(case=case):
                editor = EditorDouble()
                if case == "dependency":
                    del editor.assets[slot.DEPENDENCIES[0]]
                elif case == "manual":
                    del editor.assets[slot.TREE]
                elif case in ("redirect", "template", "parent"):
                    bp = editor.blueprint(slot.BP, Drone)
                    if case == "redirect":
                        bp.path = "/Game/Other/BP.BP"
                    elif case == "template":
                        bp.props["cdo"].props["mesh"].path = "/Script/AME.Default__Drone:Mesh"
                    else:
                        bp.props["parent"] = SkeletalMesh
                elif case == "compile":
                    editor.lose_defaults = True
                else:
                    editor.save_failure = slot.BP
                with contextlib.redirect_stdout(io.StringIO()) as output, self.assertRaisesRegex(RuntimeError, message):
                    slot.author(editor.api)
                self.assertEqual(editor.saved, [slot.TUNING] if case == "save" else [])
                if case == "save":
                    self.assertIn(slot.TUNING, output.getvalue())
                    self.assertNotIn(slot.BP, output.getvalue())
                    editor.save_failure = None
                    self.assertEqual(editor.run()[0], [slot.BP])
                if case in ("dependency", "manual", "redirect"):
                    self.assertEqual(editor.modified, [])
