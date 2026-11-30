"""Measure deformation: finger flexion, and the shoulder with the arms at the sides.

Blender 5.3 background only; CPU, no Unreal. Reads a rigged blend, poses the left hand's finger
joints about each bone's own local +Z - the convention the lead verified as flexion, and the one
the hand sheet uses - and reports, per flexion angle:

* ``width_ratio`` - the proximal phalanx's cross-section width when flexed, over its width at
  rest. Linear blend skinning pinches where two bones' transforms are averaged, so a segment that
  loses width is the measurable form of "thins out from the knuckle to the first crease".
* ``penetration`` - how far each finger's vertices push inside the neighbour beside it, signed
  against that neighbour's own surface patch.

Vertex ownership is taken geometrically from the rest pose, once, so the same vertices are
measured before and after a weighting change.

Shoulder measures, with the arms brought down to an idle-like angle about each upper arm's own
local +Y (verified as adduction: +30 deg takes the hand from 42.7 cm out to 20.2):

* ``armpit_gap_cm`` - the widest band of background between arm and torso in a front silhouette.
  This is the gap the operator sees, measured the same way the eye sees it, by rasterising the
  posed mesh rather than by sampling vertices, which are too sparse here to resolve it.
* ``shoulder_rise_cm`` - how far the top of a fixed shoulder-cap vertex set lifts from rest. A
  shoulder that climbs when the arm comes down is the hunched, bulky read.

    Blender --background --python-exit-code 1 --python scripts/rig_deformcheck.py -- \
        --blend runs/base-rig/AME-rigged.blend --out runs/base-rig/deform-check.json
"""
import itertools
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Quaternion, Vector
from mathutils.bvhtree import BVHTree

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import rig_fit as rf
from scripts import rig_uepose as up
from scripts.mpfb_objective import silhouette

CURLED = ('index', 'middle', 'ring', 'pinky')
FINGERS = (*CURLED, 'thumb')
# Adjacent pairs that can collide. thumb-index is here because with thumb_01 untouched, as the
# lead's test has it, the thumb folds straight into the index rather than wrapping over it.
NEIGHBOURS = (('index', 'middle'), ('middle', 'ring'), ('ring', 'pinky'), ('thumb', 'index'))
ANGLES = (0, 45, 85)


def chain_of(armature, finger, label='l'):
    stems = [f'{finger}_metacarpal_{label}', f'{finger}_01_{label}',
             f'{finger}_02_{label}', f'{finger}_03_{label}']
    if finger == 'thumb':
        stems = [f'hand_{label}', *stems[1:]]
    return [s for s in stems if s in armature.data.bones]


def rest_points(obj):
    flat = np.empty(len(obj.data.vertices) * 3)
    obj.data.vertices.foreach_get('co', flat)
    matrix = np.array(obj.matrix_world)
    return (flat.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]) * 100


def evaluated(obj):
    """Posed vertex positions in centimetres and their normals, from one evaluated copy.

    Both come from the same call: each to_mesh() invalidates the previous temporary mesh.
    """
    mesh = obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    flat = np.empty(len(mesh.vertices) * 3)
    mesh.vertices.foreach_get('co', flat)
    normals = np.empty(len(mesh.vertices) * 3)
    mesh.vertices.foreach_get('normal', normals)
    matrix = np.array(obj.matrix_world)
    points = (flat.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]) * 100
    return points, normals.reshape(-1, 3) @ matrix[:3, :3].T


def ownership(armature, body):
    """Which finger each vertex belongs to, decided once on the rest pose by nearest polyline."""
    points = rest_points(body)
    chains, order = [], []
    for finger in FINGERS:
        stems = chain_of(armature, finger)
        heads = [np.array(armature.matrix_world @ armature.data.bones[s].head_local) * 100
                 for s in stems]
        chains.append([*heads, heads[-1] + (heads[-1] - heads[-2])])
        order.append(finger)
    owner, distance = rf.nearest_chain(points, chains)
    owned, knuckle_arc = {}, np.zeros(len(points))
    for index, finger in enumerate(order):
        mine = np.flatnonzero((owner == index) & (distance < 1.6))
        owned[finger] = mine
        chain = chains[index]
        arc, _ = rf.chain_arc(points, chain)
        knots = np.cumsum([0.0, *[float(np.linalg.norm(end - start))
                                  for start, end in itertools.pairwise(chain)]])
        knuckle_arc[owner == index] = (arc - knots[1])[owner == index]
    return owned, points, knuckle_arc


def flex(armature, degrees):
    """Rotate every finger joint about its own local +Z, as the lead's test did."""
    for bone in armature.pose.bones:
        bone.rotation_mode = 'QUATERNION'
        bone.rotation_quaternion = Quaternion()
    for finger in CURLED:
        for joint in ('01', '02', '03'):
            name = f'{finger}_{joint}_l'
            if name in armature.pose.bones:
                armature.pose.bones[name].rotation_quaternion = Quaternion(
                    (0.0, 0.0, 1.0), math.radians(degrees))
    for joint in ('02', '03'):
        name = f'thumb_{joint}_l'
        if name in armature.pose.bones:
            armature.pose.bones[name].rotation_quaternion = Quaternion(
                (0.0, 0.0, 1.0), math.radians(degrees / 2))
    bpy.context.view_layer.update()


