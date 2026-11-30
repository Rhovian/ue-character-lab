"""Render MPFB clay and registered plates; reuse head_review's soft studio rig, CPU only.

Append ``-- --blend <file> --out <directory>`` to review a different MPFB build, such as the
fitted character. Head views also get a skin pass, because a neutral clay hides the relief that
decides whether a face reads as the right person.
"""
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import head_review as studio
from scripts.reference_planes import witness

ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
BLEND = Path(ARGS[ARGS.index('--blend') + 1]) if '--blend' in ARGS else ROOT / 'runs/mpfb-base/AME-mpfb.blend'
OUT = Path(ARGS[ARGS.index('--out') + 1]) if '--out' in ARGS else ROOT / 'runs/mpfb-base/review'
VIEWS = [('front', 180, 'REF front'), ('side', 90, 'REF side'), ('rear', 0, 'REF rear'),
         ('quarter', 146, 'REF front'), ('head', 180, 'HEAD bald-head'),
         ('head-quarter', 146, 'HEAD head-front-1'), ('head-profile', 90, 'REF side')]
SKIN = (.74, .52, .44, 1)


def render():
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(BLEND.resolve()))
    scene = bpy.context.scene
    meshes = [o for o in scene.objects if o.type == 'MESH']
    clay = bpy.data.materials.new('MPFB review clay')
    clay.use_nodes = True
    clay.diffuse_color = (.44, .43, .42, 1)
    shader = clay.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = clay.diffuse_color
    shader.inputs['Roughness'].default_value = .52
    for obj in meshes:
        obj.data.materials.clear()
        obj.data.materials.append(clay)
    scene.render.engine, scene.cycles.device, scene.cycles.samples = 'CYCLES', 'CPU', 24
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = 'RGBA'
    lamps = studio.light_rig(scene)
    for lamp, _ in lamps:
        lamp.data.energy *= .3  # The reference scene uses Standard; keep its clay highlights below clipping.
    camera = scene.objects['Check front']
    scene.camera, camera.data.type = camera, 'ORTHO'
    for name, yaw, plate_name in VIEWS:
        head = name.startswith('head')
        scene.render.resolution_x, scene.render.resolution_y = (720, 792) if head else (540, 760)
        camera.data.ortho_scale = .264 if head else 2.08
        centre = Vector((0, .04 if head else 0, 1.652 if head else .884))
        angle = math.radians(yaw)
        offset = Vector((4 * math.sin(angle), -4 * math.cos(angle), 0))
        camera.location, camera.rotation_euler = centre + offset, (-offset).to_track_quat('-Z', 'Y').to_euler()
        studio.FOCUS = centre
        for obj, rig in lamps:
            studio.aim(obj, Vector((rig.x * math.cos(angle) - rig.y * math.sin(angle),
                                   rig.x * math.sin(angle) + rig.y * math.cos(angle), rig.z)))
        scene.render.filepath = str(OUT / f'{name}-clay.png')
        bpy.ops.render.render(write_still=True)
        if head:
            shader.inputs['Base Color'].default_value = SKIN
            scene.render.filepath = str(OUT / f'{name}-skin.png')
            bpy.ops.render.render(write_still=True)
            shader.inputs['Base Color'].default_value = clay.diffuse_color
        for obj in meshes:
            obj.hide_render = True
        plates = [witness(scene.objects[plate_name])]
        if name == 'quarter':
            plates.append(witness(scene.objects['REF side'], opacity=.5))
        scene.render.filepath = str(OUT / f'{name}-plate.png')
        bpy.ops.render.render(write_still=True)
        for obj in plates:
            bpy.data.objects.remove(obj, do_unlink=True)
        for obj in meshes:
            obj.hide_render = False
    print('MPFB_REVIEW', OUT, flush=True)


if __name__ == '__main__':
    render()
