"""Build AME scalp-height reference scene; Blender 5.3, CPU. See README for invocation."""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.reference_geometry import detect_bounds, height_at, scalp_rows

DEFAULT_HEIGHT_CM = 176.784


def build(height, output):
    import bpy
    from mathutils import Vector

    from scripts.reference_heads import build_heads
    from scripts.reference_planes import image_plane, load_image, render_pixels, save_pixels, witness

    bpy.ops.wm.read_factory_settings(use_empty=True)
    output.mkdir(parents=True, exist_ok=True)
    scene = bpy.context.scene
    scene.unit_settings.system, scene.unit_settings.scale_length = 'METRIC', 1
    scene.unit_settings.length_unit = 'CENTIMETERS'
    scene.render.engine = 'CYCLES'
    scene.cycles.device, scene.cycles.samples = 'CPU', 1
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.world = bpy.data.worlds.new('Neutral')
    scene.world.color = (.75, .75, .75)
    scene.view_settings.view_transform = 'Standard'
    manifest = json.loads((ROOT / 'references/manifest.json').read_text())
    scalps = scalp_rows(manifest)
    label_material = bpy.data.materials.new('Check labels')
    label_material.use_nodes = True
    shader = label_material.node_tree.nodes.get('Principled BSDF')
    shader.inputs['Emission Color'].default_value = (1, 1, 1, 1)
    shader.inputs['Emission Strength'].default_value = 1
    report, renders, planes = {}, [], {}
    orientations = {'front': ((1, 0, 0), (0, -1, 0)), 'side': ((0, 1, 0), (1, 0, 0)),
                    'rear': ((-1, 0, 0), (0, 1, 0))}
    for name, entry in manifest['views'].items():
        image, pixels = load_image(ROOT / 'references' / entry['file'], entry, output, name == 'side', mask=True)
        _width, rows = image.size
        hair, sole = detect_bounds(pixels)
        scalp = scalps[name]
        scale = height / (sole - scalp)
        landmarks = {'hair_top': hair, 'scalp_top': scalp, **entry['landmarks_y'], 'soles': sole}
        if 'facial_xy' in entry:
            landmarks['eye'] = entry['facial_xy']['eye'][1]
        heights = {k: height_at(v, scalp, sole, height) for k, v in landmarks.items()}
        report[name] = {'hair_top_px': hair, 'scalp_top_px': scalp, 'sole_px': sole,
                        'height_cm': {k: v * 100 for k, v in heights.items()},
                        'hair_above_scalp_cm': (scalp - hair) * scale * 100,
                        'scalp_uncertainty_cm': entry['scalp_uncertainty_px'] * scale * 100,
                        'uncertainty_cm': {k: v * scale * 100 for k, v in entry['uncertainty_px'].items()},
                        'notes': entry['notes']}
        right, normal = (Vector(v) for v in orientations[name])
        center = Vector((0, 0, (sole - rows / 2) * scale))
        plane = image_plane(f'REF {name}', image, center, normal, scale, scene.collection)
        plane['landmarks_cm'] = report[name]['height_cm']
        planes[name] = plane
        temporary = witness(plane)
        bpy.ops.object.camera_add(location=normal * 4 + Vector((0, 0, height / 2)))
        camera = bpy.context.object
        camera.name, camera.data.type, camera.data.ortho_scale = f'Check {name}', 'ORTHO', height * 1.15
        camera.rotation_euler = (-normal).to_track_quat('-Z', 'Y').to_euler()
        scene.camera = camera
        labels = []
        for label, z in [(name.upper(), height * 1.06)] + [(k.upper(), v) for k, v in heights.items()]:
            # Hair and scalp are distinct; rear chin and side crotch are explicitly inferred.
            bpy.ops.object.text_add(location=right * (-.4 * height) + normal * .01 +
                                    Vector((0, 0, z + height * .005)))
            text = bpy.context.object
            if (name, label) in {('rear', 'CHIN'), ('side', 'CROTCH')}:
                label += ' (INFERRED)'
            if label == 'SCALP_TOP':
                label += ' (EST.)'
            text.rotation_euler, text.data.body = plane.rotation_euler, label
            text.data.size = height * .011
            text.data.materials.append(label_material)
            labels.append(text)
        array = render_pixels(scene, output / f'{name}.png', (1000, 1400))
        for key, value in heights.items():
            y = round((.5 + (value - height / 2) / camera.data.ortho_scale) * 1400)
            color = (1, .3, .05) if key == 'scalp_top' else (.1, .45, .85)
            array[max(0, y - 1):min(1400, y + 2), :, :3] = color
        renders.append(array)
        for obj in [temporary, *labels]:
            bpy.data.objects.remove(obj, do_unlink=True)
        camera.hide_set(True)
        print(f'REFERENCE {name}: hair={hair}px scalp={scalp:.3f}px sole={sole}px {report[name]}', flush=True)
    common = ['hair_top', 'scalp_top', 'chin', 'shoulders', 'crotch', 'knees', 'soles']
    report['spread_cm'] = {k: max(report[v]['height_cm'][k] for v in orientations) -
                           min(report[v]['height_cm'][k] for v in orientations) for k in common}
    save_pixels(output / 'landmark-sheet.png', np.concatenate(renders, axis=1))
    report['head_details'] = build_heads(manifest, planes, report, output, label_material)
    report['scalp_method'] = manifest['scalp_method']
    (output / 'landmarks.json').write_text(json.dumps(report, indent=2) + '\n')
    bpy.ops.object.empty_add(type='CUBE', location=(.65, 0, height / 2))
    marker = bpy.context.object
    marker.name, marker.scale, marker.hide_select = f'Scalp height {height * 100:g} cm', (.005, .005, height / 2), True
    bpy.ops.object.select_all(action='DESELECT')
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == 'VIEW_3D':
                area.spaces.active.region_3d.view_rotation = Vector((0, -1, 0)).to_track_quat('Z', 'Y')
                area.spaces.active.region_3d.view_perspective = 'ORTHO'
                area.spaces.active.region_3d.view_location = (0, 0, height / 2)
                area.spaces.active.region_3d.view_distance = height * 1.5
    bpy.ops.wm.save_as_mainfile(filepath=str(output / 'AME-reference.blend'))
    print(f'REFERENCE saved {output}; spread_cm={report["spread_cm"]}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--height-cm', type=float, default=DEFAULT_HEIGHT_CM)
    parser.add_argument('--output', type=Path, default=ROOT / 'runs/blender-reference')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
    if not np.isfinite(args.height_cm) or args.height_cm <= 0:
        parser.error('--height-cm must be finite and positive')
    build(args.height_cm / 100, args.output.resolve())