def ring_members(points, members, start, end):
    """The vertices forming the mid-segment cross-section, chosen once on the rest pose.

    Fixed membership is the whole point: measuring a slab around the *posed* axis instead sweeps
    neighbouring segments into the slab as the finger closes, which reports a segment getting
    wider the more it is flexed.
    """
    axis = end - start
    length = max(float(np.linalg.norm(axis)), 1e-9)
    axis = axis / length
    offsets = points[members] - (start + end) / 2
    return members[np.abs(offsets @ axis) < length * .22]


def ring_width(points, ring):
    """Mean diameter of a fixed vertex ring: twice the mean distance from its own centroid.

    Pose-invariant, so a drop between rest and flexed is the skinning pinching the segment and
    nothing else.
    """
    if len(ring) < 4:
        return float('nan')
    chosen = points[ring]
    return float(np.linalg.norm(chosen - chosen.mean(axis=0), axis=1).mean() * 2)


def surface_gap(points, mine, theirs):
    """Closest approach between two fingers' surfaces, in centimetres."""
    if not len(mine) or not len(theirs):
        return float('nan')
    gaps = np.linalg.norm(points[mine][:, None, :] - points[theirs][None, :, :], axis=2)
    return float(gaps.min())


def buried(points, normals, candidates, bvh, step=.04):
    """Vertices that have crossed into other material, by parity just inside their own surface.

    A point nudged inside its own surface normally sits in solid flesh and a ray leaves through
    an odd number of faces. Where two fingers interpenetrate it is inside both of them, the count
    becomes even, and the vertex is flagged. This finds real surface crossings; a nearest-point
    normal test against an open tube patch cannot, because an open patch has no inside.
    """
    axes = ((1., 0., 0.), (-1., 0., 0.), (0., 1., 0.), (0., -1., 0.), (0., 0., 1.), (0., 0., -1.))
    flagged = []
    for index in candidates:
        probe = Vector(points[index] - normals[index] * step)
        odd = 0
        for axis in axes:
            direction = Vector(axis)
            origin, crossings = probe + direction * 1e-4, 0
            while True:
                hit = bvh.ray_cast(origin, direction)
                if hit[0] is None:
                    break
                crossings += 1
                origin = hit[0] + direction * 1e-4
            odd += crossings % 2
        if odd < 4:
            flagged.append(index)
    return flagged


def quinn_rig():
    """Quinn, fresh from his FBX. He is the shipped UE standard the tolerances are set from."""
    bpy.ops.wm.read_homefile(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=str(ROOT / 'runs/base-rig/ue/SKM_Quinn_Simple.fbx'),
                             automatic_bone_orientation=False, ignore_leaf_bones=False)
    return (next(o for o in bpy.data.objects if o.type == 'ARMATURE'),
            next(o for o in bpy.data.objects if o.type == 'MESH'))


