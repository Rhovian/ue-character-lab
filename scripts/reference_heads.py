"""Head-detail collections and diagnostic comparisons; facial alignment never uses hair."""
import json
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

from scripts.reference_geometry import face_errors, fit_face
from scripts.reference_planes import image_plane, load_image, render_pixels, save_pixels, witness


def build_heads(manifest, body_planes, body_report, output, label_material):
    scene = bpy.context.scene
    parent = bpy.data.collections.new('Head details - toggle one variant')
    scene.collection.children.link(parent)
    report, sheets = {}, []
    for index, (name, entry) in enumerate(manifest['head_details'].items()):
        view = entry['view']
        body = body_planes[view]
        points = manifest['views'][view]['facial_xy']
        scale, offset = fit_face(entry['facial_xy'], points)
        body_scale = body.empty_display_size / max(body.data.size)
        rotation = body.rotation_euler.to_matrix()
        right, normal = rotation @ Vector((1, 0, 0)), rotation @ Vector((0, 0, 1))
        source = Path(__file__).resolve().parents[1] / 'references' / entry['file']
        image, _ = load_image(source, entry, output, mirror=view == 'side')
        mapped_center = np.array(image.size) / 2 * scale + offset
        sign = -1 if view == 'side' else 1
        dx = sign * (mapped_center[0] - body.data.size[0] / 2) * body_scale
        z = (body_report[view]['sole_px'] - mapped_center[1]) * body_scale
        collection = bpy.data.collections.new(f'Head detail - {name}')
        parent.children.link(collection)
        depth = .002 * (index + 1)
        plate = image_plane(f'HEAD {name}', image, right * dx + normal * depth + Vector((0, 0, z)),
                            normal, body_scale * scale, collection)
        errors = face_errors(entry['facial_xy'], points, scale, offset, body_scale, mirror=view == 'side')
        report[name] = {'view': view, 'scale_to_body_pixels': scale, 'offset_body_pixels': offset.tolist(),
                        'depth_offset_cm': depth * 100, 'errors': errors,
                        'fit': 'Eye midpoint XY and chin height fitted; uniform scale, no rotation, warp or hair fit.',
                        'uncertainty_cm': {k: (v * scale + 3) * body_scale * 100
                                           for k, v in entry['uncertainty_px'].items()}}
        plate['alignment_errors_json'] = json.dumps(errors)
        camera_center = right * (sign * (points['eye'][0] - body.data.size[0] / 2) * body_scale)
        camera_center.z = (body_report[view]['height_cm']['chin'] + body_report[view]['height_cm']['eye']) / 200 + .05
        bpy.ops.object.camera_add(location=camera_center + normal * 4)
        camera = bpy.context.object
        camera.name, camera.data.type, camera.data.ortho_scale = f'Check {name}', 'ORTHO', .58
        camera.rotation_euler = (-normal).to_track_quat('-Z', 'Y').to_euler()
        scene.camera = camera
        bpy.ops.object.text_add(location=camera_center + right * -.235 + Vector((0, 0, .265)))
        label = bpy.context.object
        label.rotation_euler, label.data.size = body.rotation_euler, .013
        label.data.materials.append(label_material)
        panels = []
        for source, opacity, title in [(body, 1, 'BODY'), (plate, 1, 'DETAIL'), (plate, .5, 'OVERLAY')]:
            label.data.body = f'{name}: {title}'
            background = witness(body) if opacity < 1 else None
            temporary = witness(source, opacity)
            array = render_pixels(scene, output / f'{name}-{title.lower()}.png', (600, 700))
            panels.append(array)
            for obj in [temporary] + ([background] if background else []):
                bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.objects.remove(label, do_unlink=True)
        overlay = panels[2]
        # NumPy has no image-landmark renderer; map the orthographic camera projection explicitly.
        for fitted, color, panel in [(False, (.05, .6, 1), panels[0]), (True, (1, .35, .05), panels[1])]:
            for key in ('eye', 'nose', 'chin', 'ear'):
                xy = np.array(entry['facial_xy'][key]) * scale + offset if fitted else np.array(points[key])
                x_world = sign * (xy[0] - body.data.size[0] / 2) * body_scale
                z_world = (body_report[view]['sole_px'] - xy[1]) * body_scale
                x = round(300 + (x_world - camera_center.dot(right)) / .58 * 700)
                y = round(350 + (z_world - camera_center.z) / .58 * 700)
                for target in (panel, overlay):
                    target[max(0, y - 1):min(700, y + 2), max(0, x - 6):min(600, x + 7), :3] = color
                    target[max(0, y - 6):min(700, y + 7), max(0, x - 1):min(600, x + 2), :3] = color
        sheets.append(np.concatenate(panels, axis=1))
        camera.hide_set(True)
        bpy.context.view_layer.update()
        bpy.context.view_layer.layer_collection.children[parent.name].children[collection.name].hide_viewport = True
        print(f'HEAD {name}: errors_cm={errors}', flush=True)
    save_pixels(output / 'head-comparison-sheet.png', np.concatenate(sheets[::-1], axis=0))
    return report
