"""Put Quinn's own rig on her: wrap his body onto hers, then take his joints and his weights.

Blender 5.3 background only; CPU, no Unreal.

Three meshes in, and on all three the shoulders came out wrong in the same way, with my own
joint fit and my own automatic weights the shared factor. Quinn bends correctly under these
animations, so this path stops deriving a rig from her geometry and copies his instead:

1. His armature is posed so his limbs lie along hers - measured from her own landmarks, not
   from any fit - and that pose is baked into his mesh, so the two bodies are in one pose.
2. He is scaled to her height and shrink-wrapped onto her surface. He is broader, so this is a
   shape-aware fit rather than a scale: every vertex of his lands on her skin.
3. Each of his bones is carried along by the vertices around it: the mean displacement of the
   nearest part of his body, which is what "where his bone sits relative to his body" means
   once the body has been reshaped into hers.
4. His skin weights are transferred onto her by nearest interpolated surface.

Her own mesh is never touched by any of it.
"""
import json
import sys
from pathlib import Path

import numpy as np

try:
    import bpy
    from mathutils import Matrix, Vector
except ModuleNotFoundError:  # carry_joints and flatten_midline are tested outside Blender
    bpy = Matrix = Vector = None

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import rig_fit as rf

# Posed to match her before the wrap: the upper arm is turned until his hand points at her
# wrist, then the forearm again, which straightens the elbow onto her arm line. The clavicle is
# left alone - her landmarks say nothing about it - and the legs stand near enough on both.
# Posing happens in his own armature space, before he is scaled: his FBX armature carries a
# 0.01 object scale, and his mesh is parented through it, so moving either object's matrix
# moves the other. ``scale_onto`` unpicks that afterwards, once the pose is baked in.
POSE_AIMS = (('upperarm_{side}', 'hand_{side}'), ('lowerarm_{side}', 'hand_{side}'))
# Parents first, because aiming a bone carries its children with it. Each pair is "turn the
# first bone until the second one's head lands on the joint she is shipping with", which is
# what puts his weights around her joints rather than around his own carried ones: the
# operator's pass moved her elbow 6.4 cm and her foot 4.8 cm from where the wrap left them.
AIM_CHAIN = (('spine_04', 'spine_05'), ('spine_05', 'neck_01'), ('neck_01', 'neck_02'),
             ('neck_02', 'head'), ('clavicle_{side}', 'upperarm_{side}'),
             ('upperarm_{side}', 'lowerarm_{side}'), ('lowerarm_{side}', 'hand_{side}'),
             ('thigh_{side}', 'calf_{side}'), ('calf_{side}', 'foot_{side}'),
             ('foot_{side}', 'ball_{side}'),
             # The fingers, once the operator has placed them: aiming each segment at her own
             # joint is a better length match than one scale for the whole hand, so the hand
             # scale stands down when these targets are present.
             *((f'{finger}_metacarpal_{{side}}', f'{finger}_01_{{side}}')
               for finger in ('index', 'middle', 'ring', 'pinky')),
             *((f'{finger}_0{joint}_{{side}}', f'{finger}_0{joint + 1}_{{side}}')
               for finger in ('index', 'middle', 'ring', 'pinky') for joint in (1, 2)),
             ('thumb_01_{side}', 'thumb_02_{side}'), ('thumb_02_{side}', 'thumb_03_{side}'))


def her_directions(marks):
    """Where her arms actually point, from landmarks measured on her own mesh."""
    out = {}
    for side in ('l', 'r'):
        shoulder = np.array(marks[f'shoulder_{side}'])
        wrist = np.array(marks[f'wrist_{side}'])
        out[side] = {'shoulder': shoulder, 'wrist': wrist,
                     'thumb': np.array(marks[f'thumb_{side}'])}
    return out


def with_points(arms, points):
    """Her own vertices, which the hand match needs alongside the landmarks."""
    return {**arms, 'points': points}


def hand_reach(points, wrist, axis, limit=25.0):
    """How far a hand runs past the wrist along the arm, in centimetres."""
    along = (points - wrist) @ axis
    near = np.linalg.norm(points - wrist, axis=1) < limit
    past = along[near & (along > 0)]
    return float(past.max()) if len(past) else 0.0