def quinn_idle(bones, blend_path):
    """Quinn's own bands under the same in-game pose, replayed onto his rig as local deltas.

    His mesh is skinned to the twist bones rather than to thigh_l and upperarm_l, and his ref
    skeleton is his own, so only the pose deltas transfer - which is all the comparison needs.
    """
    bpy.ops.wm.open_mainfile(filepath=str(blend_path))
    basis = up.apply(bpy.data.objects['root'], bones)
    armature, body = quinn_rig()
    up.clear(armature)
    rest, _ = evaluated(body)
    joints = {b.name: np.array(armature.matrix_world @ b.head_local) * 100
              for b in armature.data.bones}
    shoulder_z = joints['clavicle_l'][2]
    trunk = trunk_mask(rest, joints, reach=30.0)
    up.put(armature, basis)
    posed, _ = evaluated(body)
    body_band = trunk & (rest[:, 2] > shoulder_z - 39) & (rest[:, 2] <= shoulder_z)
    rotation, posed_centre, rest_centre = rf.rigid_fit(posed[body_band], rest[body_band])
    settled = (posed - posed_centre) @ rotation + rest_centre
    out = {'shoulder_shape': shoulder_shape(rest, settled, joints)}
    for name, low, high in IDLE_BANDS:
        band = trunk & (rest[:, 2] > shoulder_z + low) & (rest[:, 2] <= shoulder_z + high)
        if band.sum() >= 8:
            out[name] = band_change(rest[band], posed[band])
    return out


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    blend = Path(options[options.index('--blend') + 1]) if '--blend' in options else \
        ROOT / 'runs/base-rig/AME-rigged.blend'
    if '--quinn' in options:
        armature, body = quinn_rig()
        print('QUINN TORSO', json.dumps(torso_report(armature, body)), flush=True)
        if IDLE_POSE.exists():
            bones, _ = up.load(IDLE_POSE)
            print('QUINN IDLE', json.dumps(quinn_idle(bones, blend)), flush=True)
        return
    out = Path(options[options.index('--out') + 1]) if '--out' in options else \
        ROOT / 'runs/base-rig/hand-check.json'
    bpy.ops.wm.open_mainfile(filepath=str(blend.resolve()))
    armature = bpy.data.objects['root']
    body = bpy.data.objects['Body']
    bpy.context.view_layer.objects.active = armature
    owners, rest_geom, before_knuckle = ownership(armature, body)
    faces = [tuple(polygon.vertices) for polygon in body.data.polygons]
    flex(armature, 0)
    rest, _ = evaluated(body)
    joints = {name: np.array(armature.matrix_world @ armature.pose.bones[name].head) * 100
              for name in (f'{f}_{j}_l' for f in FINGERS for j in ('01', '02'))}
    rings = {finger: ring_members(rest, owners[finger], joints[f'{finger}_01_l'],
                                  joints[f'{finger}_02_l']) for finger in FINGERS}
    rest_width = {finger: ring_width(rest, rings[finger]) for finger in FINGERS}
    # The palm: hand vertices owned by no finger. Only finger bones move in this test, so a
    # correctly weighted palm cannot move at all. Any displacement is the palm being dragged.
    # The palm proper: everything on the hand that is proximal to the knuckles. Only finger
    # bones move in this test, so a correctly weighted palm cannot move at all; any displacement
    # is the palm being dragged in with the fist.
    wrist = np.array(armature.matrix_world @ armature.data.bones['hand_l'].head) * 100
    palm = np.flatnonzero((before_knuckle < -0.35) &
                          (np.linalg.norm(rest_geom - wrist, axis=1) < 9.0))
    report = {}
    for degrees in ANGLES:
        flex(armature, degrees)
        points, normals = evaluated(body)
        bvh = BVHTree.FromPolygons([Vector(p) for p in points], [list(f) for f in faces])
        entry = {'ring_vertices': {f: len(rings[f]) for f in FINGERS},
                 'width_cm': {}, 'width_ratio': {}, 'gap_cm': {}, 'buried_vertices': {}}
        for finger in FINGERS:
            width = ring_width(points, rings[finger])
            entry['width_cm'][finger] = round(width, 4)
            entry['width_ratio'][finger] = round(width / rest_width[finger], 4)
        inside = buried(points, normals, np.concatenate([owners[f] for f in FINGERS]), bvh)
        for first, second in NEIGHBOURS:
            entry['gap_cm'][f'{first}-{second}'] = round(surface_gap(points, owners[first],
                                                                     owners[second]), 4)
        # Attribute each buried vertex to whatever it is buried in: a named finger, or the palm.
        # Counting it against a pair of fingers instead double-counts, and hides that most of the
        # burial at a tight fist is the fingers pressing into the palm rather than each other.
        belongs = {}
        for finger in FINGERS:
            for index in owners[finger]:
                belongs[int(index)] = finger
        tally = {}
        for index in inside:
            mine = belongs[index]
            others = np.array([i for i in belongs if belongs[i] != mine])
            gaps = np.linalg.norm(points[others] - points[index], axis=1)
            nearest_finger, nearest_gap = belongs[int(others[int(np.argmin(gaps))])], gaps.min()
            palm_gap = (np.linalg.norm(points[palm] - points[index], axis=1).min()
                        if len(palm) else np.inf)
            key = nearest_finger if nearest_gap <= palm_gap else 'palm'
            tally[f'{mine}->{key}'] = tally.get(f'{mine}->{key}', 0) + 1
        entry['buried_vertices'] = dict(sorted(tally.items()))
        entry['buried_in_palm'] = sum(n for k, n in tally.items() if k.endswith('->palm'))
        entry['buried_total'] = len(inside)
        entry['finger_vertices'] = int(sum(len(owners[f]) for f in FINGERS))
        entry['buried_percent'] = round(100 * len(inside) / entry['finger_vertices'], 2)
        shift = np.linalg.norm(points[palm] - rest[palm], axis=1) if len(palm) else np.zeros(1)
        entry['palm_shift_cm'] = {'vertices': len(palm), 'max': round(float(shift.max()), 4),
                                  'mean': round(float(shift.mean()), 4)}
        report[str(degrees)] = entry
        print(f'FLEX {degrees:3d}  width ratio {entry["width_ratio"]}', flush=True)
        print(f'          gap {entry["gap_cm"]}  buried {entry["buried_total"]}  '
              f'({entry["buried_percent"]}%)  palm shift max '
              f'{entry["palm_shift_cm"]["max"]}', flush=True)
    if IDLE_POSE.exists():
        bones, source = up.load(IDLE_POSE)
        reference = (Path(options[options.index('--pose-from') + 1])
                     if '--pose-from' in options else None)
        basis = pose_basis(reference, bones) if reference else None
        if reference:
            bpy.ops.wm.open_mainfile(filepath=str(blend.resolve()))
            armature, body = bpy.data.objects['root'], bpy.data.objects['Body']
        report['idle'], _ = idle_report(armature, body, bones, basis)
        report['idle']['source'] = source
        idle = report['idle']
        print('IDLE', source, '| pose transfer', idle['pose']['head_error_cm'], 'cm |',
              'passes', idle['passes'], '|', '; '.join(idle['failures']) or 'no failures',
              flush=True)
        for name, entry in idle['bands'].items():
            print(f'  {name:10s} girth {entry["girth_change_pct"]:+6.2f}%  '
                  f'width {entry["width_change_pct"]:+6.2f}%  depth {entry["depth_change_pct"]:+6.2f}%'
                  f'  shape rms {entry["rms_cm"]:.2f} max {entry["max_cm"]:.2f} cm', flush=True)
        print('  continuity: body mean', idle['continuity']['body_mean'], '|',
              ' '.join(f'{k} {v["max"]}/{v["max_cm"]}cm'
                       for k, v in idle['continuity']['regions'].items()),
              '| tolerance', idle['continuity']['tolerance'], flush=True)
        for side, entry in idle['shoulder_shape'].items():
            print(f'  shoulder {side} shape rms {entry["rms_cm"]:.2f} max {entry["max_cm"]:.2f} cm'
                  f' | slope rest {entry["slope_rest_cm"]} posed {entry["slope_posed_cm"]}',
                  flush=True)
        print(f'  shoulder span {idle["shoulder_span"]["change_pct"]:+.2f}% | trunk rigid rms '
              f'{idle["trunk_rigid_rms_cm"]} cm | armpit gap posed '
              f'{json.dumps(idle["armpit_gap_posed_cm"])}', flush=True)
    report['torso'] = torso_report(armature, body)
    print('TORSO', 'worst band delta', report['torso']['worst_delta_cm'], 'cm',
          '| bust/waist', json.dumps(report['torso']['bust_over_waist']),
          '| passes', report['torso']['passes'], flush=True)
    for name, entry in report['torso']['bands'].items():
        print(f'  {name:10s} l {entry["l"]["rest_cm"]:6.2f} -> {entry["l"]["posed_cm"]:6.2f}'
              f'  r {entry["r"]["rest_cm"]:6.2f} -> {entry["r"]["posed_cm"]:6.2f}', flush=True)
    report['shoulder'] = shoulder_report(armature, body)
    print('SHOULDER', json.dumps(report['shoulder']['posed']['armpit_gap_cm']),
          'rise', json.dumps(report['shoulder']['shoulder_rise_cm']),
          'cap spread', json.dumps(report['shoulder']['cap_spread_ratio']), flush=True)
    out.write_text(json.dumps({'blend': blend.name, 'convention':
                               'each finger joint rotated about its own local +Z; thumb_02/03 half',
                               'angles': list(ANGLES), 'results': report}, indent=2) + '\n')
    print('HANDCHECK', out, flush=True)



