"""Build AME and render the fitted body cameras. Run in background Blender 5.3."""
import json
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector, kdtree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.body_cage import cage
from scripts.reference_planes import load_image

OUT = ROOT / 'runs/body-blockout'


def build():
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    empty = bpy.context.scene
    with bpy.data.libraries.load(str(ROOT / 'runs/blender-reference/AME-reference.blend')) as (_, target):
        target.scenes = ['Scene']
    scene, = target.scenes
    bpy.context.window.scene = scene
    bpy.data.scenes.remove(empty)
    scene.name = 'AME • body blockout'
    # The reference build mirrors the side image to +Y. Restore the original profile on the +X cameras.
    manifest = json.loads((ROOT / 'references/manifest.json').read_text())
    for name, plate, entry in [('side', 'REF side', manifest['views']['side']),
                               ('head-side', 'HEAD head-side', manifest['head_details']['head-side'])]:
        scene.objects[plate].data, _ = load_image(ROOT / 'references' / entry['file'], entry, OUT, mask=name == 'side')
        scene.objects[plate].location.y *= -1
    scene.objects['Check head-side'].location.y *= -1
    vertices, faces, arm_faces = cage()
    mesh = bpy.data.meshes.new('AME • joint loops')
    mesh.from_pydata(vertices, [], faces)
    body = bpy.data.objects.new('AME • body | placeholder head', mesh)
    scene.collection.objects.link(body)
    for name in ('Body clay', 'Arm clay'):
        mat = bpy.data.materials.new(name)
        mat.diffuse_color = (.31, .54, .56, 1)
        mat.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = mat.diffuse_color
        mesh.materials.append(mat)
    for i in arm_faces:
        mesh.polygons[i].material_index = 1
    bpy.context.view_layer.objects.active = body
    body.select_set(True)
    mirror = body.modifiers.new('Bilateral X', 'MIRROR')
    bpy.ops.object.modifier_apply(modifier=mirror.name)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    tree = kdtree.KDTree(len(bm.verts))
    for i, v in enumerate(bm.verts):
        tree.insert(v.co, i)
    tree.balance()
    symmetry = max(tree.find(Vector((-v.co.x, v.co.y, v.co.z)))[2] for v in bm.verts)
    audit = {'faces': len(bm.faces), 'non_quads': sum(len(f.verts) != 4 for f in bm.faces),
             'non_manifold_edges': sum(not e.is_manifold for e in bm.edges), 'max_mirror_error_cm': symmetry * 100,
             'height_cm': 100 * (max(v.co.z for v in bm.verts) - min(v.co.z for v in bm.verts))}
    bm.to_mesh(mesh)
    bm.free()
    print('CAGE', audit, flush=True)
    if audit['non_quads'] or audit['non_manifold_edges'] or symmetry > 1e-7:
        raise ValueError('Cage failed its topology or mirror check')
    for poly in mesh.polygons:
        poly.use_smooth = True
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = 'RGBA'
    scene.cycles.samples = 4
    scene.world.node_tree.nodes['Background'].inputs['Color'].default_value = (.78, .78, .78, 1)
    light = bpy.data.lights.new('Clay key', 'SUN')
    light.energy = 2.4
    sun = bpy.data.objects.new(light.name, light)
    scene.collection.objects.link(sun)
    sun.rotation_euler = Vector((.5, .8, -1)).to_track_quat('-Z', 'Y').to_euler()
    scales = {}
    for view in ('front', 'rear', 'side'):
        plate, cam = scene.objects[f'REF {view}'], scene.objects[f'Check {view}']
        scene.render.resolution_x, scene.render.resolution_y = plate.data.size
        cam.location.z, cam.data.ortho_scale = plate.location.z, plate.empty_display_size
        scales[view] = 100 * cam.data.ortho_scale / max(plate.data.size)
    scene.camera = scene.objects['Check front']
    for area in bpy.context.screen.areas:
        if area.type == 'VIEW_3D':
            view = area.spaces.active.region_3d
            view.view_rotation = scene.camera.rotation_euler.to_quaternion()
            view.view_perspective, view.view_location, view.view_distance = 'ORTHO', (0, 0, .88), 2.66
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'AME-body.blend'))
    for view in ('front', 'rear', 'side', 'side-no-arms'):
        scene.camera = scene.objects[f'Check {view.split("-")[0]}']
        if view == 'side-no-arms':
            # Temporary closed shoulder surfaces for the arm-excluded side projection; the saved cage is intact.
            bm = bmesh.new()
            bm.from_mesh(mesh)
            bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index == 1], context='FACES')
            bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary])
            bm.to_mesh(mesh)
            bm.free()
        scene.render.filepath = str(OUT / f'{view}-clay.png')
        bpy.ops.render.render(write_still=True)
    (OUT / 'geometry.json').write_text(json.dumps({'audit': audit, 'cm_per_px': scales}, indent=2) + '\n')


if __name__ == '__main__':
    build()
