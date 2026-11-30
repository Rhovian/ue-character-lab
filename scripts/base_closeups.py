"""Close-up clay renders of both hands and both feet, for before/after review of the base fit.

Two modes, because Blender's interpreter has no PIL and the venv has no bpy, the same split the
MPFB review already uses:

    Blender --background --python-exit-code 1 --python scripts/base_closeups.py -- \
        --blend runs/base-fit/AME-base-fit.blend --out runs/base-fit/closeups/after
    python scripts/base_closeups.py --sheet runs/base-fit/closeups/before runs/base-fit/closeups/after

Rendering reuses head_review's soft studio rig so relief reads as it does in the head sheets.
Each extremity is framed from its own bounding box in the blend under review, so one command
frames the source base and the fitted result the same way with no hand-placed cameras.
"""
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

# Reach back from the fingertip / up from the sole, in metres, to take in the wrist and the ankle.
SPAN = {'hand': .19, 'foot': .15}
# Yaw outward from the body, in degrees from straight ahead.
ANGLES = (('front', 0.0), ('quarter', 48.0), ('outer', 90.0))
PARTS = (('hand', 1.0, 'L'), ('hand', -1.0, 'R'), ('foot', 1.0, 'L'), ('foot', -1.0, 'R'))
SIZE = (560, 560)


def extremity(points, part, side):
    """The vertices of one hand or one foot, taken from the mesh's own extent."""
    half = points[side * points[:, 0] > 0]
    if part == 'hand':
        reach = side * half[:, 0]
        return half[reach > reach.max() - SPAN['hand']]
    return half[half[:, 2] < points[:, 2].min() + SPAN['foot']]


def render(blend, out):
    import bpy
    from mathutils import Vector

    from scripts import head_review as studio
    out.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(blend.resolve()))
    scene = bpy.context.scene
    clay = bpy.data.materials.new('Closeup clay')
    clay.use_nodes = True
    clay.diffuse_color = (.44, .43, .42, 1)
    shader = clay.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = clay.diffuse_color
    shader.inputs['Roughness'].default_value = .52
    for obj in [o for o in scene.objects if o.type == 'MESH']:
        obj.data.materials.clear()
        obj.data.materials.append(clay)
    body = bpy.data.objects['Body']
    matrix = np.array(body.matrix_world)
    flat = np.empty(len(body.data.vertices) * 3)
    body.data.vertices.foreach_get('co', flat)
    points = flat.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]
    scene.render.engine, scene.cycles.device, scene.cycles.samples = 'CYCLES', 'CPU', 24
    scene.render.film_transparent = False
    scene.render.resolution_x, scene.render.resolution_y = SIZE
    lamps = studio.light_rig(scene)
    for lamp, _ in lamps:
        lamp.data.energy *= .3
    camera = bpy.data.objects.new('Closeup camera', bpy.data.cameras.new('Closeup camera'))
    scene.collection.objects.link(camera)
    scene.camera, camera.data.type = camera, 'ORTHO'
    for part, side, label in PARTS:
        region = extremity(points, part, side)
        centre = Vector((region.min(axis=0) + region.max(axis=0)) / 2)
        camera.data.ortho_scale = float((region.max(axis=0) - region.min(axis=0)).max()) * 1.35
        for name, yaw in ANGLES:
            angle = np.radians(180.0 - side * yaw)
            offset = Vector((2 * np.sin(angle), -2 * np.cos(angle), .35))
            camera.location = centre + offset
            camera.rotation_euler = (-offset).to_track_quat('-Z', 'Y').to_euler()
            studio.FOCUS = centre
            for lamp, rig in lamps:
                studio.aim(lamp, Vector((rig.x * np.cos(angle) - rig.y * np.sin(angle),
                                         rig.x * np.sin(angle) + rig.y * np.cos(angle), rig.z)) * .45)
            scene.render.filepath = str(out / f'{part}-{label}-{name}.png')
            bpy.ops.render.render(write_still=True)
    print('CLOSEUPS', out, flush=True)


def compose(before, after, out):
    """One row per extremity, each view as an adjacent before/after pair."""
    from PIL import Image

    from contact_sheet import sheet
    rows = []
    for part, _, label in PARTS:
        row = []
        for name, _ in ANGLES:
            for tag, folder in (('before', before), ('after', after)):
                row.append((f'{part} {label} | {name} | {tag}',
                            Image.open(folder / f'{part}-{label}-{name}.png')))
        rows.append(row)
    sheet(rows, out, width=330, height=330)
    print('CLOSEUP_SHEET', out, flush=True)


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    if '--sheet' in options:
        index = options.index('--sheet')
        before, after = Path(options[index + 1]), Path(options[index + 2])
        compose(before, after, after.parent / 'closeup-sheet.png')
        return
    blend = Path(options[options.index('--blend') + 1]) if '--blend' in options else \
        ROOT / 'runs/base-fit/AME-base-fit.blend'
    out = Path(options[options.index('--out') + 1]) if '--out' in options else ROOT / 'runs/base-fit/closeups'
    render(blend, out)


if __name__ == '__main__':
    main()