ARMS_DOWN_DEG = 38.0
PIXELS_PER_CM = 4.0


def adduct(armature, degrees):
    """Bring both arms to the sides about each upper arm's own local +Y."""
    for bone in armature.pose.bones:
        bone.rotation_mode = 'QUATERNION'
        bone.rotation_quaternion = Quaternion()
    for side in ('l', 'r'):
        armature.pose.bones[f'upperarm_{side}'].rotation_quaternion = Quaternion(
            (0.0, 1.0, 0.0), math.radians(degrees))
    bpy.context.view_layer.update()


def front_mask(points, faces, bounds):
    """Front orthographic silhouette of the posed mesh, by non-zero winding fill."""
    low, high = bounds
    columns = int((high[0] - low[0]) * PIXELS_PER_CM)
    rows = int((high[2] - low[2]) * PIXELS_PER_CM)
    u = (points[:, 0] - low[0]) * PIXELS_PER_CM
    v = (high[2] - points[:, 2]) * PIXELS_PER_CM
    triangles = []
    for face in faces:
        for corner in range(1, len(face) - 1):
            triangles.append((face[0], face[corner], face[corner + 1]))
    return silhouette(u, v, np.array(triangles, np.int64), (rows, columns)), low, high


def armpit_gap(mask, low, high, shoulder_z, side):
    """Widest run of background between torso and arm, over the band below the shoulder."""
    rows = mask.shape[0]
    midline = int((0.0 - low[0]) * PIXELS_PER_CM)
    top = int((high[2] - shoulder_z) * PIXELS_PER_CM)
    bottom = int((high[2] - (shoulder_z - 22.0)) * PIXELS_PER_CM)
    widest, at_height = 0.0, None
    for row in range(max(top, 0), min(bottom, rows)):
        line = mask[row, midline:] if side == 'l' else mask[row, :midline][::-1]
        filled = np.flatnonzero(line)
        if len(filled) < 2:
            continue
        # Background runs that lie between filled pixels, i.e. enclosed by torso and arm.
        holes, run = [], 0
        for column in range(filled[0], filled[-1] + 1):
            if line[column]:
                if run:
                    holes.append(run)
                run = 0
            else:
                run += 1
        if holes and max(holes) / PIXELS_PER_CM > widest:
            widest = max(holes) / PIXELS_PER_CM
            at_height = round(high[2] - row / PIXELS_PER_CM, 2)
    return round(widest, 3), at_height


def shoulder_cap(points, shoulder, side, radius=5.5):
    """Vertices on the shoulder cap, fixed at rest: within reach of the joint and above it."""
    offsets = points - shoulder
    return np.flatnonzero((np.linalg.norm(offsets, axis=1) < radius) &
                          (offsets[:, 2] > -1.0) & (side * points[:, 0] > 0))


