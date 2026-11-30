"""MPFB 2.0.18 smoke base; run with Blender --background --python-exit-code 1 --python.

Append -- --audit to reopen independently. No rig, posing or reference fitting.
"""
import importlib
import json
import math
import sys
import tomllib
from pathlib import Path

import addon_utils
import bpy
from mathutils import Matrix

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'runs/mpfb-base'
# Blender 5.3 addon_utils.modules exposes extension-qualified module names; MPFB services are under that prefix.
PREFIX = next(m.__name__ for m in addon_utils.modules() if m.__name__.split('.')[-1] == 'mpfb')


def service(name, cls):
    return getattr(importlib.import_module(f'{PREFIX}.services.{name}'), cls)


def surface(body):
    """Evaluated MASK output excludes helpers and includes the active macro shape keys."""
    bpy.context.view_layer.update()
    obj = body.evaluated_get(bpy.context.evaluated_depsgraph_get())
    mesh = obj.to_mesh()
    points = [obj.matrix_world @ v.co for v in mesh.vertices]
    counts = {'vertices': len(points), 'faces': len(mesh.polygons),
              'quads': sum(len(p.vertices) == 4 for p in mesh.polygons)}
    obj.to_mesh_clear()
    return points, counts


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'runs/blender-reference/AME-reference.blend'))
    scene = bpy.context.scene
    # Original side plate faces +Y; rotate frontal plates/cameras together to make the scene consistent.
    turn = Matrix.Rotation(math.pi, 4, 'Z')
    for obj in scene.objects:
        if obj.name.startswith(('REF ', 'HEAD ', 'Check ')) and 'side' not in obj.name:
            obj.matrix_world = turn @ obj.matrix_world
    target = service('targetservice', 'TargetService')
    defaults = target.get_default_macro_info_dict()
    defaults['gender'] = 0.0  # v2.0.18 data/targets/macrodetails/macro.json: low=female, high=male.
    human = service('humanservice', 'HumanService')
    body = human.create_human(macro_detail_dict=defaults)
    body.name = 'AME MPFB base'
    data = Path(service('locationservice', 'LocationService').get_user_data())
    for kind, name in [('eyes', 'high-poly'), ('teeth', 'teeth_base'), ('tongue', 'tongue01')]:
        human.add_mhclo_asset(str(data / kind / name / f'{name}.mhclo'), body, asset_type=kind,
                             subdiv_levels=0, material_type='NONE', set_up_rigging=False)
    points, _ = surface(body)
    low, high = min(v.z for v in points), max(v.z for v in points)
    factor = 1.76784 / (high - low)
    # Native MPFB faces -Y; one half-turn matches the selected reference scene's +Y profile.
    body.rotation_euler.z = math.pi
    body.scale = (factor,) * 3
    body.location.z -= low * factor
    body['smoke_uniform_scale'] = factor
    body['smoke_macro_defaults'] = json.dumps(defaults)
    body['smoke_rotation_degrees'] = 180
    scene.camera = scene.objects['Check front']
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'AME-mpfb.blend'))


def audit():
    bpy.ops.wm.open_mainfile(filepath=str(OUT / 'AME-mpfb.blend'))
    body = bpy.data.objects['AME MPFB base']
    points, counts = surface(body)
    low, high = min(v.z for v in points), max(v.z for v in points)
    defaults = service('targetservice', 'TargetService').get_default_macro_info_dict()
    defaults['gender'] = 0.0
    actual = service('targetservice', 'TargetService').get_macro_info_dict_from_basemesh(body)
    for key in defaults:
        values = ((actual[key][k], v) for k, v in defaults[key].items()) if key == 'race' else [(actual[key], defaults[key])]
        assert all(abs(a - b) < 1e-6 for a, b in values), (actual, defaults)
    # Independent facial extremum checks detect a missing or double half-turn.
    face = [v for v in points if abs(v.x) < .012 and .86 * high < v.z < .96 * high]
    nose = max(face, key=lambda v: v.y)
    assert nose.y > .08, tuple(nose)
    assert abs(100 * (high - low) - 176.784) < .001 and abs(low) < .00001
    assert max(body.scale) - min(body.scale) < 1e-7
    assert not any(o.type == 'ARMATURE' for o in bpy.context.scene.objects)
    meshes = sorted(o.name for o in bpy.context.scene.objects if o.type == 'MESH')
    assert len(meshes) == 4 and all(any(k in n for n in meshes) for k in ('high-poly', 'teeth_base', 'tongue01'))
    package = importlib.import_module(PREFIX)
    version = tomllib.loads((Path(package.__file__).parent / 'blender_manifest.toml').read_text())['version']
    assert version == '2.0.18'
    result = {'blender': bpy.app.version_string, 'mpfb': version,
              'objects': [(o.name, o.type) for o in bpy.context.scene.objects], 'body_visible': counts,
              'body_raw_vertices': len(body.data.vertices), 'body_raw_faces': len(body.data.polygons),
              'height_cm': 100 * (high - low), 'sole_cm': 100 * low, 'scalp_cm': 100 * high,
              'facing': '+Y', 'nose_cm': [100 * v for v in nose], 'macro': actual,
              'uniform_scale': list(body.scale), 'rotation_degrees': body['smoke_rotation_degrees']}
    (OUT / 'audit.json').write_text(json.dumps(result, indent=2) + '\n')
    print('MPFB_AUDIT', json.dumps(result), flush=True)


if __name__ == '__main__':
    audit() if '--audit' in sys.argv else build()
