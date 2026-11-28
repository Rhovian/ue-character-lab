"""Soft-studio shaded renders of the AME head in one world framing shared with the reference plates."""
import json
import sys
from math import cos, radians, sin
from pathlib import Path

import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
# `-- --into baseline` renders the same rig into a subdirectory, for a before/after against an older builder.
ARGS = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = ROOT / 'runs/head-model/review' / (ARGS[ARGS.index('--into') + 1] if '--into' in ARGS else '')
FOCUS = Vector((0, -.045, 1.655))
# Key, fill and rim softboxes in metres, offset from the focus and yawed with the camera.
RIG = [((-.70, -.86, .62), 34, .60), ((.84, -.52, -.14), 10, .70), ((.34, .82, .58), 17, .48)]
# One world box frames every panel: half-width, floor and ceiling in centimetres.
FRAME = {'half_cm': 12., 'bottom_cm': 152., 'top_cm': 178.4, 'depth_centre_cm': -4.}
SIZE = (720, 792)
VIEWS = {'front': 0., 'quarter': 34., 'profile': 90.}
SKIN = {'Body clay': (.74,.52,.44), 'Arm clay': (.74,.52,.44), 'Head clay': (.74,.52,.44),
        'Lips': (.62,.32,.31), 'Lip seam': (.38,.17,.17), 'Lid': (.66,.42,.38), 'Nostril': (.30,.15,.15)}
CLAY = dict.fromkeys([*SKIN, 'Eye guide'], (.44,.43,.42))


def base_colour(name, rgb):
    material = bpy.data.materials.get(name)
    if material:
        material.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (*rgb, 1)
        material.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value = .52
        material.diffuse_color = (*rgb, 1)


def light_rig(scene):
    """Replace the flat clay sun with three softboxes that follow the camera yaw."""
    for obj in [o for o in scene.objects if o.type == 'LIGHT']:
        bpy.data.objects.remove(obj, do_unlink=True)
    lamps = []
    for index, (offset, energy, size) in enumerate(RIG):
        data = bpy.data.lights.new(f'Softbox {index}', 'AREA')
        data.energy, data.shape, data.size = energy, 'DISK', size
        obj = bpy.data.objects.new(data.name, data)
        scene.collection.objects.link(obj)
        lamps.append((obj, Vector(offset)))
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = .16
    return lamps


def aim(obj, offset):
    obj.location = FOCUS + offset
    obj.rotation_euler = (FOCUS - obj.location).to_track_quat('-Z', 'Y').to_euler()


def plate_frames(scene):
    """Record each registered plate's pixel transform so the sheet can crop to the same world box."""
    manifest = json.loads((ROOT / 'references/manifest.json').read_text())
    anchors = {**{k: v['facial_xy'] for k, v in manifest['head_details'].items()},
               **{k: v['facial_xy'] for k, v in manifest['views'].items() if 'facial_xy' in v}}
    plates = {}
    for obj in scene.objects:
        if obj.type != 'EMPTY' or not obj.data:
            continue
        name = obj.name.split(' ', 1)[1]
        if name not in anchors:
            continue
        width, height = obj.data.size
        scale = 100 * obj.empty_display_size / max(width, height)
        profile = name in ('side', 'head-side')
        # Frontal plates are cropped on their annotated anatomical midline, profiles on native registration.
        centre = (100 * obj.location[1] if profile
                  else scale * (width / 2 - anchors[name]['eye'][0]) + 100 * obj.location[0])
        plates[name] = {'file': f'references/{name}.png', 'scale_cm_px': scale, 'size_px': [width, height],
                        'centre_cm': centre, 'height_cm': 100 * obj.location[2], 'profile': profile}
    return plates


def render():
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'runs/head-model/AME-head.blend'))
    scene = bpy.context.scene
    plates = plate_frames(scene)
    lamps = light_rig(scene)
    camera = scene.objects['Check front']
    scene.camera = camera
    camera.data.type = 'ORTHO'
    span = (FRAME['top_cm'] - FRAME['bottom_cm']) / 100
    scene.render.resolution_x, scene.render.resolution_y = SIZE
    camera.data.ortho_scale = span * max(SIZE) / SIZE[1]
    scene.render.film_transparent = False
    scene.cycles.samples = 48
    height = (FRAME['top_cm'] + FRAME['bottom_cm']) / 200
    for view, yaw in VIEWS.items():
        angle = radians(yaw)
        centre = Vector((0, FRAME['depth_centre_cm'] / 100 if view == 'profile' else 0, height))
        # Orbit the camera and its rig together so every panel reads the same light on the form.
        offset = Vector((4 * sin(angle), -4 * cos(angle), 0))
        camera.location = centre + offset
        camera.rotation_euler = (-offset).to_track_quat('-Z', 'Y').to_euler()
        for obj, rig in lamps:
            aim(obj, Vector((rig.x * cos(angle) - rig.y * sin(angle), rig.x * sin(angle) + rig.y * cos(angle), rig.z)))
        for pass_name, tones in (('clay', CLAY), ('skin', SKIN)):
            for name, rgb in tones.items():
                base_colour(name, rgb)
            scene.render.filepath = str(OUT / f'{view}-{pass_name}.png')
            bpy.ops.render.render(write_still=True)
    frame = {**FRAME, 'render_size': list(SIZE), 'scale_cm_px': span * 100 / SIZE[1],
             'centre_cm': [0., FRAME['depth_centre_cm']], 'height_cm': (FRAME['top_cm'] + FRAME['bottom_cm']) / 2}
    (OUT / 'review.json').write_text(json.dumps({'frame': frame, 'plates': plates}, indent=2) + '\n')
    print('REVIEW', frame['scale_cm_px'], sorted(plates), flush=True)


if __name__ == '__main__':
    sys.exit(render())