def shoulder_report(armature, body, degrees=ARMS_DOWN_DEG):
    adduct(armature, 0.0)
    rest, _ = evaluated(body)
    joints = {name: np.array(armature.matrix_world @ armature.data.bones[name].head_local) * 100
              for name in ('upperarm_l', 'upperarm_r')}
    caps = {side: shoulder_cap(rest, joints[f'upperarm_{side}'], 1.0 if side == 'l' else -1.0)
            for side in ('l', 'r')}
    faces = [tuple(polygon.vertices) for polygon in body.data.polygons]
    out = {'degrees': degrees, 'rest': {}, 'posed': {}}
    for tag, angle in (('rest', 0.0), ('posed', degrees)):
        adduct(armature, angle)
        points, _ = evaluated(body)
        bounds = (points.min(axis=0) - 2.0, points.max(axis=0) + 2.0)
        mask, low, high = front_mask(points, faces, bounds)
        entry = {'armpit_gap_cm': {}, 'armpit_gap_at_z': {}, 'shoulder_top_z': {},
                 'cap_spread_cm': {}}
        for side in ('l', 'r'):
            widest, height = armpit_gap(mask, low, high, joints[f'upperarm_{side}'][2], side)
            entry['armpit_gap_cm'][side] = widest
            entry['armpit_gap_at_z'][side] = height
            entry['shoulder_top_z'][side] = round(float(points[caps[side]][:, 2].max()), 3)
            # How far the cap's own vertices sit from their joint. Bulk shows here rather than
            # in the cap's height: when the arm comes down the cap drops but balloons outward.
            posed_joint = np.array(armature.matrix_world @
                                   armature.pose.bones[f'upperarm_{side}'].head) * 100
            entry['cap_spread_cm'][side] = round(float(np.linalg.norm(
                points[caps[side]] - posed_joint, axis=1).mean()), 3)
        out[tag] = entry
    out['shoulder_rise_cm'] = {side: round(out['posed']['shoulder_top_z'][side] -
                                           out['rest']['shoulder_top_z'][side], 3)
                               for side in ('l', 'r')}
    out['cap_spread_ratio'] = {side: round(out['posed']['cap_spread_cm'][side] /
                                           out['rest']['cap_spread_cm'][side], 4)
                               for side in ('l', 'r')}
    adduct(armature, 0.0)
    return out


# Bands of the torso, as heights below the shoulder joint, so they follow the rig rather than
# one figure's absolute centimetres.
TORSO_BANDS = (('lat', -7.0, 0.0), ('bust', -15.0, -7.0), ('underbust', -23.0, -15.0),
               ('waist', -31.0, -23.0), ('hip', -39.0, -31.0))
# Calibrated on Quinn, who is the standard here: his own torso moves at most 0.71 cm under this
# same test, all of it in the lat band right beside the armpit. --quinn reruns that measurement.
TORSO_TOLERANCE_CM = 0.75


def torso_vertices(points, joints, clear=8.0, reach=22.0):
    """Torso-only vertices, fixed on the rest pose: clear of both arm axes and inboard of them.

    Picked geometrically rather than by weight, so the same vertices are measured before and
    after a weighting change.
    """
    keep = np.abs(points[:, 0]) < reach
    for side in ('l', 'r'):
        shoulder, elbow = joints[f'upperarm_{side}'], joints[f'lowerarm_{side}']
        keep &= rf.segment_distance(points, shoulder, elbow) > clear
    return keep


def torso_report(armature, body, degrees=ARMS_DOWN_DEG):
    """Torso width per band with the arms at rest and with them down. They should barely move.

    "The waist to bust ratio is gone completely, she has no lats": with the arms down the side
    ribcage folded in, so the band widths are what tells whether the bind silhouette survives.
    """
    adduct(armature, 0.0)
    joints = {name: np.array(armature.matrix_world @ armature.data.bones[name].head_local) * 100
              for name in ('upperarm_l', 'upperarm_r', 'lowerarm_l', 'lowerarm_r',
                           'clavicle_l')}
    # Anchored on the clavicle root for the same reason the in-game bands are: a band that
    # slides when the operator moves a pivot is not measuring the same flesh twice.
    shoulder_z = float(joints['clavicle_l'][2])
    rest, _ = evaluated(body)
    torso = torso_vertices(rest, joints)
    adduct(armature, degrees)
    posed, _ = evaluated(body)
    adduct(armature, 0.0)
    bands, worst = {}, 0.0
    for name, low, high in TORSO_BANDS:
        in_band = torso & (rest[:, 2] > shoulder_z + low) & (rest[:, 2] <= shoulder_z + high)
        if not in_band.any():
            continue
        shift = np.linalg.norm(posed[in_band] - rest[in_band], axis=1)
        # Band width is the outermost vertex only; the mean shift catches a band that keeps its
        # width while its surface slides, which a silhouette measure cannot see.
        entry = {'z_cm': [round(shoulder_z + low, 1), round(shoulder_z + high, 1)],
                 'vertices': int(in_band.sum()), 'moved_cm': {
                     'mean': round(float(shift.mean()), 3), 'max': round(float(shift.max()), 3)}}
        for side, sign in (('l', 1.0), ('r', -1.0)):
            mine = in_band & (sign * rest[:, 0] > 0)
            at_rest = float((sign * rest[mine][:, 0]).max())
            at_pose = float((sign * posed[mine][:, 0]).max())
            entry[side] = {'rest_cm': round(at_rest, 2), 'posed_cm': round(at_pose, 2),
                           'delta_cm': round(at_pose - at_rest, 2)}
            worst = max(worst, abs(at_pose - at_rest))
        worst = max(worst, float(shift.max()))
        bands[name] = entry
    ratios = {}
    for tag, key in (('rest', 'rest_cm'), ('posed', 'posed_cm')):
        bust = sum(bands['bust'][side][key] for side in ('l', 'r'))
        waist = sum(bands['waist'][side][key] for side in ('l', 'r'))
        ratios[tag] = round(bust / waist, 4)
    return {'degrees': degrees, 'bands': bands, 'bust_over_waist': ratios,
            'bust_over_waist_change': round(ratios['posed'] - ratios['rest'], 4),
            'worst_delta_cm': round(worst, 3), 'tolerance_cm': TORSO_TOLERANCE_CM,
            'passes': bool(worst <= TORSO_TOLERANCE_CM)}



