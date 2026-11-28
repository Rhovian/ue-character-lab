"""Join AME's facial cage to the accepted neck and render each registered plate in Blender 5.3."""
import json
import sys
from math import atan2, pi
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Vector, kdtree
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.head_cage import EYE, RADIUS, finish_contours, head_cage

OUT = ROOT / 'runs/head-model'


def material(name, rgb):
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*rgb, 1)
    mat.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = mat.diffuse_color
    return mat


def globe(side):
    bpy.ops.mesh.primitive_cube_add(size=2, location=(EYE * [side,1,1])/100)
    obj = bpy.context.object
    obj.name = 'Eye • ' + ('screen R' if side == 1 else 'screen L')
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.subdivide(number_cuts=15)
    bpy.ops.object.mode_set(mode='OBJECT')
    for v in obj.data.vertices:
        v.co = v.co.normalized() * (RADIUS-.24)/100
    obj.data.materials.append(bpy.data.materials['Eye guide'])
    for f in obj.data.polygons:
        f.use_smooth = True



def build():
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'runs/body-blockout/AME-body.blend'))
    scene = bpy.context.scene
    body, = [o for o in scene.objects if o.type == 'MESH']
    points, faces, tags, zones = head_cage()
    mesh = bpy.data.meshes.new('Facial cage')
    mesh.from_pydata(points, [], faces)
    mesh.materials.append(body.data.materials[0])
    mesh.materials.append(body.data.materials[0])
    tones = {'Lid':(.30,.18,.13),'Lips':(.51,.25,.22),'Lip seam':(.33,.15,.14),'Nostril':(.26,.15,.13)}
    for name in tones:
        mesh.materials.append(material(name, (.25,.40,.41)))
    for face in mesh.polygons:
        face.material_index = (2+list(tones).index(zones[face.index]) if face.index in zones
                               else int(max(face.vertices) < 64))  # Throat below the mandibular loop.
    head = bpy.data.objects.new(mesh.name, mesh)
    scene.collection.objects.link(head)
    bpy.context.view_layer.objects.active = head
    for name, i in tags.items():
        head.vertex_groups.new(name=name).add([i],1,'REPLACE')
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bm.to_mesh(mesh)
    bm.free()
    smooth = head.modifiers.new('Facial loops', 'SUBSURF')
    smooth.levels = 1
    bpy.ops.object.modifier_apply(modifier=smooth.name)
    mesh = head.data
    landmarks = {g.name: max((v for v in mesh.vertices if any(w.group == g.index for w in v.groups)),
                              key=lambda v: g.weight(v.index)).index for g in head.vertex_groups}
    original = np.array([tuple(v.co) for v in mesh.vertices])*100
    shaped = finish_contours(original.copy())
    shell = {i for f in mesh.polygons if f.material_index != 1 for i in f.vertices}
    throat = [v.index for v in mesh.vertices if v.index not in shell]
    shaped[throat,2] = original[throat,2]  # Preserve the upward slope from the neck into the underside of the chin.
    for v,xyz in zip(mesh.vertices,shaped):
        v.co = xyz/100
    mesh.vertices[landmarks['scalp']].co.z = 1.76784
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z > 1.53001], context='VERTS')
    base_faces = len(bm.faces)

    def ordered(loop):
        return sorted(loop, key=lambda v: atan2(v.co.x if abs(v.co.x)>1e-7 else 0, -.0215-v.co.y) % (2*pi))

    neck = ordered(v for v in bm.verts if v.is_boundary)
    verts = [bm.verts.new(v.co) for v in mesh.vertices]
    skin = len(body.data.materials)
    body.data.materials.append(body.data.materials[0].copy())
    body.data.materials[skin].name = 'Head clay'
    for name in tones:
        body.data.materials.append(bpy.data.materials[name])
    for f in mesh.polygons:
        face = bm.faces.new([verts[i] for i in f.vertices])
        face.material_index, face.smooth = (0 if f.material_index == 1 else skin+max(0,f.material_index-1)), True
    top = ordered(v for v in verts if v.is_boundary)
    assert (len(neck),len(top)) == (32,48)
    for i in range(8):
        lo = [neck[(4*i+j)%32] for j in range(5)]
        hi = [top[(6*i+j)%48] for j in range(7)]
        for quad in ((lo[0],lo[1],hi[1],hi[0]), (lo[1],lo[2],hi[2],hi[1]), (lo[2],hi[4],hi[3],hi[2]),
                     (lo[2],lo[3],hi[5],hi[4]), (lo[3],lo[4],hi[6],hi[5])):
            bm.faces.new(quad).smooth = True
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    bm.verts.index_update()
    tagged = {name: verts[i].index for name,i in landmarks.items()}
    tree = kdtree.KDTree(len(bm.verts))
    for v in bm.verts:
        tree.insert(v.co,v.index)
    tree.balance()
    bvh = BVHTree.FromBMesh(bm)
    bm.faces.ensure_lookup_table()
    overlaps = [(a,b) for a,b in bvh.overlap(bvh) if a<b and set(bm.faces[a].verts).isdisjoint(bm.faces[b].verts)]
    audit = {'head_quads': len(bm.faces)-base_faces, 'total_faces':len(bm.faces),
             'non_quads':sum(len(f.verts)!=4 for f in bm.faces),
             'non_manifold':sum(not e.is_manifold for e in bm.edges),
             'mirror_error_cm':100*max(tree.find((-v.co.x,v.co.y,v.co.z))[2] for v in bm.verts),
             'intersections':len(overlaps)}
    print('AUDIT',audit, flush=True)
    if overlaps or audit['non_quads'] or audit['non_manifold'] or audit['mirror_error_cm'] > .0001:
        raise ValueError(f'Facial cage audit failed. First overlaps in cm: '
                         f'{[tuple(bm.faces[a].calc_center_median()*100) for a,_ in overlaps[:5]]}')
    bm.to_mesh(body.data)
    bm.free()
    bpy.data.objects.remove(head, do_unlink=True)
    for name,i in tagged.items():
        body.vertex_groups.new(name=name).add([i],1,'REPLACE')
    coords = {name:list(body.data.vertices[i].co*100) for name,i in tagged.items()}
    eye = material('Eye guide',(.83,.84,.81))
    nodes, links = eye.node_tree.nodes, eye.node_tree.links
    axis, iris = nodes.new('ShaderNodeSeparateXYZ'), nodes.new('ShaderNodeValToRGB')
    links.new(nodes.new('ShaderNodeTexCoord').outputs['Generated'],axis.inputs[0])
    links.new(axis.outputs['Y'],iris.inputs[0])
    iris.color_ramp.elements[0].color = (.008,.016,.022,1)
    for pos,color in [(.013,(.008,.016,.022)),(.018,(.022,.13,.22)),(.05,(.05,.25,.40)),
                      (.06,(.017,.053,.080)),(.066,(.82,.85,.83))]:
        iris.color_ramp.elements.new(pos).color = (*color,1)
    links.new(iris.outputs[0],nodes['Principled BSDF'].inputs['Base Color'])
    for side in (-1,1):
        globe(side)
    body.name = 'AME • body and head'
    bpy.ops.object.select_all(action='DESELECT')
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    for area in bpy.context.screen.areas:
        if area.type == 'VIEW_3D':
            area.spaces.active.region_3d.view_location = (0,-.04,1.656)
            area.spaces.active.region_3d.view_distance = .45
            area.spaces.active.region_3d.view_rotation = Vector((.43,-.90,.04)).to_track_quat('Z','Y')
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT/'AME-head.blend'))
    # A neutral clay and lower fill reveal the relief in the close-ups.
    body.data.materials[skin].node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (.54,.43,.37,1)
    for name,color in tones.items():
        bpy.data.materials[name].node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (*color,1)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = .73
    scene.objects['Clay key'].data.angle = .72
    # Isolate the facial surface for the head-only render masks.
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.material_index < skin], context='FACES')
    bm.to_mesh(body.data)
    bm.free()
    scales = {}
    for view,plate_name in [('bald-head','HEAD bald-head'),('front','REF front'),('side','REF side')]:
        plate,cam = scene.objects[plate_name], scene.objects['Check '+('side' if view=='side' else 'front')]
        axis = int(view=='side')
        cam.location[axis],cam.location.z = plate.location[axis],plate.location.z
        cam.data.ortho_scale = plate.empty_display_size
        scene.camera = cam
        scene.render.resolution_x,scene.render.resolution_y = plate.data.size
        scales[view] = [100*plate.empty_display_size/max(plate.data.size),100*plate.location[axis],100*plate.location.z]
        scene.cycles.samples = 8
        scene.render.filepath = str(OUT/f'{view}-clay.png')
        bpy.ops.render.render(write_still=True)
    (OUT/'geometry.json').write_text(json.dumps({'audit':audit,'landmarks_cm':coords,'plates':scales},indent=2)+'\n')


if __name__ == '__main__':
    build()