def match_hands(armature, mesh, arms):
    """Scale his hands until his fingertips reach hers, before anything is projected.

    Her fingers run 2.6 cm past his once he is scaled to her height, and a nearest-surface
    projection across that gap folds her fingers onto the wrong ones of his: the first transfer
    came back with no measurable width at all on her index and middle fingers, and 1.77 times
    width on her ring finger. One uniform scale per hand, measured off the two vertex clouds.
    """
    his = np.array([mesh.matrix_world @ v.co for v in mesh.data.vertices]) * 100
    scales, measured = {}, {}
    for side in ('l', 'r'):
        wrist, shoulder = arms[side]['wrist'], arms[side]['shoulder']
        axis = (wrist - shoulder) / np.linalg.norm(wrist - shoulder)
        bone = armature.pose.bones[f'hand_{side}']
        # Both reaches are measured from his wrist along the same axis, so the ratio is a
        # like-for-like length and comes out the same on both sides of a symmetric mesh.
        mine = np.array(armature.matrix_world @ bone.head) * 100
        hers = hand_reach(arms['points'], mine, axis)
        theirs = hand_reach(his, mine, axis)
        if theirs > 1e-6 and hers > 1e-6:
            measured[side] = (theirs, hers)
    if len(measured) == 2:
        # One scale for both hands: her mesh is symmetric, so a per-side reach measurement that
        # disagrees is measurement noise, and wrapping the two hands differently would put an
        # asymmetry into the weights that the mirror pass then has to average away.
        theirs = float(np.mean([m[0] for m in measured.values()]))
        hers = float(np.mean([m[1] for m in measured.values()]))
        scale = hers / theirs
        for side in measured:
            armature.pose.bones[f'hand_{side}'].scale = (scale, scale, scale)
        scales = {'his_cm': round(theirs, 2), 'hers_cm': round(hers, 2),
                  'scale': round(scale, 4), 'per_side': {s: round(m[1] / m[0], 4)
                                                         for s, m in measured.items()}}
    bpy.context.view_layer.update()
    return scales


def aim_pairs():
    """AIM_CHAIN with the sides filled in, parents still first."""
    for parent, child in AIM_CHAIN:
        if '{side}' not in parent and '{side}' not in child:
            yield parent, child
            continue
        for side in ('l', 'r'):
            yield parent.format(side=side), child.format(side=side)


def aim(bone, have, want, stretch):
    """Turn a bone onto a direction, and stretch it to the distance if asked."""
    rotation = have.rotation_difference(want).to_matrix().to_4x4()
    pivot = bone.head.copy()
    bone.matrix = (Matrix.Translation(pivot) @ rotation @
                   Matrix.Translation(-pivot) @ bone.matrix)
    entry = {'degrees': round(float(np.degrees(rotation.to_quaternion().angle)), 2)}
    if stretch and have.length > 1e-6:
        scale = want.length / have.length
        bone.scale = tuple(value * scale for value in bone.scale)
        entry['stretch'] = round(scale, 4)
    return entry


def aim_to_targets(armature, targets, stretch=True):
    """Pose his skeleton onto her joints: one aim per segment, then stretch to her spacing.

    Rotation alone would leave each child on the ray towards her joint rather than on it,
    because his segments are not her lengths; the stretch closes that, and the wrap afterwards
    takes the shape of the limb back to hers.
    """
    into_armature = armature.matrix_world.inverted()
    report = {}
    for parent, child in aim_pairs():
        if child not in targets or parent not in armature.pose.bones:
            continue
        bone = armature.pose.bones[parent]
        bpy.context.view_layer.update()
        have = armature.pose.bones[child].head - bone.head
        want = (into_armature @ Vector(targets[child] / 100.0)) - bone.head
        if have.length < 1e-5 or want.length < 1e-5:
            continue
        report[parent] = {**aim(bone, have, want, stretch), 'onto': child}
    bpy.context.view_layer.update()
    return report


def landed(armature, targets):
    """How far each aimed joint ended up from the joint she ships with, in centimetres."""
    return {name: round(float(np.linalg.norm(
        np.array(armature.matrix_world @ armature.pose.bones[name].head) * 100 - target)), 3)
        for name, target in targets.items() if name in armature.pose.bones}