IDLE_POSE = ROOT / 'runs/base-rig/ue/gasp-idle-pose.json'
# Bands as heights relative to the clavicle root, so they follow the rig rather than one
# figure's centimetres, and stay put when a joint the operator owns is moved: anchoring them to
# the shoulder joint made every band slide 3.1 cm the day its pivot was lowered. The shoulder
# band is above the clavicle: it is the cap and the trapezius.
IDLE_BANDS = (('shoulder', 0., 6.), ('lat', -7., 0.), ('bust', -15., -7.),
              ('underbust', -23., -15.), ('waist', -31., -23.), ('hip', -39., -31.))
# What counts as "the same proportions she has in Blender", in per cent and in centimetres: a
# band passes on whichever is the more generous, because a per cent penalises a small figure for
# the same millimetres. Quinn, the shipped UE standard, scores 1.5% girth and 3.7% extent on his
# worst band under this same pose; the extent allowance is looser than his because an extent on
# a 5,249-vertex mesh is one vertex's motion, where his 60,000 always have a vertex at the edge.
GIRTH_TOLERANCE = (2.0, 0.3)
EXTENT_TOLERANCE = (5.0, 1.2)
SPAN_TOLERANCE = 2.0


def trunk_mask(points, joints, reach=26.0, clear=8.0):
    """Vertices of the trunk itself, fixed on the rest pose: inboard, and off both arm axes."""
    keep = np.abs(points[:, 0]) < reach
    for side in ('l', 'r'):
        keep &= rf.segment_distance(points, joints[f'upperarm_{side}'],
                                    joints[f'lowerarm_{side}']) > clear
    return keep


def band_change(rest, posed):
    """Width and depth change of one band once its own rigid motion is taken out, and the gap.

    Width is across her, depth front to back, both in the band's rest frame carried onto the
    pose, so a band that merely tilts or twists reads as unchanged and only a band that is
    actually squeezed reads as changed.
    """
    rotation, rest_centre, posed_centre = rf.rigid_fit(rest, posed)
    local_rest = rest - rest_centre
    local_posed = (posed - posed_centre) @ rotation.T
    residual = np.linalg.norm(local_rest @ rotation - (posed - posed_centre), axis=1)
    # Girth: each vertex's own distance from the band's axis, averaged. Unlike an extent it does
    # not depend on which vertex happens to sit at the edge, which matters on a mesh this coarse.
    radius_rest = np.linalg.norm(local_rest[:, :2], axis=1).mean()
    radius_posed = np.linalg.norm(local_posed[:, :2], axis=1).mean()
    out = {'vertices': len(rest), 'rms_cm': round(float(np.sqrt((residual ** 2).mean())), 3),
           'max_cm': round(float(residual.max()), 3),
           'girth_rest_cm': round(float(radius_rest), 2),
           'girth_posed_cm': round(float(radius_posed), 2),
           'girth_change_pct': round(100 * (radius_posed / radius_rest - 1), 2)}
    for axis, name in ((0, 'width'), (1, 'depth')):
        was, now = float(np.ptp(local_rest[:, axis])), float(np.ptp(local_posed[:, axis]))
        out[f'{name}_rest_cm'] = round(was, 2)
        out[f'{name}_posed_cm'] = round(now, 2)
        out[f'{name}_change_pct'] = round(100 * (now / was - 1), 2)
    return out


def pose_basis(blend_path, bones):
    """The in-game pose as local deltas, read off the rig the pose was dumped from.

    The dump is of SKM_AME in its own component space, so putting it on a rig whose rest pose
    is the same thing it was dumped against is exact. A base bound in its own pose has a
    different rest - this one is 8 degrees off Quinn's arm angle - and applying the dump
    absolutely would charge it for a difference the retargeter's own retarget pose absorbs.
    Replaying the local deltas is what the retargeter actually does.
    """
    bpy.ops.wm.open_mainfile(filepath=str(blend_path))
    return up.apply(bpy.data.objects['root'], bones)


