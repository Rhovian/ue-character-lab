"""Audit the saved AME head: topology, symmetry, globe clearance, preserved body faces and facial form (Blender 5.3)."""
import json
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import kdtree
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'runs/head-model'
NECK_CM = 153.001
# Heights sampled for the lower-face taper and for the midsagittal profile, in centimetres.
WIDTH_CM = [154.2, 155.0, 156.0, 157.0, 158.3, 160.0, 162.0, 164.0, 166.0, 168.0, 171.0]
PROFILE_CM = [155.0, 156.5, 158.0, 158.6, 159.3, 160.0, 160.8, 162.0, 163.5, 165.3, 167.0, 169.5, 171.5]


def connected(bm):
    seen, stack = set(), [next(iter(bm.verts))]
    while stack:
        vertex = stack.pop()
        if vertex not in seen:
            seen.add(vertex)
            stack.extend(edge.other_vert(vertex) for edge in vertex.link_edges)
    return len(seen)


def form(bm):
    """Lower-face half-widths and the most anterior midsagittal depth at each sampled height."""
    points = [(100 * v.co.x, 100 * v.co.y, 100 * v.co.z) for v in bm.verts]
    widths = {f'{z:.1f}': round(max((abs(p[0]) for p in points if abs(p[2] - z) <= .40), default=0.), 3)
              for z in WIDTH_CM}
    profile = {f'{z:.1f}': round(min((p[1] for p in points if abs(p[0]) <= .40 and abs(p[2] - z) <= .80), default=0.), 3)
               for z in PROFILE_CM}
    return {'half_width_cm': widths, 'midsagittal_front_cm': profile}


def clearance(scene, solid, bm):
    """Closest approach and contact count between each eye guide and the socket it sits in."""
    report = {}
    for obj in [o for o in scene.objects if o.name.startswith('Eye •')]:
        globe = bmesh.new()
        globe.from_mesh(obj.data)
        globe.transform(obj.matrix_world)
        gaps = [solid.find_nearest(v.co)[3] for v in globe.verts]
        report[obj.name] = {'quads': sum(len(f.verts) == 4 for f in globe.faces), 'faces': len(globe.faces),
                            'min_gap_cm': round(100 * min(gaps), 4),
                            'contacts': len(solid.overlap(BVHTree.FromBMesh(globe)))}
        globe.free()
    assert all(r['contacts'] == 0 and r['quads'] == r['faces'] for r in report.values()), report
    bm.verts.ensure_lookup_table()
    return report


def preserved():
    """Coordinate-level comparison of every accepted body face at or below the neck ring."""
    with bpy.data.libraries.load(str(OUT.parent / 'body-blockout/AME-body.blend')) as (_, target):
        target.objects = ['AME • body | placeholder head']

    def below(mesh):
        return {tuple(sorted(tuple(mesh.vertices[i].co) for i in face.vertices)) for face in mesh.polygons
                if all(mesh.vertices[i].co.z <= NECK_CM / 100 for i in face.vertices)}

    return below(target.objects[0].data), below(bpy.context.scene.objects['AME • body and head'].data)


def audit():
    bpy.ops.wm.open_mainfile(filepath=str(OUT / 'AME-head.blend'))
    scene = bpy.context.scene
    body = scene.objects['AME • body and head']
    bm = bmesh.new()
    bm.from_mesh(body.data)
    bm.faces.ensure_lookup_table()
    solid = BVHTree.FromBMesh(bm)
    tree = kdtree.KDTree(len(bm.verts))
    for vertex in bm.verts:
        tree.insert(vertex.co, vertex.index)
    tree.balance()
    base, joined = preserved()
    record = {
        'faces': len(bm.faces), 'vertices': len(bm.verts), 'connected_vertices': connected(bm),
        'non_quads': sum(len(f.verts) != 4 for f in bm.faces),
        'non_manifold': sum(not e.is_manifold for e in bm.edges),
        'degenerate': sum(f.calc_area() < 1e-12 for f in bm.faces),
        'self_intersections': sum(a < b and set(bm.faces[a].verts).isdisjoint(bm.faces[b].verts)
                                  for a, b in solid.overlap(solid)),
        'mirror_error_cm': 100 * max(tree.find((-v.co.x, v.co.y, v.co.z))[2] for v in bm.verts),
        'body_faces_preserved': len(base & joined), 'body_faces_expected': len(base),
        'eyes': clearance(scene, solid, bm), **form(bm),
    }
    (OUT / 'audit.json').write_text(json.dumps(record, indent=2) + '\n')
    print('AUDIT', {k: v for k, v in record.items() if not isinstance(v, dict)}, flush=True)
    print('GLOBES', {k: v['min_gap_cm'] for k, v in record['eyes'].items()}, flush=True)
    print('WIDTHS', record['half_width_cm'], flush=True)
    print('PROFILE', record['midsagittal_front_cm'], flush=True)
    bad = [k for k in ('non_quads', 'non_manifold', 'degenerate', 'self_intersections') if record[k]]
    assert not bad, bad
    assert record['connected_vertices'] == record['vertices']
    assert record['body_faces_preserved'] == record['body_faces_expected']
    assert record['mirror_error_cm'] < 1e-3, record['mirror_error_cm']
    bm.free()


if __name__ == '__main__':
    sys.exit(audit())