def pose_to_her(armature, meshes, arms, targets=None):
    """Turn Quinn's arms onto her directions and bake the pose in as his rest."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    into_armature = armature.matrix_world.inverted()
    turned = {}
    # Her hands have not been through the operator's pass, so the hand still goes where her own
    # wrist landmark says; everything the operator placed is aimed at instead.
    wrists = {f'hand_{side}': arms[side]['wrist'] for side in ('l', 'r')}
    if targets:
        turned['aimed'] = aim_to_targets(armature, {**wrists, **targets})
        turned['landed_cm'] = landed(armature, {**wrists, **targets})
    fingers_placed = any(name.startswith(FINGER_STEMS) for name in targets or ())
    for side in ('l', 'r'):
        wrist = into_armature @ Vector(arms[side]['wrist'] / 100.0)
        for parent, child in (POSE_AIMS if not targets else ()):
            first, second = parent.format(side=side), child.format(side=side)
            bone = armature.pose.bones[first]
            bpy.context.view_layer.update()
            have = armature.pose.bones[second].head - bone.head
            want = wrist - bone.head
            if have.length < 1e-5 or want.length < 1e-5:
                continue
            turned[first] = aim(bone, have, want, stretch=False)['degrees']
    turned['hand_scale'] = ({'skipped': 'the operator placed her finger joints, so each '
                             'finger segment is aimed and stretched on its own'}
                            if fingers_placed else match_hands(armature, meshes[0], arms))
    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')
    for mesh in meshes:
        bpy.context.view_layer.objects.active = mesh
        for modifier in list(mesh.modifiers):
            if modifier.type == 'ARMATURE':
                bpy.ops.object.modifier_apply(modifier=modifier.name)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    bpy.ops.pose.armature_apply()
    bpy.ops.object.mode_set(mode='OBJECT')
    return turned


def scale_onto(armature, mesh, height, floor=0.0):
    """Uniform scale to her height, soles on the floor, centred on the midline.

    The pose is baked by now, so the mesh is detached from his armature first: it is parented
    through a 0.01 object scale, and leaving that in place put a 100x scale on the mesh the
    moment the armature's own matrix was cleared.
    """
    mesh.parent = None
    mesh.matrix_parent_inverse.identity()
    points = np.array([mesh.matrix_world @ v.co for v in mesh.data.vertices])
    scale = (height / 100.0) / float(points[:, 2].max() - points[:, 2].min())
    middle = float(points[:, 0].min() + points[:, 0].max()) / 2
    shift = Matrix.Translation((-middle * scale, 0.0, floor - float(points[:, 2].min()) * scale))
    transform = shift @ Matrix.Scale(scale, 4)
    mesh.data.transform(transform @ mesh.matrix_world)
    mesh.matrix_world = Matrix.Identity(4)
    mesh.data.update()
    world = armature.matrix_world.copy()
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    for bone in armature.data.edit_bones:
        bone.head = transform @ (world @ bone.head)
        bone.tail = transform @ (world @ bone.tail)
    bpy.ops.object.mode_set(mode='OBJECT')
    armature.matrix_world = Matrix.Identity(4)
    return round(scale, 6)


def wrap_onto(mesh, target):
    """Shrink-wrap his surface onto hers and bake it, keeping his vertex order and weights."""
    before = np.array([mesh.matrix_world @ v.co for v in mesh.data.vertices]) * 100
    modifier = mesh.modifiers.new('Wrap', 'SHRINKWRAP')
    modifier.target = target
    modifier.wrap_method = 'NEAREST_SURFACEPOINT'
    modifier.wrap_mode = 'ON_SURFACE'
    bpy.context.view_layer.objects.active = mesh
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    after = np.array([mesh.matrix_world @ v.co for v in mesh.data.vertices]) * 100
    moved = np.linalg.norm(after - before, axis=1)
    return before, after, {'vertices': len(before), 'mean_cm': round(float(moved.mean()), 3),
                           'p95_cm': round(float(np.percentile(moved, 95)), 3),
                           'max_cm': round(float(moved.max()), 3)}


def carry_joints(armature, before, after, neighbours=48, spread=4.0):
    """Move each bone by what the body around it did, which is the wrap in his own terms.

    The wrap field is read off the nearest part of his surface and weighted by distance, so a
    joint follows the whole region around it rather than the handful of vertices closest to it:
    twelve nearest vertices put his pelvis 2.9 cm off, because the nearest twelve to a deep
    interior joint are an arbitrary patch of skin.
    """
    joints, report = {}, {}
    for bone in armature.data.bones:
        head = np.array(armature.matrix_world @ bone.head_local) * 100
        distance = np.linalg.norm(before - head, axis=1)
        near = np.argsort(distance)[:neighbours]
        weight = np.exp(-(distance[near] / spread) ** 2 / 2)[:, None]
        shift = ((after[near] - before[near]) * weight).sum(axis=0) / max(weight.sum(), 1e-9)
        joints[bone.name] = head + shift
        report[bone.name] = round(float(np.linalg.norm(shift)), 3)
    return joints, report


def transfer_weights(source, target):
    """Quinn's skin weights onto her, interpolated from the nearest piece of his surface."""
    for group in list(target.vertex_groups):
        target.vertex_groups.remove(group)
    bpy.ops.object.select_all(action='DESELECT')
    source.select_set(True)
    target.select_set(True)
    bpy.context.view_layer.objects.active = target
    modifier = target.modifiers.new('Transfer', 'DATA_TRANSFER')
    modifier.object = source
    modifier.use_vert_data = True
    modifier.data_types_verts = {'VGROUP_WEIGHTS'}
    modifier.vert_mapping = 'POLYINTERP_NEAREST'
    bpy.ops.object.datalayout_transfer(modifier=modifier.name)
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    return {'groups': len(target.vertex_groups)}