def idle_report(armature, body, bones, basis=None):
    """Her proportions under the exact in-game pose, against the same proportions at rest."""
    up.clear(armature)
    rest, _ = evaluated(body)
    joints = {b.name: np.array(armature.matrix_world @ b.head_local) * 100
              for b in armature.data.bones}
    shoulder_z = joints['clavicle_l'][2]
    trunk = trunk_mask(rest, joints)
    caps = {side: shoulder_cap(rest, joints[f'upperarm_{side}'], 1.0 if side == 'l' else -1.0)
            for side in ('l', 'r')}
    if basis is None:
        applied = up.apply(armature, bones)
        checked = up.verify(armature, bones)
    else:
        up.put(armature, basis)
        applied = basis
        checked = {'replayed_as_local_deltas': len(basis), 'head_error_cm': 0.0,
                   'bones': len(basis)}
    posed, _ = evaluated(body)
    up.clear(armature)
    body_band = trunk & (rest[:, 2] > shoulder_z - 39) & (rest[:, 2] <= shoulder_z)
    rotation, posed_centre, rest_centre = rf.rigid_fit(posed[body_band], rest[body_band])
    gap = np.linalg.norm((posed[body_band] - posed_centre) @ rotation + rest_centre
                         - rest[body_band], axis=1)
    # Everything measured on the pose carried back onto the rest body, so the idle's lean, sway
    # and yaw - which change no proportion - do not show up as width.
    settled = (posed - posed_centre) @ rotation + rest_centre
    report = {'pose': checked, 'trunk_rigid_rms_cm': round(float(np.sqrt((gap ** 2).mean())), 3),
              'bands': {}, 'worst_girth_pct': 0.0, 'worst_extent_pct': 0.0, 'failures': [],
              'tolerance': {'girth_pct_or_cm': GIRTH_TOLERANCE, 'extent_pct_or_cm':
                            EXTENT_TOLERANCE, 'shoulder_span_pct': SPAN_TOLERANCE}}
    for name, low, high in IDLE_BANDS:
        band = trunk & (rest[:, 2] > shoulder_z + low) & (rest[:, 2] <= shoulder_z + high)
        if band.sum() < 8:
            continue
        entry = band_change(rest[band], posed[band])
        report['bands'][name] = entry
        for measure, limit in (('girth', GIRTH_TOLERANCE), ('width', EXTENT_TOLERANCE),
                               ('depth', EXTENT_TOLERANCE)):
            change = entry[f'{measure}_change_pct']
            moved = abs(entry[f'{measure}_posed_cm'] - entry[f'{measure}_rest_cm'])
            key = 'worst_girth_pct' if measure == 'girth' else 'worst_extent_pct'
            report[key] = round(max(report[key], abs(change)), 2)
            if abs(change) > limit[0] and moved > limit[1]:
                report['failures'].append(f'{name} {measure} {change:+.2f}% ({moved:.2f} cm)')
    # settled, not posed: the deltoid station is measured against the clavicle root,
    # so the body's own travel has to come out first.
    neighbours = [[] for _ in range(len(rest))]
    for edge in body.data.edges:
        first, second = edge.vertices
        neighbours[first].append(second)
        neighbours[second].append(first)
    report['continuity'] = continuity(rest, posed, neighbours, joints)
    for name, entry in report['continuity']['regions'].items():
        if entry['max'] > CONTINUITY_TOLERANCE and entry['max_cm'] > CONTINUITY_ABSOLUTE_CM:
            report['failures'].append(
                f'{name} deformation roughness {entry["max"]} ({entry["max_cm"]} cm)')
    report['shoulder_shape'] = shoulder_shape(rest, settled, joints)
    up.apply(armature, bones)
    report['cap_follow'] = cap_follow(armature, body, rest, joints)
    up.clear(armature)
    for side, entry in report['shoulder_shape'].items():
        if entry['rms_cm'] > SHOULDER_SHAPE_TOLERANCE:
            report['failures'].append(f'shoulder {side} shape rms {entry["rms_cm"]} cm')
    span_rest = float(rest[caps['l']][:, 0].max() - rest[caps['r']][:, 0].min())
    span_posed = float(settled[caps['l']][:, 0].max() - settled[caps['r']][:, 0].min())
    report['shoulder_span'] = {'rest_cm': round(span_rest, 2), 'posed_cm': round(span_posed, 2),
                               'change_pct': round(100 * (span_posed / span_rest - 1), 2)}
    report['shoulder_width'] = {'bind_cm': shoulder_width(rest, joints['clavicle_l']),
                                'posed_cm': shoulder_width(settled, joints['clavicle_l'])}
    if abs(report['shoulder_span']['change_pct']) > SPAN_TOLERANCE:
        report['failures'].append(f'shoulder span {report["shoulder_span"]["change_pct"]:+.2f}%')
    faces = [tuple(polygon.vertices) for polygon in body.data.polygons]
    for tag, points in (('rest', rest), ('posed', settled)):
        bounds = (points.min(axis=0) - 2.0, points.max(axis=0) + 2.0)
        mask, low, high = front_mask(points, faces, bounds)
        report[f'armpit_gap_{tag}_cm'] = {
            side: armpit_gap(mask, low, high, shoulder_z, side)[0] for side in ('l', 'r')}
    report['passes'] = not report['failures']
    return report, applied


# The shoulder is measured in its own frame: the whole region is fitted rigidly onto its rest
# self first, so where the shoulder sits - the idle tilts the shoulder line 9.9 degrees - is not
# read as a change of shape. Quinn scores rms 1.05 and 1.55 cm on his two sides under this same
# pose, so 1.8 is "no worse than the shipped standard".
SHOULDER_REGION_CM = 13.0
SHOULDER_SHAPE_TOLERANCE = 1.8


def shoulder_width(points, clavicle, low=-2.0, high=2.0):
    """Deltoid to deltoid across a band at the clavicle root's own height.

    Anchored on the clavicle rather than on the shoulder joint, so the number survives the
    operator moving the pivot: this is the width the eye reads, whatever the bone is doing.
    """
    band = (points[:, 2] > clavicle[2] + low) & (points[:, 2] <= clavicle[2] + high)
    if band.sum() < 4:
        return None
    return round(float(points[band][:, 0].max() - points[band][:, 0].min()), 2)


