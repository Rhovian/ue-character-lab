"""Shared editor-only paths and ownership; no editor is contacted on import offline."""
import contextlib
import json
from pathlib import Path

import unreal

ROOT = Path(unreal.Paths.project_dir()).resolve()
SAVED = ROOT / 'Saved/Fitting'
PACKAGE = '/Game/AME/Fitting'
CONFIG = json.loads((ROOT / 'unreal-fitting.json').read_text())


def write(name, value):
    path = SAVED / name
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(value, indent=2) + '\n')
    temporary.replace(path)


def subsystem():
    return unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)


@contextlib.contextmanager
def editing(character):
    api = subsystem()
    owned = not api.is_object_added_for_editing(character)
    if owned and not api.try_add_object_to_edit(character):
        raise RuntimeError('MetaHuman editing state unavailable; check Core Data/editor log')
    try:
        yield api
    finally:
        if owned and api.is_object_added_for_editing(character):
            api.remove_object_to_edit(character)


def one_output(value):
    # UE5.8 shipped example_conform_from_custom_mesh.py documents both binding shapes.
    return value[0] if isinstance(value, tuple) and len(value) == 1 else value


def asset(kind):
    value = unreal.load_asset(CONFIG['inputs'][kind]['asset'])
    if not isinstance(value, unreal.StaticMesh):
        raise TypeError(f'Run import_heads.py first: missing StaticMesh {kind}')
    return value


def xyz(vector):
    return [float(vector.x), float(vector.y), float(vector.z)]