def flatten_midline(joints, skip=rf.IK_BONES):
    """Deform bones with no opposite number belong on x = 0, where Quinn's own are.

    The wrap field is not perfectly symmetric, so carrying his spine over left her pelvis
    0.56 cm off centre. Mirroring handles the paired bones; this handles the rest. The IK and
    virtual bones are left alone: ik_hand_gun is meant to sit 50 cm off the midline, and it is
    part of the skeleton Unreal expects rather than anything that deforms her.
    """
    moved = {}
    for name, head in joints.items():
        if name in skip or (rf.mirror_name(name) in joints and name != rf.mirror_name(name)):
            continue
        if abs(float(head[0])) > 1e-9:
            moved[name] = round(float(head[0]), 3)
        head[0] = 0.0
    return moved


def fill_gaps(target):
    """Weight the vertices of hers that his surface never reached, from her nearest weighted one.

    216 of her 6,558 came back empty: the inside of her mouth and her eye sockets, which sit
    behind his face rather than near his skin. An unweighted vertex is left at the origin by
    Unreal, so these are filled from the nearest vertex of hers that the transfer did reach.
    """
    points = np.array([v.co for v in target.data.vertices]) * 100
    loaded = np.array([sum(g.weight for g in v.groups) > 1e-6 for v in target.data.vertices])
    empty = np.flatnonzero(~loaded)
    if not len(empty):
        return {'filled': 0}
    full = np.flatnonzero(loaded)
    for index in empty:
        near = full[int(np.argmin(np.linalg.norm(points[full] - points[index], axis=1)))]
        for group in target.data.vertices[near].groups:
            target.vertex_groups[group.group].add([int(index)], group.weight, 'REPLACE')
    return {'filled': len(empty), 'of': len(points),
            'max_reach_cm': round(float(max(
                np.min(np.linalg.norm(points[full] - points[i], axis=1)) for i in empty)), 3)}


# The hand is the one region his rig cannot be carried onto: his gloved hand is 9 cm from wrist
# to fingertip against her 14.6 cm, with fingers at different spacing, so his carried index,
# middle and ring joints land more than 1.6 cm from the matching finger of hers - far enough
# that the flex gate finds no cross-section to measure, and far enough that those fingers would
# not animate. Those bones keep the placement fitted from her own geometry.
FINGER_STEMS = ('index', 'middle', 'ring', 'pinky', 'thumb')
HAND_BONES = tuple(f'{stem}_{side}' for side in ('l', 'r') for stem in (
    'hand', *(f'{finger}_{joint}' for finger in ('index', 'middle', 'ring', 'pinky')
              for joint in ('metacarpal', '01', '02', '03')),
    *(f'thumb_{joint}' for joint in ('01', '02', '03'))))


def keep_fitted_hands(joints, fitted, bones=HAND_BONES, placed=()):
    """Take the hand bones from her own fit and leave the rest of the skeleton as Quinn's.

    Anything the operator has placed by hand is theirs, not the fit's: as their hand pass lands
    bone by bone, this falls back to covering only what they have not reached yet.
    """
    kept = {}
    for name in bones:
        if name in placed:
            continue
        if name in joints and name in fitted:
            kept[name] = round(float(np.linalg.norm(joints[name] - fitted[name])), 3)
            joints[name] = fitted[name].copy()
    return kept


def operator_targets(path):
    """The operator's placed joints, in her world centimetres, straight from the overrides file."""
    if not path or not path.exists():
        return {}
    record = json.loads(path.read_text())
    return {name: np.array(entry['after_m']) * 100
            for name, entry in record['overrides'].items()}
