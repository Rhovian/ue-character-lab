"""Render and audit existing GLBs in Blender; originals are never modified.

Run: Blender --background --python-exit-code 1 --python scripts/blender_review.py -- --ids 03 04 05 01 02
"""
import argparse
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]


def point_at(obj, target):
    obj.rotation_euler = (Vector(target) - obj.location).to_track_quat('-Z', 'Y').to_euler()


def audit(obj):
    # Use Blender's welded temporary BMesh; UV seam duplicates aren't geometry holes.
    # Blender ships bmesh.ops.remove_doubles; no handwritten vertex welding.
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=1e-6)
    result = {'object': obj.name, 'vertices_welded': len(bm.verts), 'faces': len(bm.faces),
              'boundary_edges': sum(e.is_boundary for e in bm.edges),
              'nonmanifold_edges': sum(not e.is_manifold for e in bm.edges),
              'degenerate_faces': sum(f.calc_area() < 1e-12 for f in bm.faces)}
    bm.free()
    return result


def review(key, quick=False):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(ROOT / 'runs' / key / 'model.glb'))
    meshes = [obj for obj in bpy.context.scene.objects if obj.type == 'MESH']
    target = ROOT / 'runs/blender' / key
    target.mkdir(parents=True, exist_ok=True)
    (target / 'geometry.json').write_text(json.dumps([audit(obj) for obj in meshes], indent=2) + '\n')
    bounds = [obj.matrix_world @ Vector(v) for obj in meshes for v in obj.bound_box]
    lo = Vector([min(v[i] for v in bounds) for i in range(3)])
    hi = Vector([max(v[i] for v in bounds) for i in range(3)])
    center, size = (lo + hi) / 2, max(hi - lo)
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 16
    scene.cycles.use_denoising = True
    scene.render.resolution_x = scene.render.resolution_y = 640
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.world = bpy.data.worlds.new('Neutral studio')
    scene.world.use_nodes = True
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.18, 0.18, 0.18, 1)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 0.6
    scene.view_settings.view_transform = 'AgX'
    bpy.ops.object.camera_add()
    camera = bpy.context.object
    camera.name = 'Review camera'
    camera.data.type = 'ORTHO'
    camera.data.ortho_scale = size * 1.15
    scene.camera = camera
    for name, position, power in [('Key', (-2, -3, 3), 350), ('Fill', (3, -2, 1), 200),
                                  ('Rim', (0, 2, 3), 450)]:
        bpy.ops.object.light_add(type='AREA', location=center + Vector(position) * size)
        light = bpy.context.object
        light.name, light.data.energy, light.data.shape = name, power * size * size, 'DISK'
        light.data.size = size * 2
        point_at(light, center)
    clay = bpy.data.materials.new('Neutral clay')
    clay.diffuse_color = (0.45, 0.45, 0.45, 1)
    clay.use_nodes = True
    clay.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.45, 0.45, 0.45, 1)
    clay.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value = 0.7
    views = [('front', 0, False), ('three-quarter', 45, False), ('side', 90, False),
             ('back', 180, False), ('opposite-side', 270, False),
             ('opposite-quarter', 315, False), ('clay-front', 0, True), ('clay-side', 90, True)]
    if quick:
        views = views[:1]
    for name, angle, use_clay in views:
        radians = math.radians(angle)
        camera.location = center + Vector((math.sin(radians) * size * 3, -math.cos(radians) * size * 3, 0))
        point_at(camera, center)
        scene.view_layers[0].material_override = clay if use_clay else None
        scene.render.filepath = str(target / f'{name}.png')
        print(f'REVIEW {key} {name}', flush=True)
        bpy.ops.render.render(write_still=True)
    scene.view_layers[0].material_override = None
    camera.location = center + Vector((0, -size * 3, 0))
    point_at(camera, center)
    bpy.ops.object.select_all(action='DESELECT')
    for obj in meshes:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = meshes[0]
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type == 'VIEW_3D':
                area.spaces.active.region_3d.view_perspective = 'CAMERA'
                area.spaces.active.shading.type = 'MATERIAL'
    bpy.ops.wm.save_as_mainfile(filepath=str(target / 'review.blend'))
    print(f'REVIEW {key} complete: {target}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ids', nargs='+', choices=['01', '02', '03', '04', '05', '06'], required=True)
    parser.add_argument('--quick', action='store_true')
    args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else [])
    for key in args.ids:
        review(key, args.quick)