def bone_motion(armature, name, points):
    """Where a bone's own rigid motion would put these points, in centimetres."""
    rest = np.array(armature.matrix_world @ armature.data.bones[name].matrix_local)
    posed = np.array(armature.matrix_world @ armature.pose.bones[name].matrix)
    delta = posed @ np.linalg.inv(rest)
    return (points / 100.0) @ delta[:3, :3].T * 100 + delta[:3, 3] * 100


def cap_follow(armature, body, rest, joints, radius=6.5):
    """Where the shoulder cap lands between the two bones that could carry it.

    0 means it stays with the clavicle and the shoulder top holds level while the arm drops -
    the box corner the operator sees. 1 means it rides the arm outright. Quinn, under this same
    pose, sits at 0.55 and 0.53, which is what makes this a target rather than an opinion.
    """
    out = {}
    for side in ('l', 'r'):
        joint = joints[f'upperarm_{side}']
        cap = shoulder_cap(rest, joint, 1.0 if side == 'l' else -1.0, radius)
        posed, _ = evaluated(body)
        arm_says = bone_motion(armature, f'upperarm_{side}', rest[cap])
        clavicle_says = bone_motion(armature, f'clavicle_{side}', rest[cap])
        span = arm_says - clavicle_says
        length = np.maximum((span * span).sum(axis=1), 1e-9)
        along = ((posed[cap] - clavicle_says) * span).sum(axis=1) / length
        out[side] = {'vertices': len(cap), 'follows_arm': round(float(along.mean()), 3),
                     'bone_gap_cm': round(float(np.linalg.norm(span, axis=1).mean()), 3)}
    return out


# Where a weight step shows first: the junctions. Values are the region's own radius in cm
# around that joint, and the tolerance is in centimetres of departure from the neighbours.
CONTINUITY_REGIONS = (('hip', ('thigh_l', 'thigh_r'), 11.0), ('knee', ('calf_l', 'calf_r'), 8.0),
                      ('elbow', ('lowerarm_l', 'lowerarm_r'), 7.0),
                      ('shoulder', ('upperarm_l', 'upperarm_r'), 9.0),
                      ('wrist', ('hand_l', 'hand_r'), 5.0))
# A junction fails when it is both out of line with its neighbours *and* out of line by enough
# to see. The ratio is per centimetre of spacing, so it means the same on a coarse mesh as on a
# fine one; the PolyOne build the operator has been reviewing sits at 0.34 at its worst, and a
# finely tessellated wrist can read high on the ratio while moving less than half a
# centimetre. The hip spike that prompted this gate was 0.87 and 3.46 cm.
CONTINUITY_TOLERANCE = .40
CONTINUITY_ABSOLUTE_CM = .50


def continuity(rest, posed, neighbours, joints):
    """Deformation roughness at each junction: does the skin bend, or does one row of it jump?

    The band gates measure girth and width, and a spike is neither - it is one row of vertices
    swinging with a limb while the row beside it stays. That is what put a point on each hip on
    the new base and what nothing else caught.
    """
    rough = rf.roughness(posed - rest, neighbours, rest)
    absolute = rf.roughness(posed - rest, neighbours)
    out = {'body_mean': round(float(rough.mean()), 4),
           'body_p99': round(float(np.percentile(rough, 99)), 4), 'regions': {}}
    for name, centres, radius in CONTINUITY_REGIONS:
        near = np.zeros(len(rest), bool)
        for centre in centres:
            if centre in joints:
                near |= np.linalg.norm(rest - joints[centre], axis=1) < radius
        if not near.any():
            continue
        worst = int(np.flatnonzero(near)[int(np.argmax(rough[near]))])
        out['regions'][name] = {'vertices': int(near.sum()),
                                'mean': round(float(rough[near].mean()), 4),
                                'max': round(float(rough[near].max()), 4),
                                'max_cm': round(float(absolute[near].max()), 3),
                                'worst_vertex': worst}
    out['worst'] = round(max((e['max'] for e in out['regions'].values()), default=0.0), 4)
    out['tolerance'] = CONTINUITY_TOLERANCE
    out['tolerance_cm'] = CONTINUITY_ABSOLUTE_CM
    return out


def shoulder_shape(rest, posed, joints):
    """How far the shoulder's own shape moves under the pose, and the slope line before and after."""
    out = {}
    for side in ('l', 'r'):
        joint = joints[f'upperarm_{side}']
        mine = np.flatnonzero(np.linalg.norm(rest - joint, axis=1) < SHOULDER_REGION_CM)
        moved, gap = rf.aligned(posed[mine], rest[mine])
        flip = np.array([1.0 if side == 'l' else -1.0, 1.0, 1.0])
        clavicle = joints[f'clavicle_{side}']
        bind_top = rf.deltoid_top(rest, clavicle, side)
        idle_top = rf.deltoid_top(posed, clavicle, side)
        out[side] = {'vertices': len(mine),
                     'rms_cm': round(float(np.sqrt((gap ** 2).mean())), 3),
                     'max_cm': round(float(gap.max()), 3),
                     'slope_rest_cm': rf.shoulder_slope((rest[mine] - joint) * flip),
                     'slope_posed_cm': rf.shoulder_slope((moved - joint) * flip),
                     'deltoid_top_rest_cm': bind_top, 'deltoid_top_posed_cm': idle_top,
                     'deltoid_drop_cm': (None if bind_top is None or idle_top is None
                                         else round(bind_top - idle_top, 2))}
    return out


if __name__ == '__main__':
    main()
