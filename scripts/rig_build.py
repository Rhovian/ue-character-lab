"""Fit the UE5 Mannequin skeleton to AME and skin her. Blender 5.3 background only; CPU, no Unreal.

    Blender --background --python-exit-code 1 --python scripts/rig_build.py

Reads the lead's hash-checked base-rig blend and Quinn's FBX; writes everything to runs/base-rig/.
Neither input is modified. The lead's blend is opened and saved elsewhere.

Quinn's FBX is re-imported here rather than reused from the blend: the lead's import used
``ignore_leaf_bones=True``, which drops every childless bone, so that armature is missing ``head``,
``ball_l``, ``ball_r`` and all ten ``*_03`` finger tips - 13 real SK_Mannequin bones. Re-importing
with ``ignore_leaf_bones=False`` gives all 88, and the ``root`` bone is the armature object, which
is how Blender's exporter puts it back as UE's root bone.

Bone axes: the import keeps ``automatic_bone_orientation=False``, so each Blender bone's head,
tail and roll encode UE's own axis convention rather than pointing along the limb. Fitting
therefore moves only bone *heads*; every tail is re-set to ``head + (quinn_tail - quinn_head)``
and every roll to Quinn's, so each bone's rest orientation - and so its local rotation relative
to its parent - is Quinn's exactly, and a UE animation rotation means the same thing on her.
"""
import hashlib
import itertools
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import rig_fit as rf
from scripts import rig_transfer as tr

HEIGHT_CM = 176.784          # the first base's height; each base carries its own
QUINN = ROOT / 'runs/base-rig/ue/SKM_Quinn_Simple.fbx'
QUINN_SHA = '299047f62c6b1d0771dc9db45a4f6243b190492f7e99d0c57b9901def6a35dc3'
# The base meshes this pipeline can be pointed at. One tree of outputs each, so a second base
# can be tried without disturbing the first. ``--base`` picks one.
#   kind      how the source is opened: a blend the lead prepared, or a raw downloaded FBX
#   meshes    body first, then anything that rides the head; renamed to these on import
#   overrides the operator's hand-placed joints, which belong to one mesh and one fit
#   reshape   the PolyOne shoulder-girdle edit, which was measured for that mesh alone
#   sliders   rebuild the operator's bust/butt/hips edit, for a base that has no shape keys
BASES = {
    'polyone': {
        'out': ROOT / 'runs/base-rig', 'kind': 'blend',
        'source': ROOT / 'runs/base-rig/AME-base-rig.blend',
        'sha256': 'cbe58ac6d46afe28bb94bb68dfd3df078d589a768a7c301f95e3ddfc04124f50',
        'height_cm': 176.784,
        'meshes': ('Body', 'Eye_L', 'Eye_R'), 'overrides': 'joint-overrides.json',
        'reshape': True, 'sliders': False, 'rename': {}, 'join_for_export': False,
        # A T-pose sculpt has to be carried to Quinn's A-pose before it can be bound.
        'bake_apose': True, 'rig_mode': 'fit',
        # Off here only because this build is in front of the operator and should not move
        # under them. It measures better with it on - hip roughness 0.30 to 0.24, elbow 0.22
        # to 0.16, joints identical - so --smooth-weights turns it on when they are ready.
        'smoothing': False,
    },
    'akkrause': {
        'out': ROOT / 'runs/base-rig-v2', 'kind': 'fbx',
        'source': Path.home() / 'Desktop/AME-concept/female-base-mesh/base mesh female.fbx',
        'sha256': '65eb431de5b0c5722a6f0412c655e9427b64505f8be8de12273678953b1b2597',
        # 5 foot 8, the operator's call, and nothing else is done to the mesh: no sliders,
        # no reshape, no pose bake. Only the scale, the floor, the midline and the shading.
        'height_cm': 172.72,
        'meshes': ('Body', 'Eyes', 'Brows'),
        # smoothing: his weights are resampled from a 46k clothed mesh onto her 6.5k, and the
        # raw projection left a 1.05 cm kink at the knee and 2.27 cm at the shoulder. Smoothing
        # the weight steps takes the shoulder to 0.49 cm, the best measured on either base.
        'reshape': False, 'sliders': False, 'smoothing': True, 'join_for_export': True,
        # This one is already A-posed, so it is bound in the pose it was modelled in and not
        # deformed at all. Carrying it to Quinn's exact angles bent the elbows 39 degrees and
        # the fingers up to 58 through skinning, and baked that into the bind.
        'bake_apose': False,
        # Her joints and weights are Quinn's, carried over by wrapping his body onto hers.
        # --rig-mode fit goes back to deriving them from her own geometry.
        'rig_mode': 'transfer', 'overrides': 'joint-overrides.json',
        'rename': {'fem body': 'Body', 'eye fem': 'Eyes', 'fem brow and lashes': 'Brows'},
    },
}
BASE = BASES['polyone']
OUT = BASE['out']
SOURCE = BASE['source']
SOURCE_SHA = BASE['sha256']
OVERRIDES = OUT / 'joint-overrides.json'
MESHES = BASE['meshes']


def select_base(options):
    """Point the module at one of the base meshes, before anything else runs."""
    global BASE, OUT, SOURCE, SOURCE_SHA, OVERRIDES, MESHES
    name = options[options.index('--base') + 1] if '--base' in options else 'polyone'
    BASE = BASES[name]
    OUT, SOURCE, SOURCE_SHA = BASE['out'], BASE['source'], BASE['sha256']
    MESHES = BASE['meshes']
    OVERRIDES = (OUT / BASE['overrides']) if BASE['overrides'] else OUT / 'no-overrides.json'
    (OUT / 'ue').mkdir(parents=True, exist_ok=True)
    (OUT / 'poses').mkdir(parents=True, exist_ok=True)
    return name
# Her mesh is a T-pose and Quinn's reference is UE's A-pose. These chains are direction-matched
# onto Quinn's before the bind is baked, so the delivered rest pose is Quinn's A-pose.
CHAINS = [('clavicle', 'upperarm'), ('upperarm', 'lowerarm'), ('lowerarm', 'hand'),
          ('hand', 'middle_metacarpal'), ('middle_metacarpal', 'middle_01'),
          ('middle_01', 'middle_02'), ('middle_02', 'middle_03'),
          ('index_metacarpal', 'index_01'), ('index_01', 'index_02'), ('index_02', 'index_03'),
          ('ring_metacarpal', 'ring_01'), ('ring_01', 'ring_02'), ('ring_02', 'ring_03'),
          ('pinky_metacarpal', 'pinky_01'), ('pinky_01', 'pinky_02'), ('pinky_02', 'pinky_03'),
          ('thumb_01', 'thumb_02'), ('thumb_02', 'thumb_03')]
HAND_BONES = tuple(dict.fromkeys([b for pair in CHAINS[3:] for b in pair]))
ARM_BONES = ('upperarm', 'upperarm_twist_01', 'upperarm_twist_02', 'lowerarm',
             'lowerarm_twist_01', 'lowerarm_twist_02')
SPINE = ('pelvis', 'spine_01', 'spine_02', 'spine_03', 'spine_04', 'spine_05',
         'neck_01', 'neck_02', 'head')
LEG_BONES = ('thigh', 'thigh_twist_01', 'thigh_twist_02', 'calf', 'calf_twist_01',
             'calf_twist_02', 'foot', 'ball')


def check(path, digest):
    actual = hashlib.sha256(path.read_bytes()).hexdigest()
    if actual != digest:
        raise SystemExit(f'blocked: {path.name} sha256 {actual} is not the briefed {digest}')


def world_points(obj):
    matrix = np.array(obj.matrix_world)
    flat = np.empty(len(obj.data.vertices) * 3)
    obj.data.vertices.foreach_get('co', flat)
    return (flat.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]) * 100


def open_base():
    """Get the chosen base mesh into the scene, in UE convention and at her height.

    A downloaded FBX arrives in its own units with its origin wherever the author left it, so
    it is turned, scaled uniformly and set on the floor; a blend the lead prepared is already
    at her height and only needs turning. Either way the source file is read, never written.
    """
    check(SOURCE, SOURCE_SHA)
    if BASE['kind'] == 'blend':
        bpy.ops.wm.open_mainfile(filepath=str(SOURCE))
        for collection in list(bpy.data.collections):
            if collection.name.startswith('UE Quinn'):
                for obj in list(collection.objects):
                    bpy.data.objects.remove(obj, do_unlink=True)
                bpy.data.collections.remove(collection)
        fitted = {}
    else:
        bpy.ops.wm.read_homefile(use_empty=True)
        bpy.ops.import_scene.fbx(filepath=str(SOURCE), automatic_bone_orientation=False,
                                 ignore_leaf_bones=False)
        for old, new in BASE['rename'].items():
            bpy.data.objects[old].name = new
        for obj in list(bpy.data.objects):
            if obj.type != 'MESH' or obj.name not in MESHES:
                bpy.data.objects.remove(obj, do_unlink=True)
        body = bpy.data.objects[MESHES[0]]
        points = np.array([body.matrix_world @ v.co for v in body.data.vertices])
        scale = BASE['height_cm'] / 100.0 / float(points[:, 2].max() - points[:, 2].min())
        # Centred on x as well as set on the floor: this one is modelled 0.9 cm off the midline,
        # and every left/right thing downstream - the symmetry snap, the weight mirror, the
        # per-side joint fit - assumes her midline is x = 0.
        middle = float(points[:, 0].min() + points[:, 0].max()) / 2
        lift = Matrix.Translation((-middle * scale, 0.0, -float(points[:, 2].min()) * scale))
        for name in MESHES:
            obj = bpy.data.objects[name]
            obj.data.transform(lift @ Matrix.Scale(scale, 4) @ obj.matrix_world)
            obj.matrix_world = Matrix.Identity(4)
            # The download ships flat: 12,961 of its 13,111 edges come in marked sharp, which
            # reads as faceted here and would export that way to UE too. Nothing on a body base
            # mesh wants a hard edge, so they go and the whole surface is smoothed.
            bpy.context.view_layer.objects.active = obj
            if obj.data.has_custom_normals:
                bpy.ops.mesh.customdata_custom_splitnormals_clear()
            for edge in obj.data.edges:
                edge.use_edge_sharp = False
            for polygon in obj.data.polygons:
                polygon.use_smooth = True
            obj.data.update()
        fitted = {'uniform_scale': round(scale, 6),
                  'source_height_units': round(float(points[:, 2].max() - points[:, 2].min()), 4),
                  'midline_shift_cm': round(-middle * scale * 100, 3)}
    scene = bpy.context.scene
    # Both bases face +Y with her left on -X. UE and Quinn are the other way round, so she is
    # turned 180 degrees about Z and the rotation is applied into the mesh.
    turn = Matrix.Rotation(math.pi, 4, 'Z')
    for name in MESHES:
        obj = bpy.data.objects[name]
        obj.data.transform(turn)
        obj.data.update()
    for collection in list(bpy.data.collections):
        if collection.name.startswith('UE Quinn'):
            for obj in list(collection.objects):
                bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.collections.remove(collection)
    check(QUINN, QUINN_SHA)
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(QUINN), automatic_bone_orientation=False,
                             ignore_leaf_bones=False)
    imported = [o for o in bpy.data.objects if o not in before]
    armature = next(o for o in imported if o.type == 'ARMATURE')
    quinn_mesh = next(o for o in imported if o.type == 'MESH')
    return scene, armature, quinn_mesh, imported, fitted


def quinn_rest(armature):
    """Quinn's bone heads in centimetres, plus the tail offset and roll that carry its axes."""
    matrix = np.array(armature.matrix_world)
    rest = {}
    for bone in armature.data.bones:
        head = np.array(bone.head_local) @ matrix[:3, :3].T + matrix[:3, 3]
        tail = np.array(bone.tail_local) @ matrix[:3, :3].T + matrix[:3, 3]
        axes = np.array(matrix[:3, :3] @ np.array(bone.matrix_local)[:3, :3])
        rest[bone.name] = {'head': head * 100, 'offset': (tail - head) * 100,
                           'z_axis': axes[:, 2], 'parent': bone.parent.name if bone.parent else None}
    return rest


def measure(points):
    """Every landmark the joint map needs, measured on her own mesh."""
    crotch = rf.crotch_height(points)
    root_x, pit_z = rf.armpit(points, crotch)
    marks = {'height': float(points[:, 2].max()), 'crotch_z': crotch,
             'arm_root_x': root_x, 'armpit_z': pit_z}
    for side, label in ((1.0, 'l'), (-1.0, 'r')):
        marks[f'wrist_x_{label}'] = rf.wrist(points, root_x, side)
        marks[f'ankle_z_{label}'] = rf.ankle_height(points, side)
        frame = rf.arm_frame(points, root_x, marks[f'wrist_x_{label}'], side, pit_z - 3.0)
        marks[f'shoulder_{label}'] = frame[0].tolist()
        marks[f'wrist_{label}'] = frame[1].tolist()
        marks[f'thumb_{label}'] = frame[2].tolist()
        half = points[side * points[:, 0] > 0]
        foot = half[half[:, 2] < marks[f'ankle_z_{label}']]
        marks[f'toe_y_{label}'] = float(foot[:, 1].min())
        marks[f'heel_y_{label}'] = float(foot[:, 1].max())
    return marks


def arm_targets(points, marks, side, label):
    """Correspondence triples for one arm and one hand, on her T-pose mesh."""
    reach = side * points[:, 0]
    wrist_x = marks[f'wrist_x_{label}']
    hand = points[reach >= wrist_x]
    tip = hand[reach[reach >= wrist_x] > reach.max() - 2.0].mean(axis=0)
    arm = np.array([marks[f'shoulder_{label}'], marks[f'wrist_{label}'], marks[f'thumb_{label}']])
    return arm, np.array([marks[f'wrist_{label}'], tip, marks[f'thumb_{label}']])


def quinn_arm_sources(rest, quinn_mesh, points, label):
    """The same three anchors on Quinn, taken from its joints and its own skinned fingertips."""
    groups = {g.name: g.index for g in quinn_mesh.vertex_groups}

    def group_tip(name, origin):
        index = groups[name]
        members = [v.index for v in quinn_mesh.data.vertices
                   if any(g.group == index and g.weight > .3 for g in v.groups)]
        chosen = points[members]
        return chosen[np.argmax(np.linalg.norm(chosen - origin, axis=1))]
    wrist = rest[f'hand_{label}']['head']
    thumb = group_tip(f'thumb_03_{label}', wrist)
    tip = group_tip(f'middle_03_{label}', wrist)
    arm = np.array([rest[f'upperarm_{label}']['head'], wrist, thumb])
    return arm, np.array([wrist, tip, thumb])


def place_joints(rest, points, marks, quinn_mesh, quinn_points):
    """Every bone head, in her frame: torso and legs by height remap, arms by similarity."""
    height = marks['height']
    pairs = [(0.0, 0.0), (rf.ankle_height(quinn_points, 1.0),
                          (marks['ankle_z_l'] + marks['ankle_z_r']) / 2),
             (rf.crotch_height(quinn_points), marks['crotch_z']),
             # Anchor on the shoulder socket, not on her measured arm root: the arm root sits out
             # on the deltoid about 3 cm above the socket, and anchoring there carried neck_01,
             # the upper spine and the clavicles up with it.
             (rest['upperarm_l']['head'][2], rest['upperarm_l']['head'][2] * height /
              quinn_points[:, 2].max()),
             (quinn_points[:, 2].max(), height)]
    joints, rotations = {}, {}
    for name, entry in rest.items():
        joints[name] = np.array([entry['head'][0], entry['head'][1],
                                 float(rf.remap(entry['head'][2], pairs))])
    # Torso: hold the symmetry plane and recentre in depth on her own cross-section.
    for name in SPINE:
        joints[name][0] = 0.0
        joints[name] = rf.recentre(joints[name], points, 0)
    for label, side in (('l', 1.0), ('r', -1.0)):
        joints[f'clavicle_{label}'][0] *= marks['arm_root_x'] / abs(rest['upperarm_l']['head'][0])
        joints[f'clavicle_{label}'] = rf.recentre(joints[f'clavicle_{label}'], points, side)
        for stem in LEG_BONES:
            name = f'{stem}_{label}'
            joints[name] = rf.recentre(joints[name], points, side, span=3.0, lateral=True)
        # The foot runs forward in -Y, which no height remap can place; map its own span instead.
        q_half = quinn_points[side * quinn_points[:, 0] > 0]
        q_foot = q_half[q_half[:, 2] < 17.0]
        for stem in ('foot', 'ball'):
            name = f'{stem}_{label}'
            fraction = ((rest[name]['head'][1] - q_foot[:, 1].max()) /
                        (q_foot[:, 1].min() - q_foot[:, 1].max()))
            joints[name][1] = (marks[f'heel_y_{label}'] +
                               fraction * (marks[f'toe_y_{label}'] - marks[f'heel_y_{label}']))
        arm_source, hand_source = quinn_arm_sources(rest, quinn_mesh, quinn_points, label)
        arm_target, hand_target = arm_targets(points, marks, side, label)
        for group, source, target in (('arm', arm_source, arm_target),
                                      ('hand', hand_source, hand_target)):
            scale, rotation, shift = rf.similarity(source, target)
            stems = ARM_BONES if group == 'arm' else HAND_BONES
            if group == 'arm':
                rotations[label] = rotation
            for stem in stems:
                name = f'{stem}_{label}'
                joints[name] = scale * rotation @ rest[name]['head'] + shift
        # The shoulder socket is not on her surface, so the similarity anchors the arm on her arm
        # root instead - out on the deltoid, which is where the operator saw the differential.
        # Take the socket from the reference skeleton scaled to her height, and recentre its depth
        # on her own arm cross-section. Her own geometry agrees: the first |x| slab whose lower
        # edge rises to the armpit is at 16 cm, and Quinn's scaled shoulder is at 15.8.
        socket = rest[f'upperarm_{label}']['head'] * (height / quinn_points[:, 2].max())
        socket[0] = side * abs(socket[0])
        cut = points[(np.abs(np.abs(points[:, 0]) - abs(socket[0])) < 1.5) &
                     (side * points[:, 0] > 0) & (points[:, 2] > marks['armpit_z'] - 3.0)]
        if len(cut) > 3:
            socket[1] = (cut[:, 1].min() + cut[:, 1].max()) / 2
        joints[f'upperarm_{label}'] = socket
        # The twists ride the upper arm, so they follow it at Quinn's own fractions along it.
        origin, elbow = rest[f'upperarm_{label}']['head'], rest[f'lowerarm_{label}']['head']
        for stem in ('upperarm_twist_01', 'upperarm_twist_02'):
            fraction = (np.linalg.norm(rest[f'{stem}_{label}']['head'] - origin) /
                        np.linalg.norm(elbow - origin))
            joints[f'{stem}_{label}'] = socket + fraction * (joints[f'lowerarm_{label}'] - socket)
    for name in ('ik_foot_root', 'ik_hand_root', 'interaction', 'center_of_mass'):
        joints[name] = np.zeros(3)
    for label in ('l', 'r'):
        joints[f'ik_foot_{label}'] = joints[f'foot_{label}'].copy()
        joints[f'ik_hand_{label}'] = joints[f'hand_{label}'].copy()
    joints['ik_hand_gun'] = joints['hand_r'].copy()
    return joints, rotations


def build_armature(scene, rest, joints, name='root'):
    """A fresh armature with Quinn's names, hierarchy, axes and roll, on her fitted joints."""
    data = bpy.data.armatures.new(name)
    armature = bpy.data.objects.new(name, data)
    scene.collection.objects.link(armature)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    for bone_name, entry in rest.items():
        bone = data.edit_bones.new(bone_name)
        bone.head = Vector(joints[bone_name]) / 100
        bone.tail = bone.head + Vector(entry['offset']) / 100
    for bone_name, entry in rest.items():
        if entry['parent']:
            data.edit_bones[bone_name].parent = data.edit_bones[entry['parent']]
    bpy.ops.object.mode_set(mode='OBJECT')
    return armature


CHAIN_CHILD = rf.chain_children()


def fit_axes(armature, source_rolls, rest, chain=None):
    """Quinn's frame on every bone, turned so its own axis follows her limb instead of his.

    Copying his tail offsets outright gives her bones axes identical to his - 0.00 degrees on
    every one - but her limbs do not run where his do: her forearm sits 37.5 degrees off his,
    her hand 45.4, her fingers 32 to 55. A retargeted pronation then twists about an axis well
    off her own forearm, which is the hand twisting the wrong way: 45 degrees about the
    forearm's own axis moved her fingertip 19.6 cm where it moves Quinn's 4.1 cm.

    So each frame is carried over by the shortest rotation that takes his segment direction onto
    hers. Which axis twists and which bends is preserved exactly, because the whole frame turns
    together; only the direction it is pinned to changes.
    """
    chain = CHAIN_CHILD if chain is None else chain
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones, turned, carried = armature.data.edit_bones, {}, {}
    for name, entry in rest.items():
        child = chain.get(name)
        if child is None or child not in bones or name not in bones:
            continue
        his = Vector(rest[child]['head'] - entry['head'])
        hers = bones[child].head - bones[name].head
        if his.length < 1e-6 or hers.length < 1e-6:
            continue
        turned[name] = his.rotation_difference(hers)
        carried[name] = round(float(np.degrees(turned[name].angle)), 2)
    for bone in bones:
        # A tip - a fingertip, the head, a ball, an IK bone - has no segment of its own, so it
        # follows the bone that carries it and keeps the frame continuous.
        rotation, owner = turned.get(bone.name), bone.name
        parent = rest[bone.name]['parent']
        while rotation is None and parent is not None:
            rotation, owner = turned.get(parent), parent
            parent = rest[parent]['parent']
        offset = Vector(rest[bone.name]['offset']) / 100
        z_axis = Vector(rest[bone.name]['z_axis'])
        if rotation is not None:
            offset, z_axis = rotation @ offset, rotation @ z_axis
            if owner != bone.name:
                carried[bone.name] = carried.get(owner, 0.0)
        bone.tail = bone.head + offset
        bone.align_roll(z_axis)
    bpy.ops.object.mode_set(mode='OBJECT')
    return carried


def copy_axes(armature, source_rolls, rest):
    """Re-impose Quinn's exact tail offsets and rolls without moving any head."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    for bone in armature.data.edit_bones:
        bone.tail = bone.head + Vector(rest[bone.name]['offset']) / 100
        bone.roll = source_rolls[bone.name]
    bpy.ops.object.mode_set(mode='OBJECT')


def rolls_of(armature):
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    out = {b.name: b.roll for b in armature.data.edit_bones}
    bpy.ops.object.mode_set(mode='OBJECT')
    return out


def mark_deform(armature):
    """UE drives the ik_, interaction and center_of_mass bones; they must carry no skin weight.

    Clearing use_deform keeps them out of automatic weighting from the start, and out of the
    vertex groups entirely, while still exporting them so the hierarchy stays SK_Mannequin's.
    """
    for bone in armature.data.bones:
        bone.use_deform = bone.name not in rf.IK_BONES
    return [b.name for b in armature.data.bones if not b.use_deform]


def read_weights(mesh):
    names = {g.index: g.name for g in mesh.vertex_groups}
    return {v.index: {names[g.group]: g.weight for g in v.groups} for v in mesh.data.vertices}


def write_weights(mesh, weights):
    for group in list(mesh.vertex_groups):
        mesh.vertex_groups.remove(group)
    buckets = {}
    for vertex, entries in weights.items():
        for name, weight in entries.items():
            buckets.setdefault(name, []).append((vertex, weight))
    for name, members in buckets.items():
        group = mesh.vertex_groups.new(name=name)
        for vertex, weight in members:
            group.add([vertex], weight, 'REPLACE')


def skin(armature, body, eyes):
    """Automatic weights for the body; the eyeballs ride the head bone outright."""
    bpy.ops.object.select_all(action='DESELECT')
    body.select_set(True)
    armature.select_set(True)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.parent_set(type='ARMATURE_AUTO')
    for eye in eyes:
        eye.parent = armature
        for group in list(eye.vertex_groups):
            eye.vertex_groups.remove(group)
        eye.vertex_groups.new(name='head').add(range(len(eye.data.vertices)), 1.0, 'REPLACE')
        modifier = eye.modifiers.new('Armature', 'ARMATURE')
        modifier.object = armature


def clean_weights(body, points):
    """Strip undeformable bones, mirror the two sides together, cap and renormalise for UE."""
    weights = rf.strip_bones(read_weights(body), rf.IK_BONES)
    weights = rf.symmetrise(weights, points)
    weights = rf.normalise_weights(weights)
    write_weights(body, weights)
    counts = [len(e) for e in weights.values()]
    return {'max_influences': max(counts), 'mean_influences': round(float(np.mean(counts)), 2),
            'unweighted_vertices': sum(1 for e in weights.values() if not e),
            'bones_used': len({b for e in weights.values() for b in e}),
            'symmetry': rf.symmetry_error(weights, points)}


def apose(armature, rest, meshes):
    """Direction-match her T-pose arm chains onto Quinn's A-pose, then bake it in as the rest pose."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    turned = {}
    for label in ('l', 'r'):
        for parent, child in CHAINS:
            pose_bone = armature.pose.bones[f'{parent}_{label}']
            bpy.context.view_layer.update()
            have = armature.pose.bones[f'{child}_{label}'].head - pose_bone.head
            want = Vector(rest[f'{child}_{label}']['head'] - rest[f'{parent}_{label}']['head'])
            if have.length < 1e-5 or want.length < 1e-5:
                continue
            rotation = have.rotation_difference(want).to_matrix().to_4x4()
            pivot = pose_bone.head.copy()
            pose_bone.matrix = (Matrix.Translation(pivot) @ rotation @
                                Matrix.Translation(-pivot) @ pose_bone.matrix)
            turned[f'{parent}_{label}'] = round(math.degrees(rotation.to_quaternion().angle), 2)
    bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')
    for mesh in meshes:
        bpy.context.view_layer.objects.active = mesh
        bpy.ops.object.modifier_apply(modifier=mesh.modifiers[0].name)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    bpy.ops.pose.armature_apply()
    bpy.ops.object.mode_set(mode='OBJECT')
    for mesh in meshes:
        modifier = mesh.modifiers.new('Armature', 'ARMATURE')
        modifier.object = armature
    return turned


def to_centimetres(armature, meshes):
    """Scale the rig and meshes from metres to centimetres, in the data rather than the objects.

    UE wants bone translations in centimetres with unit scale 1 on every bone. Blender's FBX
    exporter will not do that: whichever scale option is used it puts the metre-to-centimetre
    factor on the armature's own node (root scale 100, bones in metres) or into UnitScaleFactor,
    and the bone translations stay in metres. That is what UE imported, and what sent the pelvis
    to 100 m once the retargeter multiplied by the root scale.

    Scaling the data itself sidesteps all of it, but only together with the scene unit length:
    the exporter still folds its own metre-to-centimetre factor in somewhere unless Blender is
    told that one unit already is a centimetre. With both, UnitScaleFactor comes out 1, every
    node scale is 1, and the pelvis is written as 105.49.

    The scale is uniform, so bone rolls and the relative rest rotations are untouched, and at
    rest the armature modifier is still identity, so the bind does not move. Destructive, so the
    caller saves the blend in metres first.

    ``shape_keys=True`` is not optional: without it the basis is scaled and the keys are left in
    metres, so every morph target exports as a delta of up to the body's own height and UE
    collapses the mesh the moment one is driven.
    """
    bpy.context.scene.unit_settings.scale_length = .01
    for mesh in meshes:
        mesh.data.transform(Matrix.Scale(100.0, 4), shape_keys=True)
        mesh.data.update()
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    for bone in armature.data.edit_bones:
        bone.head, bone.tail = bone.head * 100.0, bone.tail * 100.0
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()


def name_materials(meshes, replace=('clay',), body_material='AME_Body'):
    """Rename the lead's grey viewing material so it does not ship as a slot called 'clay'."""
    renamed = {}
    for mesh in meshes:
        for slot in mesh.data.materials:
            if slot and slot.name in replace:
                renamed[slot.name] = body_material
                slot.name = body_material
    return renamed


def read_fbx_nodes(path):
    """Models, bind poses and skin clusters straight out of the written file."""
    from io_scene_fbx import parse_fbx

    def walk(element):
        yield element
        for child in element.elems:
            yield from walk(child)

    root, _ = parse_fbx.parse(str(path))
    models, poses, clusters, units = {}, {}, {}, None
    cluster_sizes = []
    connections, shapes, deltas, smoothing, poses_seen = [], [], {}, [], []
    for element in walk(root):
        if element.id == b'P' and element.props and element.props[0] == b'UnitScaleFactor':
            units = element.props[4]
        elif element.id == b'Model' and len(element.props) > 2:
            name = element.props[1].decode('utf-8', 'replace').split('\x00')[0]
            entry = {'name': name, 'type': element.props[2].decode(), 'scale': (1., 1., 1.),
                     'translation': (0., 0., 0.)}
            for prop in walk(element):
                if prop.id == b'P' and prop.props:
                    if prop.props[0] == b'Lcl Translation':
                        entry['translation'] = tuple(prop.props[4:7])
                    elif prop.props[0] == b'Lcl Scaling':
                        entry['scale'] = tuple(prop.props[4:7])
            models[element.props[0]] = entry
        elif element.id == b'PoseNode':
            node = matrix = None
            for child in element.elems:
                if child.id == b'Node':
                    node = child.props[0]
                elif child.id == b'Matrix':
                    matrix = np.array(child.props[0], float).reshape(4, 4)
            if node is not None and matrix is not None:
                poses[node] = matrix
        elif element.id == b'Deformer' and len(element.props) > 2 and element.props[2] == b'Cluster':
            cluster_sizes.append(0)
            for child in element.elems:
                if child.id == b'TransformLink':
                    clusters[element.props[0]] = np.array(child.props[0], float).reshape(4, 4)
                elif child.id == b'Indexes':
                    cluster_sizes[-1] = len(child.props[0])
        elif element.id == b'C' and len(element.props) >= 3:
            connections.append((element.props[1], element.props[2]))
        elif element.id == b'Deformer' and len(element.props) > 2 and \
                element.props[2] == b'BlendShapeChannel':
            shapes.append(element.props[1].decode('utf-8', 'replace').split('\x00')[0])
        elif element.id == b'LayerElementSmoothing':
            entry = {'values': None, 'mapping': None}
            for child in element.elems:
                if child.id == b'MappingInformationType':
                    entry['mapping'] = child.props[0].decode()
                elif child.id == b'Smoothing':
                    entry['values'] = np.asarray(child.props[0])
            smoothing.append(entry)
        elif element.id == b'Pose':
            poses_seen.append(sum(1 for child in element.elems if child.id == b'PoseNode'))
        elif element.id == b'Geometry' and len(element.props) > 2 and element.props[2] == b'Shape':
            name = element.props[1].decode('utf-8', 'replace').split('\x00')[0]
            entry = {}
            for child in element.elems:
                if child.id == b'Indexes':
                    entry['indices'] = np.array(child.props[0], np.int64)
                elif child.id == b'Vertices':
                    entry['deltas'] = np.array(child.props[0], float).reshape(-1, 3)
            deltas[name] = entry
    return {'models': models, 'poses': poses, 'clusters': clusters, 'shapes': sorted(shapes),
            'deltas': deltas, 'connections': connections, 'units': units,
            'smoothing': smoothing, 'bind_poses': poses_seen,
            'cluster_sizes': cluster_sizes}


def smooth_surfaces(meshes):
    """Every exported mesh ships smooth, with no edge marked sharp by accident.

    The new base arrived with 12,961 of its edges flagged, and the first base's right eye
    carried 1,259 of its own - which exported as a faceted eyeball nobody had looked at. A
    body mesh has no edge that wants to be hard, so the flags go and the surface is smoothed.
    """
    cleared = {}
    for mesh in meshes:
        sharp = sum(1 for edge in mesh.data.edges if edge.use_edge_sharp)
        flat = sum(1 for polygon in mesh.data.polygons if not polygon.use_smooth)
        bpy.context.view_layer.objects.active = mesh
        if mesh.data.has_custom_normals:
            bpy.ops.mesh.customdata_custom_splitnormals_clear()
        for edge in mesh.data.edges:
            edge.use_edge_sharp = False
        for polygon in mesh.data.polygons:
            polygon.use_smooth = True
        mesh.data.update()
        if sharp or flat:
            cleared[mesh.name] = {'sharp_edges': sharp, 'flat_faces': flat}
    return cleared


def open_edges(meshes):
    """Edges that do not have exactly two faces, which the exporter must write as sharp."""
    total = 0
    for mesh in meshes:
        faces = {}
        for polygon in mesh.data.polygons:
            for key in polygon.edge_keys:
                faces[key] = faces.get(key, 0) + 1
        total += sum(1 for edge in mesh.data.edges if faces.get(edge.key, 0) != 2)
    return total


def verify_fbx(path, pelvis_range=(90.0, 130.0), tolerance=1e-3, shapes=None, allow_sharp=0):
    """Assert the written file is what UE needs: centimetres, unit scale, bind pose == rest pose.

    Read back from the file rather than from the scene, because the scene was right all along -
    it was the exporter's unit handling that was wrong.
    """
    data = read_fbx_nodes(path)
    report = {'unit_scale_factor': data['units'], 'checks': {}}
    problems = []
    for entry in data['models'].values():
        if entry['type'] in ('Null', 'Mesh') and max(abs(v - 1.0) for v in entry['scale']) > 1e-6:
            problems.append(f"{entry['name']} node scale is {entry['scale']}, expected 1")
    report['checks']['node_scales_are_one'] = not problems
    pelvis = next((e for e in data['models'].values() if e['name'] == 'pelvis'), None)
    height = abs(pelvis['translation'][2]) if pelvis else 0.0
    report['pelvis_translation_cm'] = [round(v, 3) for v in pelvis['translation']] if pelvis else None
    if not pelvis_range[0] <= height <= pelvis_range[1]:
        problems.append(f'pelvis translation {height:.3f} is not centimetres '
                        f'(expected {pelvis_range[0]}-{pelvis_range[1]})')
    report['checks']['pelvis_in_centimetres'] = pelvis_range[0] <= height <= pelvis_range[1]
    # Each skin cluster records the bone's bind transform; the bind pose records it again. UE's
    # Interchange compares the two and warned they disagreed, so compare them here.
    # In FBX the bone's Model is the child of its skin cluster, not the parent.
    bone_of = {parent: child for child, parent in data['connections']
               if parent in data['clusters'] and child in data['models']}
    worst, compared = 0.0, 0
    for cluster_id, link in data['clusters'].items():
        bone = bone_of.get(cluster_id)
        if bone in data['poses']:
            worst = max(worst, float(np.abs(link - data['poses'][bone]).max()))
            compared += 1
    report['bind_vs_rest'] = {'compared': compared, 'worst_abs_difference': round(worst, 6)}
    # Morph targets, read back by name *and by the deltas actually written*. Presence alone
    # proved nothing: a basis scaled to centimetres with its keys left in metres exported as a
    # delta of up to the body's own height on every vertex, and UE collapsed the mesh the
    # moment one was driven. ``shapes`` is what the builder put in Blender, per key:
    # {'vertices': n, 'max_cm': x, 'region_cm': (low, high)}.
    # Smoothing, read back: UE builds its shading from this, and a file without it - or with
    # edges marked sharp - comes in faceted, which is what the operator saw across the torso.
    report['smoothing'] = [{'mapping': entry['mapping'],
                            'edges': 0 if entry['values'] is None else len(entry['values']),
                            'sharp': 0 if entry['values'] is None
                            else int((np.asarray(entry['values']) == 0).sum())}
                           for entry in data['smoothing']]
    if not report['smoothing']:
        problems.append('no smoothing data in the file; UE will import it faceted')
    for entry in report['smoothing']:
        if entry['mapping'] != 'ByEdge':
            problems.append(f'smoothing is written {entry["mapping"]}, not ByEdge')
    written_sharp = sum(entry['sharp'] for entry in report['smoothing'])
    report['sharp_edges'] = {'written': written_sharp, 'allowed': allow_sharp}
    if written_sharp > allow_sharp:
        problems.append(f'{written_sharp} edges written sharp, {allow_sharp} expected from '
                        'open or non-manifold geometry')
    report['bind_poses'] = data['bind_poses']
    report['clusters'] = {'total': len(data['cluster_sizes']),
                          'empty': int(sum(1 for n in data['cluster_sizes'] if n == 0))}
    report['morph_targets'] = data['shapes']
    written = {}
    for name, entry in data['deltas'].items():
        size = (np.linalg.norm(entry['deltas'], axis=1) if len(entry.get('deltas', ()))
                else np.zeros(0))
        real = size > 1e-3
        moved = (entry['indices'][real] if 'indices' in entry and len(entry['indices']) == len(size)
                 else np.flatnonzero(real))
        written[name] = {'vertices': int(real.sum()), 'written_rows': len(size),
                         'max_cm': round(float(size.max()), 4) if len(size) else 0.0,
                         'mean_cm': round(float(size[real].mean()), 4) if real.any() else 0.0,
                         'indices': sorted(int(i) for i in moved)}
    report['morph_deltas'] = {name: {k: v for k, v in entry.items() if k != 'indices'}
                              for name, entry in written.items()}
    for name, expected in (shapes or {}).items():
        actual = written.get(name)
        if actual is None:
            problems.append(f'morph {name} is missing from the file')
            continue
        if abs(actual['max_cm'] - expected['max_cm']) > max(.05, .02 * expected['max_cm']):
            problems.append(f'morph {name} writes a {actual["max_cm"]} cm delta where Blender '
                            f'has {expected["max_cm"]} cm')
        # The region, in the only terms the file carries: which vertices moved. Every vertex
        # Blender moved has to be in the file, and the file must not have spread beyond them.
        wanted, got = set(expected.get('indices', ())), set(actual['indices'])
        if wanted:
            missing, extra = wanted - got, got - wanted
            report['morph_deltas'][name]['missing_vertices'] = len(missing)
            report['morph_deltas'][name]['extra_vertices'] = len(extra)
            if missing:
                problems.append(f'morph {name} is missing {len(missing)} of the vertices '
                                'Blender moves')
            if len(extra) > max(8, .5 * len(wanted)):
                problems.append(f'morph {name} moves {len(extra)} vertices Blender does not')
    report['checks']['bind_pose_is_rest_pose'] = compared > 0 and worst <= tolerance
    if compared and worst > tolerance:
        problems.append(f'bind pose differs from rest pose by {worst:.4f}')
    report['problems'] = problems
    return report


def prune_empty_groups(meshes):
    """Drop vertex groups a mesh does not actually use, before the exporter makes clusters.

    Blender writes one skin cluster per vertex group per mesh whether or not the group holds a
    weight, so the eyes and the brows - which ride the head bone alone - shipped 87 empty
    clusters each. UE reads those as bind poses it cannot resolve and falls back to the time
    zero pose, which is the warning the lead saw on import.
    """
    dropped = {}
    for mesh in meshes:
        used = {group.group for vertex in mesh.data.vertices for group in vertex.groups
                if group.weight > 0.0}
        empties = [group for group in mesh.vertex_groups if group.index not in used]
        dropped[mesh.name] = len(empties)
        for group in empties:
            mesh.vertex_groups.remove(group)
    return dropped


def join_for_export(meshes):
    """Join the head-riding meshes into the body, so the file carries one skinned mesh.

    Blender writes a skin cluster for every bone on every mesh whether or not that mesh uses
    it, and a bind pose per mesh. Three meshes therefore ship 264 clusters of which 183 are
    empty, and UE reports bind poses it cannot resolve and rebinds from the time zero pose.
    One mesh brings that to 88 and 7. UE merges them into one skeletal mesh regardless; this
    only changes what it has to reconcile on the way in.
    """
    body, extras = meshes[0], [m for m in meshes[1:]]
    if not extras:
        return body, {}
    bpy.ops.object.select_all(action='DESELECT')
    for mesh in extras:
        mesh.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    counts = {mesh.name: len(mesh.data.vertices) for mesh in extras}
    bpy.ops.object.join()
    return body, counts


def export_fbx(path, armature, meshes, renamed=None, shapes=None, allow_sharp=0):
    """Export in centimetres with unit scale on every bone, then verify the written file."""
    pruned = prune_empty_groups(meshes)
    to_centimetres(armature, meshes)
    bpy.ops.object.select_all(action='DESELECT')
    armature.select_set(True)
    for mesh in meshes:
        mesh.select_set(True)
    bpy.context.view_layer.objects.active = armature
    settings = {
        'use_selection': True, 'object_types': {'ARMATURE', 'MESH'}, 'add_leaf_bones': False,
        'primary_bone_axis': 'Y', 'secondary_bone_axis': 'X', 'use_armature_deform_only': False,
        # EDGE, not FACE: UE builds its smoothing groups from edge sharpness, and a per-face
        # flag left the v2 body faceted in PIE even with every polygon marked smooth.
        'bake_anim': False, 'mesh_smooth_type': 'EDGE', 'use_mesh_modifiers': False,
        # The data and the scene unit are already centimetres, so nothing is scaled on the way out.
        'global_scale': 1.0, 'apply_unit_scale': True, 'apply_scale_options': 'FBX_SCALE_NONE',
        'axis_forward': '-Z', 'axis_up': 'Y', 'use_triangles': False, 'path_mode': 'AUTO'}
    bpy.ops.export_scene.fbx(filepath=str(path), **settings)
    out = {k: (sorted(v) if isinstance(v, set) else v) for k, v in settings.items()}
    out['materials_renamed'] = renamed or {}
    out['empty_groups_pruned'] = pruned
    out['verify'] = verify_fbx(path, shapes=shapes, allow_sharp=allow_sharp)
    return out


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    OUT.mkdir(parents=True, exist_ok=True)
    base = select_base(options)
    scene, quinn_armature, quinn_mesh, imported, fitted = open_base()
    rest = quinn_rest(quinn_armature)
    rolls = rolls_of(quinn_armature)
    quinn_points = world_points(quinn_mesh)
    body = bpy.data.objects[MESHES[0]]
    eyes = [bpy.data.objects[name] for name in MESHES[1:]]
    points = world_points(body)
    # The operator's own edit first, so the fit, the bake and every gate see it. It needs the
    # arm root to know where the trunk stops, so the landmarks are measured before and after.
    slid = (apply_sliders(body, float(points[:, 2].max()), measure(points)['arm_root_x'])
            if BASE['sliders'] else {})
    points = world_points(body)
    marks = measure(points)
    # The girdle is reshaped before anything is fitted to her, so the joints, the bake, the
    # weights and every gate downstream see the shape the operator is judging.
    reshaped = ({} if '--no-reshape' in options or not BASE['reshape'] else reshape_shoulders(
        body, marks,
        float(options[options.index('--drop') + 1]) if '--drop' in options else 1.6,
        float(options[options.index('--fill') + 1]) if '--fill' in options else FILL_TARGET_CM))
    if '--save-tpose' in options:
        bpy.ops.wm.save_as_mainfile(
            filepath=str(Path(options[options.index('--save-tpose') + 1]).resolve()))
    points = world_points(body)
    marks = measure(points)
    mode = options[options.index('--rig-mode') + 1] if '--rig-mode' in options else BASE['rig_mode']
    transfer, wrapped = {}, None
    if mode == 'transfer':
        # Quinn's own rig, carried over: pose him onto her arms, scale him to her height, wrap
        # his body onto hers, and take the joints the wrap leaves behind.
        # Her own fit runs first, before Quinn is posed or scaled, because the hands come from
        # it and because place_joints reads his mesh in its downloaded state.
        fitted_joints, _ = place_joints(rest, points, marks, quinn_mesh, quinn_points)
        scaled = tr.scale_onto(quinn_armature, quinn_mesh, marks['height'])
        # The operator's own joints are the pose targets, so his weights are projected around
        # the joints she ships with rather than around the ones the wrap happened to leave.
        posed = tr.pose_to_her(quinn_armature, [quinn_mesh],
                               tr.with_points(tr.her_directions(marks), points),
                               targets=tr.operator_targets(OVERRIDES))
        was, now, wrap = tr.wrap_onto(quinn_mesh, body)
        joints, carried = tr.carry_joints(quinn_armature, was, now)
        transfer = {'posed_degrees': posed, 'scale': scaled, 'wrap': wrap,
                    'hands_from_fit_cm': tr.keep_fitted_hands(
                        joints, fitted_joints, placed=set(tr.operator_targets(OVERRIDES))),
                    'midline_flattened_cm': tr.flatten_midline(joints),
                    'joint_shift_cm': {k: v for k, v in sorted(carried.items())[:6]},
                    'joint_shift_max_cm': round(max(carried.values()), 3)}
        wrapped = quinn_mesh
    else:
        joints, _ = place_joints(rest, points, marks, quinn_mesh, quinn_points)
    # --prefit moves a fitted joint before the A-pose is baked, so the arm is swung about the
    # new pivot rather than having the pivot moved out from under it afterwards. Same file
    # format as the overrides; for testing placements, never for the shipped build.
    prefit = {}
    if '--prefit' in options:
        prefit = json.loads(Path(options[options.index('--prefit') + 1]).read_text())['overrides']
        for name, entry in prefit.items():
            joints[name] = np.array(entry['after_m']) * 100
    before_fix = {k: v.round(3).tolist() for k, v in joints.items()}
    pushed = push_inside(joints, rest, points, body.data)
    mirror_joints(joints)
    for obj in imported:
        if obj is not wrapped:
            bpy.data.objects.remove(obj, do_unlink=True)
    armature = build_armature(scene, rest, joints)
    axes_mode = options[options.index('--axes') + 1] if '--axes' in options else 'chain'
    (copy_axes if axes_mode == 'quinn' else fit_axes)(armature, rolls, rest)
    undeformable = mark_deform(armature)
    if mode == 'transfer':
        transfer['weights'] = tr.transfer_weights(wrapped, body)
        transfer['gaps'] = tr.fill_gaps(body)
        for eye in eyes:
            for group in list(eye.vertex_groups):
                eye.vertex_groups.remove(group)
            eye.vertex_groups.new(name='head').add(range(len(eye.data.vertices)), 1.0, 'REPLACE')
            eye.parent = armature
            eye.modifiers.new('Armature', 'ARMATURE').object = armature
        body.parent = armature
        body.modifiers.new('Armature', 'ARMATURE').object = armature
    else:
        skin(armature, body, eyes)
    # The bind is her own mesh: the bake may move the arm and the deltoid and nothing else.
    if BASE['bake_apose']:
        share, arm_mask, bake_stats = bake_weights(armature, body, marks['armpit_z'])
        turned = apose(armature, rest, [body, *eyes])
    else:
        # Nothing is carried anywhere: the mesh is bound in the pose it was downloaded in.
        share = np.zeros(len(points))
        arm_mask = np.zeros(len(points), bool)
        turned, bake_stats = {}, {'skipped': 'base is already A-posed'}
        clean_weights(body, points)
    bake = bake_report(points, world_points(body), share, arm_mask, float(points[:, 2].max()))
    bake['weights'] = bake_stats
    bake['bones_rotated'] = turned
    copy_axes(armature, rolls, rest)
    # --overrides points the build at a different joint file, for testing placements without
    # touching the operator's own. The shipped build always reads theirs.
    override_file = (Path(options[options.index('--overrides') + 1])
                     if '--overrides' in options else OVERRIDES)
    overrides = apply_overrides(armature, rest, override_file)
    placed = {name for name in overrides if name.startswith(FINGERS)}
    # Both centring passes are about rescuing a fitted joint, so by default Quinn's carried
    # joints are left exactly where his body put them. --centre-limbs overrides that.
    centring = mode != 'transfer' or '--centre-limbs' in options
    fingers = centre_fingers(armature, body, skip=placed) if centring else {}
    limbs = (centre_limb_joints(armature, body, skip=set(overrides)) if centring else {})
    mirror_bones(armature)
    axes = ({} if axes_mode == 'quinn' else fit_axes(armature, rolls, rest))
    if axes_mode == 'quinn':
        copy_axes(armature, rolls, rest)
    # Weights are fitted after the overrides, on the posed mesh, so they match the joints shipped.
    if mode != 'transfer':
        reskin(armature, body, eyes)
    # --no-finger-weights keeps the raw automatic weighting, for A/B against the chain rebuild.
    # The one addition on top of the transfer, and the gate that forced it: projecting his
    # gloved hand onto her bare one left her index finger holding a single vertex and her
    # metacarpals holding the rest, so the finger chains are rebuilt from the bone geometry.
    rebuilt = ({} if '--no-finger-weights' in options else rebuild_finger_weights(
        armature, body, blend=float(options[options.index('--finger-blend') + 1])
        if '--finger-blend' in options else .35))
    shoulders = ({} if mode == 'transfer' or '--no-shoulder-weights' in options
                 else rebuild_shoulder_weights(
        armature, body,
        float(options[options.index('--shoulder-blend') + 1]) if '--shoulder-blend' in options
        else 2.0,
        float(options[options.index('--shoulder-offset') + 1]) if '--shoulder-offset' in options
        else SHOULDER_OFFSET))
    torso = ({} if mode == 'transfer' or '--no-torso-weights' in options
             else rebuild_torso_weights(armature, body))
    clavicles = ({} if '--no-torso-weights' in options or
                 (mode == 'transfer' and '--cap-clavicles' not in options)
                 else cap_clavicles(armature, body))
    smoothing = (BASE['smoothing'] or '--smooth-weights' in options) \
        and '--no-weight-smoothing' not in options
    # The finger chains and the arm boundary are both deliberate, and both lose their point
    # if they are averaged: the fingers thinned 7% on flexion the first time they were not
    # protected here.
    keep = set(torso.get('released_set', ())) | set(rebuilt.get('rebuilt_set', ()))
    smoothed = (smooth_joint_weights(body, keep) if smoothing else {})
    stats = clean_weights(body, world_points(body))
    stats['smoothing'] = smoothed
    stats['fingers'] = {k: v for k, v in rebuilt.items() if k != 'rebuilt_set'}
    stats['shoulders'] = shoulders
    stats['torso'] = {k: v for k, v in torso.items() if k != 'released_set'}
    stats['clavicles'] = clavicles
    # Anything the fit, the bake and the centring have still left outside her, walked back in.
    settled = settle_inside(armature, body, skip=set(overrides))
    if settled:
        reskin(armature, body, eyes)
        rebuilt = ({} if '--no-finger-weights' in options
                   else rebuild_finger_weights(armature, body))
        shoulders = ({} if '--no-shoulder-weights' in options
                     else rebuild_shoulder_weights(armature, body))
        torso = ({} if '--no-torso-weights' in options else rebuild_torso_weights(armature, body))
        clavicles = ({} if '--no-torso-weights' in options else cap_clavicles(armature, body))
        keep = set(torso.get('released_set', ())) | set(rebuilt.get('rebuilt_set', ()))
        smoothed = (smooth_joint_weights(body, keep) if smoothing else {})
        stats = clean_weights(body, world_points(body))
        stats.update({'fingers': {k: v for k, v in rebuilt.items() if k != 'rebuilt_set'},
                      'shoulders': shoulders,
                      'torso': {k: v for k, v in torso.items() if k != 'released_set'},
                      'clavicles': clavicles, 'smoothing': smoothed})
    report_settled = settled
    final = {b.name: (np.array(b.head_local) * 100).round(3).tolist() for b in armature.data.bones}
    depths = inside_report(armature, body)
    outside = sorted(name for name, entry in depths.items() if entry['state'] == 'outside')
    report = {'bones': len(armature.data.bones), 'root_bone_from_object': armature.name,
              'base': base, 'rig_mode': mode, 'axes_mode': axes_mode,
              'axes_turned_degrees': axes, 'transfer': transfer, 'source_fit': fitted, 'bake': bake, 'reshape': reshaped,
              'sliders': slid, 'settled_inside': report_settled,
              'landmarks': {k: (round(v, 3) if isinstance(v, float) else v) for k, v in marks.items()},
              'undeformable': undeformable, 'weights': stats, 'apose_degrees': turned,
              'operator_overrides': overrides, 'finger_centring': fingers,
              'limb_centring': limbs,
              'finger_centring_skipped': sorted(placed), 'overrides_file': override_file.name,
              'overrides_sha256': (hashlib.sha256(override_file.read_bytes()).hexdigest()
                                   if override_file.exists() else None),
              'height_cm': round(float(world_points(body)[:, 2].max()), 3),
              'joints_before_inside_fix_cm': before_fix, 'moved_inside': pushed,
              'joint_depth_cm': depths, 'joints_outside': outside}
    # With no bake, every vertex of the bind must be the source vertex, arms and hands
    # included - the whole point of binding a mesh in the pose it was modelled in.
    limit = .05 if BASE['bake_apose'] else 1e-4
    worst = max(entry['max_cm'] for entry in bake['regions'].values()) \
        if not BASE['bake_apose'] else bake['regions']['pinned']['max_cm']
    if worst > limit:
        (OUT / 'rig-report.json').write_text(json.dumps(report, indent=2) + '\n')
        raise SystemExit(f'blocked: the bind differs from the source by {worst} cm, '
                         f'limit {limit}')
    if outside:
        (OUT / 'rig-report.json').write_text(json.dumps(report, indent=2) + '\n')
        # --allow-outside is for testing a placement that the rig would otherwise refuse, so the
        # damage can be looked at rather than argued about. Never for the shipped build.
        message = f'blocked: {len(outside)} deforming joints outside the mesh: {outside}'
        if '--allow-outside' not in options:
            raise SystemExit(message)
        print('WARNING', message, flush=True)

    (OUT / 'joints.json').write_text(json.dumps(
        {'source': {'blend': SOURCE.name, 'sha256': SOURCE_SHA,
                    'quinn_fbx': QUINN.name, 'quinn_sha256': QUINN_SHA},
         'convention': 'UE: centimetres, Z up, figure faces -Y, her left on +X, soles at z=0',
         'joints_cm': final, 'landmarks_cm': marks}, indent=2) + '\n')
    # Renamed and smoothed before saving, so the blend and the FBX agree on both.
    renamed = name_materials([body, *eyes])
    report['smoothing_cleared'] = smooth_surfaces([body, *eyes])
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'AME-rigged.blend'))
    # Export last: it scales the scene to centimetres, which must not reach the saved blend.
    allow_sharp = open_edges([body, *eyes])
    if BASE['join_for_export']:
        body, joined = join_for_export([body, *eyes])
        eyes, report['joined_for_export'] = [], joined
    report['export'] = export_fbx(OUT / 'ue/AME_Body.fbx', armature, [body, *eyes], renamed,
                                  allow_sharp=allow_sharp)
    (OUT / 'rig-report.json').write_text(json.dumps(report, indent=2) + '\n')
    verify = report['export']['verify']
    if verify['problems']:
        raise SystemExit('blocked: exported FBX failed verification: ' + '; '.join(verify['problems']))
    print('RIG', json.dumps({k: report[k] for k in ('bones', 'weights', 'height_cm')}), flush=True)
    print('FBX', json.dumps({'unit_scale': verify['unit_scale_factor'],
                             'pelvis_cm': verify['pelvis_translation_cm'],
                             'checks': verify['checks'],
                             'bind_vs_rest': verify['bind_vs_rest']}), flush=True)



# Six-way ray parity decides inside/outside: a nearest-surface normal test flips at concavities
# such as the armpit and the lip seam, which is exactly where these joints sit.
AXES = ((1., 0., 0.), (-1., 0., 0.), (0., 1., 0.), (0., -1., 0.), (0., 0., 1.), (0., 0., -1.))
FINGERS = ('thumb', 'index', 'middle', 'ring', 'pinky')


def body_bvh(points, mesh):
    from mathutils.bvhtree import BVHTree
    return BVHTree.FromPolygons([Vector(p) for p in points],
                                [list(polygon.vertices) for polygon in mesh.polygons])


def joint_state(bvh, point):
    """Where a point sits: in her flesh, in an interior cavity, or in open air outside her.

    Parity alone cannot tell a cavity from open air - both cross the surface an even number of
    times - and her base mesh has an interior mouth and nasal bag, which is exactly why the head
    joint read as outside while looking perfectly placed. A point her body encloses crosses a
    surface in every direction; one in open air escapes in at least one.
    """
    probe = Vector(point)
    crossings = []
    for axis in AXES:
        direction = Vector(axis)
        origin, count = probe + direction * 1e-4, 0
        while True:
            hit = bvh.ray_cast(origin, direction)
            if hit[0] is None:
                break
            count += 1
            origin = hit[0] + direction * 1e-4
        crossings.append(count)
    distance = bvh.find_nearest(probe)[3]
    if sum(count % 2 for count in crossings) >= 4:
        return 'flesh', distance
    return ('cavity' if min(crossings) >= 1 else 'outside'), distance


def limb_axis(name, rest, joints, children):
    """The direction this bone's limb runs: to its only child, else away from its parent."""
    kids = [k for k in children.get(name, ()) if k not in rf.IK_BONES]
    if len(kids) == 1:
        direction = joints[kids[0]] - joints[name]
    elif rest[name]['parent']:
        direction = joints[name] - joints[rest[name]['parent']]
    elif kids:
        direction = joints[min(kids)] - joints[name]
    else:
        direction = np.array([0., 0., 1.])
    return direction if np.linalg.norm(direction) > 1e-6 else np.array([0., 0., 1.])


def push_inside(joints, rest, points, mesh, margin=.25):
    """Pull every deforming joint onto its limb's axis until it sits inside her.

    The arm similarity carries Quinn's own elbow offset from his shoulder-to-wrist chord across
    to her, and his arm is bent where her T-pose arm is straight, so her elbow lands beside the
    forearm rather than in it. Recentring on the limb's own surface ring fixes that generically,
    for the fingers as well, without disturbing joints that are already well inside.
    """
    bvh = body_bvh(points, mesh)
    children = {}
    for name, entry in rest.items():
        if entry['parent']:
            children.setdefault(entry['parent'], []).append(name)
    moved = {}
    for name in rest:
        if name in rf.IK_BONES:
            continue
        start = joints[name].copy()
        state, before = joint_state(bvh, start)
        # A joint the body encloses is left alone: it deforms no differently, and for the head it
        # is also the position the reference skeleton puts it in.
        if state == 'cavity' or (state == 'flesh' and before >= margin):
            continue
        finger = name.startswith(FINGERS)
        radius, span = (1.1, 1.1) if finger else (4.5, 3.0)
        # Iterated: a joint that starts well off the limb only sees the near side of the surface
        # ring, so one pass lands short of the axis. Three passes converge on it.
        for _ in range(3):
            joints[name] = rf.axis_centre(points, joints[name],
                                          limb_axis(name, rest, joints, children), radius, span)
        state_now, depth_now = joint_state(bvh, joints[name])
        if state_now != 'flesh' or depth_now < margin:
            # Still on or beyond the surface: step straight in from the nearest point. The step is
            # small enough not to punch out the far side of a finger, which is barely 1 cm thick.
            location, normal = bvh.find_nearest(Vector(joints[name]))[:2]
            joints[name] = np.array(location - normal * margin * 2)
        after_state, after = joint_state(bvh, joints[name])
        moved[name] = {'before': start.round(3).tolist(), 'after': joints[name].round(3).tolist(),
                       'was': state, 'depth_before_cm': round(before, 3),
                       'now': after_state, 'depth_after_cm': round(after, 3)}
    return moved


def apply_overrides(armature, rest, path):
    """The operator's hand-placed joint heads, taken as authoritative over the fit.

    They are measured in the delivered blend, which is already A-posed, so they are applied after
    the bake rather than to the T-pose fit - substituting posed coordinates into the T-pose joints
    would land somewhere else once the direction-match rotations were recomputed. Moving a head at
    rest cannot deform the mesh (pose equals rest, so the modifier is identity), but it does
    invalidate weights fitted to the old position, which is why the caller re-skins afterwards.
    """
    if not path.exists():
        return {}
    record = json.loads(path.read_text())
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones, applied = armature.data.edit_bones, {}
    for name, entry in record['overrides'].items():
        applied[name] = {'fit_cm': (np.array(bones[name].head) * 100).round(3).tolist(),
                         'operator_cm': (np.array(entry['after_m']) * 100).round(3).tolist(),
                         'file_before_cm': (np.array(entry['before_m']) * 100).round(3).tolist()}
        bones[name].head = Vector(entry['after_m'])
    # Anything that rides a segment the operator moved is re-spaced at the fraction Quinn gives
    # it, so nothing is left stranded off its bone.
    def respace(name, start, end):
        head = np.array(bones[start].head)
        span = np.array(bones[end].head) - head
        origin, far = rest[start]['head'], rest[end]['head']
        fraction = (np.linalg.norm(rest[name]['head'] - origin) /
                    max(float(np.linalg.norm(far - origin)), 1e-9))
        bones[name].head = Vector(head + fraction * span)
        applied.setdefault('_respaced', []).append(name)

    for label in ('l', 'r'):
        for stem, start, end in TWIST_SPANS:
            for index in ('01', '02'):
                respace(f'{stem}_{index}_{label}', f'{start}_{label}', f'{end}_{label}')
    for name, start, end in SPINE_SPANS:
        respace(name, start, end)
    for follower, driver in IK_FOLLOW.items():
        bones[follower].head = Vector(bones[driver].head)
        applied.setdefault('_followed', []).append(follower)
    bpy.ops.object.mode_set(mode='OBJECT')
    return applied


def reskin(armature, body, eyes):
    """Drop the bind used to carry the A-pose and weight her again against the final joints."""
    for obj in (body, *eyes):
        for modifier in list(obj.modifiers):
            obj.modifiers.remove(modifier)
        for group in list(obj.vertex_groups):
            obj.vertex_groups.remove(group)
    skin(armature, body, eyes)


def mirror_joints(joints):
    """Force the two sides to exact mirrors of each other's average.

    The inside fix runs per side against a mesh whose thumbs are not quite symmetric, so it can
    leave the skeleton lopsided by a few millimetres even though the weights are symmetrised.
    """
    for name in list(joints):
        partner = rf.mirror_name(name)
        if not name.endswith('_l') or partner not in joints:
            continue
        average = (joints[name] + joints[partner] * [-1.0, 1.0, 1.0]) / 2
        joints[name], joints[partner] = average, average * [-1.0, 1.0, 1.0]


def inside_report(armature, body):
    """Depth of every deforming joint inside the final posed mesh, for the build to gate on."""
    evaluated = body.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    points = np.array([body.matrix_world @ vertex.co for vertex in evaluated.vertices]) * 100
    bvh = body_bvh(points, evaluated)
    table = {}
    for bone in armature.data.bones:
        if bone.use_deform:
            state, distance = joint_state(bvh, np.array(armature.matrix_world @ bone.head_local) * 100)
            table[bone.name] = {'state': state, 'distance_cm': round(distance, 3)}
    body.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh_clear()
    return table



# Twist bones ride the segment between these two joints, and are re-spaced whenever either end
# is overridden. Covers the legs as well as the arms: the operator has now moved thigh and foot.
TWIST_SPANS = (('upperarm_twist', 'upperarm', 'lowerarm'), ('lowerarm_twist', 'lowerarm', 'hand'),
               ('thigh_twist', 'thigh', 'calf'), ('calf_twist', 'calf', 'foot'))
# spine_02 and spine_04 carry no operator marker, so they are held at the fraction the fit gave
# them between their neighbours rather than left behind when those neighbours move.
SPINE_SPANS = (('spine_02', 'spine_01', 'spine_03'), ('spine_04', 'spine_03', 'spine_05'))
# UE drives these from the bone they shadow; they must not be left behind either.
IK_FOLLOW = {'ik_foot_l': 'foot_l', 'ik_foot_r': 'foot_r', 'ik_hand_l': 'hand_l',
             'ik_hand_r': 'hand_r', 'ik_hand_gun': 'hand_r'}


def deepest_in_plane(bvh, joint, direction, reach=.8, rings=4, spokes=12):
    """The most deeply buried point in the disc perpendicular to the limb through this joint.

    This is the finger's medial axis. Unlike the centroid of nearby vertices it cannot be pulled
    off centre when the far side of a 1 cm-thick finger gets assigned to the finger beside it,
    which is what put two joints on the skin when centring was done from vertices alone.
    """
    direction = np.asarray(direction, float)
    direction = direction / max(float(np.linalg.norm(direction)), 1e-9)
    helper = np.array([0., 0., 1.]) if abs(direction[2]) < .9 else np.array([1., 0., 0.])
    first = np.cross(direction, helper)
    first /= max(float(np.linalg.norm(first)), 1e-9)
    second = np.cross(direction, first)

    def depth_at(point):
        state, distance = joint_state(bvh, point)
        return distance if state == 'flesh' else -distance

    best, where = depth_at(joint), np.asarray(joint, float)
    for ring in range(1, rings + 1):
        radius = reach * ring / rings
        for spoke in range(spokes):
            angle = 2 * np.pi * spoke / spokes
            candidate = joint + radius * (np.cos(angle) * first + np.sin(angle) * second)
            depth = depth_at(candidate)
            if depth > best:
                best, where = depth, candidate
    return where, best


def finger_chains(bones, label):
    """Each finger's joint names and its polyline, with the tip extrapolated past the last joint."""
    out = {}
    for finger in FINGERS:
        stems = ([] if finger == 'thumb' else [f'{finger}_metacarpal_{label}'])
        stems += [f'{finger}_{index}_{label}' for index in ('01', '02', '03')]
        heads = [np.array(bones[stem].head) * 100 for stem in stems]
        out[finger] = (stems, [*heads, heads[-1] + (heads[-1] - heads[-2])])
    return out


def centre_fingers(armature, body, skip=()):
    """Put every finger joint on its finger's own line, at the nearest knuckle ring.

    The hand similarity places the chain by matching Quinn's wrist/tip/thumb frame, which gets
    the fingers roughly right but leaves each joint off the finger's own centre line - what the
    operator saw as "not centered in the fingers thickness".

    Joints are fixed tip-first so each one can lean on the corrected joint beyond it, and the two
    families are treated differently because the geometry differs:

    Each joint slides along its finger onto its crease ring and then moves to that ring's
    centroid, which on a tube of quads is the finger's own axis. Two things this deliberately
    does not do, both tried and measured first: snapping to the deepest point of the local
    cross-section instead drags a knuckle a centimetre back into the palm, where the flesh is
    thickest; and taking the ring centroid unguarded puts a joint on the skin wherever two
    fingers touch and the ring comes back partial.

    Metacarpals are left alone: they are already 0.8-1.4 cm inside the palm, and the operator
    asked only that they stay sensible.

    ``skip`` names bones the operator has placed by hand; they are authoritative and are left
    exactly where they are. The pass still runs on the rest, so a joint the operator reviewed and
    kept stays at the position they reviewed instead of reverting to the raw fit.
    """
    points = world_points(body)
    bvh = body_bvh(points, body.data)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones = armature.data.edit_bones
    report = {}
    for label in ('l', 'r'):
        chains = finger_chains(bones, label)
        owner, distance = rf.nearest_chain(points, [chain for _, chain in chains.values()])
        for index, (stems, chain) in enumerate(chains.values()):
            own = points[(owner == index) & (distance < 2.2)]
            if len(own) < 12:
                continue
            for position in reversed(range(len(stems))):
                stem = stems[position]
                if stem.endswith(('metacarpal_l', 'metacarpal_r')) or stem in skip:
                    continue
                joint = np.array(bones[stem].head) * 100
                ahead = (np.array(bones[stems[position + 1]].head) * 100
                         if position + 1 < len(stems) else chain[-1])
                behind = (np.array(bones[stems[position - 1]].head) * 100 if position
                          else np.array(bones[f'hand_{label}'].head) * 100)
                direction = ahead - behind
                unit = direction / max(float(np.linalg.norm(direction)), 1e-9)
                before = rf.centring_offset(own, joint, direction)
                # Slide along the finger onto its crease ring, then take that ring's centroid as
                # the target: on a tube of quads the ring's centroid is the finger's own axis.
                slide = rf.ring_offset(own, joint, direction)
                band = own[np.abs((own - joint) @ unit - slide) < .25]
                target = band.mean(axis=0) if len(band) >= 4 else joint + unit * slide
                # Take as much of that correction as stays safely inside her. Where two fingers
                # touch, the far side of a 1 cm-thick finger can be assigned to its neighbour and
                # the ring comes back partial, which puts its centroid out on the skin; without
                # this guard that is worse than the off-centre position it replaced.
                scored = []
                for fraction in (1.0, .8, .6, .4, .2, 0.0):
                    point = joint + (target - joint) * fraction
                    state, distance = joint_state(bvh, point)
                    scored.append((fraction, point, distance if state == 'flesh' else -distance))
                deep = [option for option in scored if option[2] >= .3]
                # The largest correction that still sits 3 mm inside; failing that, the deepest.
                _, moved, depth = (max(deep, key=lambda option: option[0]) if deep
                                   else max(scored, key=lambda option: option[2]))
                bones[stem].head = Vector(moved / 100)
                report[stem] = {'before_cm': joint.round(3).tolist(), 'slide_cm': round(slide, 3),
                                'after_cm': np.asarray(moved).round(3).tolist(),
                                'depth_after_cm': round(depth, 3),
                                'centring_before_cm': round(before, 3),
                                'centring_after_cm': round(rf.centring_offset(own, moved, direction), 3),
                                'moved_cm': round(float(np.linalg.norm(moved - joint)), 3)}
    bpy.ops.object.mode_set(mode='OBJECT')
    return report


def rebuild_finger_weights(armature, body, radius=1.6, blend=.35):
    """Replace automatic weights on the fingers with weights from each finger's own chain.

    Automatic weighting does two things here that the operator can see. It gives a finger
    influence from the finger beside it, so the two are dragged together as they curl and
    interpenetrate; and it shares each joint across most of a segment, which is what thins the
    proximal phalanx when it flexes, because linear blend skinning collapses whatever it averages.

    Both are replaced by position along the finger's own chain: a vertex in the body of a segment
    belongs wholly to that segment's bone, only a 3.5 mm band at each joint is shared, and no
    neighbouring finger's bone can reach it at all. Vertices that are not on any finger lose
    their phalanx influence entirely, which is what stops the palm being pulled in with the fist.
    """
    points = world_points(body)
    chains, stems = [], []
    for label in ('l', 'r'):
        for finger in FINGERS:
            names = [f'hand_{label}'] if finger == 'thumb' else [f'{finger}_metacarpal_{label}']
            names += [f'{finger}_{joint}_{label}' for joint in ('01', '02', '03')]
            heads = [np.array(armature.matrix_world @ armature.data.bones[n].head_local) * 100
                     for n in names]
            chains.append([*heads, heads[-1] + (heads[-1] - heads[-2])])
            stems.append(names)
    owner, distance = rf.nearest_chain(points, chains)
    weights = read_weights(body)
    phalanges = {name for names in stems for name in names[1:]}
    rebuilt = set()
    for index, names in enumerate(stems):
        chain = chains[index]
        mine = np.flatnonzero((owner == index) & (distance < radius))
        if not len(mine):
            continue
        knots = np.concatenate([[0.0], np.cumsum(
            [float(np.linalg.norm(end - start)) for start, end in itertools.pairwise(chain)])])
        arc, _ = rf.chain_arc(points[mine], chain)
        table = rf.chain_weights(arc, knots, blend)
        for row, vertex in enumerate(mine):
            if arc[row] < knots[1] - blend:
                continue          # still in the palm; leave the metacarpal weighting alone
            weights[vertex] = {names[column]: float(table[row, column])
                               for column in range(len(names)) if table[row, column] > 1e-4}
            rebuilt.add(int(vertex))
    rescued = 0
    for vertex, entries in weights.items():
        if vertex in rebuilt:
            continue
        kept = {bone: value for bone, value in entries.items() if bone not in phalanges}
        if kept:
            weights[vertex] = kept
            continue
        # Held only by phalanges yet owned by no finger: between two fingers, or just outside the
        # radius. Stripping alone would leave it unweighted, so it joins the chain nearest it.
        index = int(owner[vertex])
        chain, names = chains[index], stems[index]
        knots = np.concatenate([[0.0], np.cumsum(
            [float(np.linalg.norm(end - start)) for start, end in itertools.pairwise(chain)])])
        arc, _ = rf.chain_arc(points[vertex][None, :], chain)
        row = rf.chain_weights(arc, knots, blend)[0]
        weights[vertex] = {names[column]: float(row[column])
                           for column in range(len(names)) if row[column] > 1e-4}
        rescued += 1
    write_weights(body, weights)
    return {'rebuilt_vertices': len(rebuilt), 'rescued_vertices': rescued,
            'blend_cm': blend, 'radius_cm': radius, 'rebuilt_set': sorted(rebuilt)}


# How far outboard of the shoulder joint the arm/clavicle split sits. The patch above was
# written for a bind the bake had distorted, and on the corrected bind it was what held the
# shoulder top level while the arm dropped - the box corner the operator saw. Moving the split
# 4 cm out gives the cap back to the arm and rounds the corner, and the hunch it was added to
# fix does not come back: the cap-drop check reads +0.11 cm here against -1.39 then. Operator
# ruling, round 12.
SHOULDER_OFFSET = 4.0


def rebuild_shoulder_weights(armature, body, blend=2.0, offset=SHOULDER_OFFSET):
    """Hand the shoulder cap back to the clavicle.

    Automatic weighting lets upperarm_l reach up over the acromion to z=150 and inboard to x=7,
    and it leaves the clavicle holding only about 2% of the cap. So when an idle animation brings
    the arm down from the A-pose rest, the trapezius rotates with the arm and the shoulder reads
    hunched and bulky - which is what the operator saw in PIE.

    Each vertex's combined arm-plus-clavicle weight is kept, but split by how far outboard of the
    shoulder joint the vertex lies along the arm's own axis. What the arm bones give up goes to
    the clavicle, which is the bone that should carry the cap and which UE animates anyway.

    ``offset`` slides that split outboard along the arm, so the cap can be handed back to the
    arm by degrees; ``blend`` is how long the hand-over takes. Both are on the command line
    because the right setting is a measurement, not a guess.
    """
    points = world_points(body)
    weights = read_weights(body)
    touched = 0
    for label in ('l', 'r'):
        bones = armature.data.bones
        shoulder = np.array(armature.matrix_world @ bones[f'upperarm_{label}'].head_local) * 100
        elbow = np.array(armature.matrix_world @ bones[f'lowerarm_{label}'].head_local) * 100
        axis = (elbow - shoulder) / max(float(np.linalg.norm(elbow - shoulder)), 1e-9)
        arm_bones = (f'upperarm_{label}', f'upperarm_twist_01_{label}', f'upperarm_twist_02_{label}')
        clavicle = f'clavicle_{label}'
        for vertex, entries in weights.items():
            arm_share = sum(entries.get(bone, 0.0) for bone in arm_bones)
            total = arm_share + entries.get(clavicle, 0.0)
            if total < 1e-6:
                continue
            along = float((points[vertex] - shoulder) @ axis) + offset
            share = float(np.clip((along + blend) / (2 * blend), 0.0, 1.0))
            if arm_share > 1e-9:
                for bone in arm_bones:
                    if bone in entries:
                        entries[bone] *= share * total / arm_share
            elif share * total > 1e-9:
                entries[arm_bones[0]] = share * total
            entries[clavicle] = (1.0 - share) * total
            weights[vertex] = {b: w for b, w in entries.items() if w > 1e-5}
            touched += 1
    write_weights(body, weights)
    return {'vertices_touched': touched, 'blend_cm': blend}


def mirror_bones(armature):
    """Force every sided bone head to the mirrored average of the pair, after per-side edits."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones = armature.data.edit_bones
    for bone in bones:
        partner = rf.mirror_name(bone.name)
        if not bone.name.endswith('_l') or partner not in bones:
            continue
        average = (np.array(bone.head) + np.array(bones[partner].head) * [-1., 1., 1.]) / 2
        bone.head = Vector(average)
        bones[partner].head = Vector(average * [-1., 1., 1.])
    bpy.ops.object.mode_set(mode='OBJECT')


# Each guard bounds one limb: the segment it may reach along, the bones it holds, and the
# trunk bones that take back whatever it has to give up.
# The last two fields are how far back past its own joint the limb may reach, and how much
# slack to add to its fitted radius. The deltoid does sit above the shoulder joint and the
# iliac crest is not part of the thigh, so the arm is given room along the bone and the leg is
# not. Across the bone it is the other way round: the arm hangs clear of the ribs, while the
# thigh is continuous with the hip, and a straight-line radius fit cuts into the front of her
# thigh - so the leg's radius is padded and the overhang does the work there.
GUARDS = (('upperarm_{side}', 'lowerarm_{side}',
           ('upperarm_{side}', 'upperarm_twist_01_{side}', 'upperarm_twist_02_{side}'),
           ('clavicle_{side}', 'spine_05', 'spine_04', 'spine_03'), 6.0, 0.0),
          ('thigh_{side}', 'calf_{side}',
           ('thigh_{side}', 'thigh_twist_01_{side}', 'thigh_twist_02_{side}'),
           ('pelvis', 'spine_01', 'spine_02'), 1.0, 4.0))


def bone_segment(armature, name):
    """A bone's head and tail in world centimetres."""
    bone = armature.data.bones[name]
    return (np.array(armature.matrix_world @ bone.head_local) * 100,
            np.array(armature.matrix_world @ bone.tail_local) * 100)


def rebuild_torso_weights(armature, body, blend=4.0):
    """Keep the trunk off the limb bones.

    Automatic weighting gives upperarm_l real influence as far in as the sternum and as far down
    as the lower rib - up to 0.53 on vertices 10 to 13 cm from the arm's own axis, where the arm
    has a measured radius of 6 cm at the shoulder and under 4 at the elbow - and it gives thigh_l
    a fifth of the waist, 10 cm above the hip joint. Under the in-game idle those vertices turn
    with the limb: the lat and side ribcage fold inward and the hip loses 4% of its girth, so the
    torso no longer holds the proportions it has at rest.

    Each limb's reach is bounded by its own measured capsule. Weight outside it is handed back to
    the bones the vertex already shares with - spine_05 and spine_04 on the ribs, the clavicle on
    the shoulder, the pelvis on the hip - so the trunk keeps its total weight and no seam opens
    at the armpit or the crotch.
    """
    points = world_points(body)
    weights = read_weights(body)
    released, rescued, radii, touched = 0, 0, {}, set()
    # Only the arm's boundary is protected from later smoothing. The lat must not follow the
    # arm, so that edge stays sharp; the hip crest is a joint like any other and wants a
    # gradient, and protecting it is what left a point on the silhouette.
    for label in ('l', 'r'):
        for start, end, stems, takers, overhang, pad in GUARDS:
            root, _ = bone_segment(armature, start.format(side=label))
            tip, _ = bone_segment(armature, end.format(side=label))
            limb = tuple(stem.format(side=label) for stem in stems)
            length = float(np.linalg.norm(tip - root))
            axis = (tip - root) / max(length, 1e-9)
            offsets = points - root
            along = offsets @ axis
            perp = np.linalg.norm(offsets - np.outer(along, axis), axis=1)
            held = np.array([sum(weights[v].get(b, 0.0) for b in limb)
                             for v in range(len(points))])
            radius = tuple(r + pad for r in rf.limb_radius(along, perp, held >= .9, length))
            radii[limb[0]] = radius
            share = rf.capsule_share(points, root, tip, radius, blend, overhang)
            fallback = [name.format(side=label) for name in takers]
            for vertex, entries in weights.items():
                loss = held[vertex] * (1.0 - share[vertex])
                if loss < 1e-4:
                    continue
                for bone in limb:
                    if bone in entries:
                        entries[bone] *= share[vertex]
                keep = {b: w for b, w in entries.items() if b not in limb and w > 1e-6}
                if keep:
                    scale = 1.0 + loss / sum(keep.values())
                    for bone in keep:
                        entries[bone] *= scale
                else:
                    nearest = min(fallback, key=lambda b: float(rf.segment_distance(
                        points[vertex][None], *bone_segment(armature, b))[0]))
                    entries[nearest] = entries.get(nearest, 0.0) + loss
                    rescued += 1
                weights[vertex] = {b: w for b, w in entries.items() if w > 1e-5}
                released += 1
                if limb[0].startswith('upperarm'):
                    touched.add(vertex)
    write_weights(body, weights)
    return {'vertices_released': released, 'vertices_rescued': rescued, 'blend_cm': blend,
            'limb_radius_cm': {k: [round(r, 2) for r in v] for k, v in radii.items()},
            'arm_boundary': len(touched), 'released_set': sorted(touched)}


# How much of a vertex the clavicle may own, and who takes the rest. Quinn never exceeds 0.75
# anywhere on his mesh, and over the trapezius itself - the band 4 to 6 cm above the clavicle
# line - he averages 0.45, which is the figure used here. Ours reached 0.99 there, so the ridge
# rode the clavicle outright. His own trapezius is shared with spine_04 and spine_05, not with
# the neck, which turns four times as far as the clavicle does in this idle.
CLAVICLE_CEILING = .45
CLAVICLE_TAKERS = ('spine_05', 'spine_04')


def cap_clavicles(armature, body, ceiling=CLAVICLE_CEILING, takers=CLAVICLE_TAKERS):
    """Stop the trapezius ridge riding the clavicle outright.

    Automatic weighting gives the ridge 0.99 clavicle, so the small clavicle rotations in the
    in-game idle swing her shoulder line 1.1 cm wider per side - the squared shoulders the
    operator sees. The excess goes to the bones Quinn shares his own trapezius with.
    """
    weights = read_weights(body)
    capped = 0
    for label in ('l', 'r'):
        weights, touched = rf.cap_influence(weights, f'clavicle_{label}', ceiling, takers)
        capped += touched
    write_weights(body, weights)
    return {'vertices_capped': capped, 'ceiling': ceiling, 'takers': list(takers)}


# The bake turns the arm chains and nothing else, so anything weighted to this bone cannot move.
BAKE_PIN = 'spine_05'
# Everything from the shoulder out. The clavicle is deliberately absent: the bake turns it, and
# the trapezius and upper chest must stay exactly where the operator's mesh has them.
BAKE_ARM = ('upperarm', 'upperarm_twist_01', 'upperarm_twist_02', 'lowerarm', 'lowerarm_twist_01',
            'lowerarm_twist_02', 'hand')
# Heights to compare the source against the bake, as fractions of her height: the lats, the
# lower shoulder and the chest, where the old bake did its damage.
BAKE_BANDS = (.70, .72, .74, .76, .78, .80)


def bake_weights(armature, body, armpit_z, blend=3.5, overhang=1.5, crease=4.0,
                 reach=2.0):
    """Weights used only to carry her into the A-pose, replacing the fitted ones for that step.

    The bake deforms the mesh itself, so whatever it gets wrong is in her for good. Skinning the
    bake with the fitted weights pinched her lats about 1 cm per side and pushed the deltoid out
    and forward, and every later measurement compared her against that distorted bind. Here the
    ribcage, lats, chest, back and neck are weighted 1.0 to a bone the bake never turns, so they
    cannot move at all; the arm and the deltoid are carried by the arm's own chain; and a band
    across the shoulder blends the two.

    Two pieces of anatomy the capsule alone cannot see, because in the T-pose the arm axis runs
    horizontally straight out of the torso. Medial of the shoulder joint, only flesh above the
    armpit crease may move - otherwise the capsule reaches down into the lats, which is how they
    were pinched before. And the acromion is part of the shoulder, not the humerus, so the arm
    is given almost no room above its own joint; letting it have 6 cm swung the top of the
    shoulder 5.7 cm outward as the arm came down.
    """
    points = world_points(body)
    weights = read_weights(body)
    share, radii = np.zeros(len(points)), {}
    for label in ('l', 'r'):
        arm_bones = [f'{stem}_{label}' for stem in BAKE_ARM]
        arm_bones += [bone.name for bone in armature.data.bones
                      if bone.name.endswith(f'_{label}') and bone.name.startswith(FINGERS)]
        held = np.array([sum(weights[v].get(b, 0.0) for b in arm_bones)
                         for v in range(len(points))])
        shoulder, _ = bone_segment(armature, f'upperarm_{label}')
        elbow, _ = bone_segment(armature, f'lowerarm_{label}')
        length = float(np.linalg.norm(elbow - shoulder))
        axis = (elbow - shoulder) / max(length, 1e-9)
        along = (points - shoulder) @ axis
        perp = np.linalg.norm(points - shoulder - np.outer(along, axis), axis=1)
        radii[label] = rf.limb_radius(along, perp, held >= .9, length)
        capsule = rf.capsule_share(points, shoulder, elbow, radii[label], blend, overhang)
        sign = 1.0 if label == 'l' else -1.0
        medial = np.clip((shoulder[0] * sign - sign * points[:, 0]) / reach, 0.0, 1.0)
        above = np.clip((points[:, 2] - armpit_z) / crease, 0.0, 1.0)
        mine = rf.bake_share(held, capsule) * np.maximum(above, 1.0 - medial)
        # Each arm may only carry its own side, so the left arm cannot take the right armpit.
        share = np.maximum(share, np.where(sign * points[:, 0] > 0, mine, 0.0))
    # Which vertices the arm owns outright, kept from before the smoothing: the band widths
    # below compare torso against torso, and smoothing alone must not move that line.
    arm_mask = share >= 1 - 1e-6
    neighbours = [[] for _ in range(len(points))]
    for edge in body.data.edges:
        first, second = edge.vertices
        neighbours[first].append(second)
        neighbours[second].append(first)
    share = rf.smooth_field(share, neighbours)
    # The share itself is mirrored before anything is built from it: symmetrising the weights
    # alone leaves a vertex recorded as pinned holding half its partner's arm weight.
    pairs = rf.mirror_pairs(points)
    mirrored = share.copy()
    for index, partner in pairs.items():
        mirrored[index] = (share[index] + share[partner]) / 2
    share = mirrored
    everything = [f'{stem}_{label}' for stem in BAKE_ARM for label in ('l', 'r')]
    everything += [bone.name for bone in armature.data.bones if bone.name.startswith(FINGERS)]
    # A vertex the share hands to the arm but that the fit never gave an arm bone would have
    # nowhere to go, so it is seeded on the upper arm of its own side first.
    for vertex in np.flatnonzero(share > 1e-6):
        if not any(bone in everything for bone in weights[vertex]):
            weights[vertex][f'upperarm_{"l" if points[vertex][0] > 0 else "r"}'] = 1.0
    baked = rf.symmetrise(rf.pin_weights(weights, share, everything, BAKE_PIN), points)
    write_weights(body, baked)
    return share, arm_mask, {'pinned_vertices': int((share <= 1e-6).sum()),
                   'blending_vertices': int(((share > 1e-6) & (share < 1 - 1e-6)).sum()),
                   'arm_vertices': int((share >= 1 - 1e-6).sum()), 'blend_cm': blend,
                   'overhang_cm': overhang, 'crease_cm': crease, 'medial_reach_cm': reach,
                   'arm_radius_cm': {k: [round(r, 2) for r in v] for k, v in radii.items()}}


def bake_report(source, baked, share, arm_mask, height):
    """What the bake moved, by region, and the band widths the operator's mesh must keep."""
    moved = np.linalg.norm(baked - source, axis=1)
    out = {'regions': {}, 'bands': {}}
    for name, mask in (('pinned', share <= 1e-6),
                       ('transition', (share > 1e-6) & (share < 1 - 1e-6)),
                       ('arm', share >= 1 - 1e-6)):
        if not mask.any():
            continue
        out['regions'][name] = {'vertices': int(mask.sum()),
                                'mean_cm': round(float(moved[mask].mean()), 4),
                                'p95_cm': round(float(np.percentile(moved[mask], 95)), 4),
                                'max_cm': round(float(moved[mask].max()), 4)}
    # Bands are measured over everything the arm does not own outright: in the source her arms
    # are horizontal and in the bind they hang, so including them would compare an arm with a rib.
    torso = ~arm_mask
    for fraction in BAKE_BANDS:
        low, high = fraction * height, (fraction + .02) * height
        was = rf.band_half_widths(source[torso], low, high)
        now = rf.band_half_widths(baked[torso], low, high)
        out['bands'][f'{fraction:.2f}H'] = {
            'source_cm': list(was), 'bind_cm': list(now),
            'change_cm': [None if a is None or b is None else round(b - a, 3)
                          for a, b in zip(was, now)]}
    # The three boxes the lead measured the old bake with, so the two reports line up.
    across = np.abs(source[:, 0])
    for name, mask in (('chest core', across < 10),
                       ('lat and side', (across >= 10) & (across <= 16)
                        & (source[:, 2] > .66 * height) & (source[:, 2] < .80 * height)),
                       ('shoulder', (across >= 12) & (across <= 22)
                        & (source[:, 2] > .76 * height) & (source[:, 2] < .84 * height))):
        if mask.any():
            out['regions'][name] = {'vertices': int(mask.sum()),
                                    'median_cm': round(float(np.median(moved[mask])), 4),
                                    'p95_cm': round(float(np.percentile(moved[mask], 95)), 4),
                                    'max_cm': round(float(moved[mask].max()), 4)}
    return out


# The shoulder girdle reshape, measured against Quinn scaled to her height. Her outer shoulder
# sits 0.7 to 2.5 cm higher than his from 13 cm out, and her ribcage under the arm is 1.6 to
# 3.1 cm narrower per side, so the shoulder reads as a shelf standing over a hollow. The drop
# profile is keyed to distance out from the midline in her T-pose: nothing at the neck, full at
# the arm root, gone again inside the upper arm, so the arm itself keeps its own shape.
SHOULDER_DROP = ((8.0, 0.0), (12.0, .5), (16.0, .8), (20.0, 1.0), (26.0, .7), (32.0, 0.0))
# The fill under the arm, as a fraction of the gap to Quinn at that depth below the armpit. Not
# all of it: he is a man, and a female ribcage is narrower than his by rights.
SHOULDER_FILL = ((2.0, 0.0), (-2.0, .7), (-8.0, 1.0), (-14.0, .8), (-20.0, 0.0))
FILL_TARGET_CM = 1.8


def reshape_shoulders(body, marks, drop=1.6, fill=FILL_TARGET_CM):
    """Lower the shoulder girdle and fill the ribcage under the arm, on the source mesh.

    A scripted, measured edit in the same spirit as the bust and hip sliders: it is applied
    before the fit, so the T-pose, the A-pose bake, the weights and every downstream measurement
    inherit it rather than having a rig-side patch layered over a shape that is wrong.

    Two terms and nothing else. The top of the girdle comes down, which turns a flat shelf into
    a slope from the neck over the deltoid; and the side of the upper ribcage comes out, which
    fills the hollow the arm hangs beside. Head, neck, bust, waist, hips, legs and the arm past
    the deltoid are outside both fields and do not move at all.
    """
    points = world_points(body)
    armpit, top = marks['armpit_z'], marks['shoulder_l'][2]
    across = np.abs(points[:, 0])
    # Down: only the top surface of the girdle, fading out below the armpit and into the arm.
    height = np.clip((points[:, 2] - (armpit - 2.0)) / 4.0, 0.0, 1.0)
    profile = rf.profile_weights(across, SHOULDER_DROP)
    delta = np.zeros_like(points)
    delta[:, 2] -= drop * profile * height * np.clip((top + 8.0 - points[:, 2]) / 4.0, 0.0, 1.0)
    # Out: the side of the ribcage under the arm. Bounded to the vertices that actually make
    # the silhouette at their own height - within 3 cm of the widest - so the fill lands on the
    # flank and not on the chest or the back.
    band = rf.profile_weights(points[:, 2] - armpit, SHOULDER_FILL)
    inboard = np.clip((marks['arm_root_x'] - 1.0 - across) / 3.0, 0.0, 1.0) * (across > 4.0)
    half = np.zeros(len(points))
    for low in np.arange(armpit - 22.0, armpit + 4.0, 2.0):
        rows = (points[:, 2] >= low) & (points[:, 2] < low + 2.0) & (inboard > 0)
        if rows.sum():
            half[rows] = float(across[rows].max())
    lateral = np.clip(1.0 - (half - across) / 3.0, 0.0, 1.0)
    delta[:, 0] += np.sign(points[:, 0]) * fill * band * lateral * inboard
    moved = np.linalg.norm(delta, axis=1) > 1e-4
    for index in np.flatnonzero(moved):
        body.data.vertices[int(index)].co = Vector(
            np.array(body.data.vertices[int(index)].co) + delta[index] / 100.0)
    body.data.update()
    return {'drop_cm': drop, 'fill_cm': fill, 'lowered_vertices': int((delta[:, 2] < -1e-4).sum()),
            'filled_vertices': int((np.abs(delta[:, 0]) > 1e-4).sum()),
            'max_drop_cm': round(float(-delta[:, 2].min()), 3),
            'max_fill_cm': round(float(np.abs(delta[:, 0]).max()), 3)}


# The operator's bust/butt/hips edit, rebuilt for a base that has no shape keys of theirs.
# Measured off AME-base-sliders.blend at the values they left set - Bust 0.504, Butt 0.480,
# Hips 0.384 - which come to peaks of 1.8, 1.9 and 3.3 mm, not the "5% bigger" they asked for
# in words. These reproduce what the sliders actually did, not what the words asked for.
# Each entry is the peak swell in centimetres, the height window as fractions of her height,
# and which way the flesh is pushed. The regions are mapped by height and direction rather than
# by topology, because the two base meshes share none.
SLIDERS = (('bust', .176, (.705, .790), 'front'),
           ('butt', .191, (.520, .640), 'back'),
           ('hips', .334, (.550, .660), 'side'))


def apply_sliders(body, height, arm_root_x):
    """Rebuild the operator's bust, butt and hip edit on a base that has no shape keys.

    Bounded to the trunk by ``arm_root_x``: on a base modelled with the arms down, the hips
    band runs straight through the hanging forearms, and without this the hip swell moved her
    hands 3.4 mm sideways.
    """
    points = world_points(body)
    trunk = np.clip((arm_root_x - np.abs(points[:, 0])) / 3.0, 0.0, 1.0)
    report = {}
    for name, peak, (low, high), where in SLIDERS:
        middle, half = (low + high) / 2 * height, (high - low) / 2 * height
        band = np.clip(1.0 - ((points[:, 2] - middle) / half) ** 2, 0.0, 1.0)
        if where == 'side':
            direction = np.stack([np.sign(points[:, 0]), np.zeros(len(points)),
                                  np.zeros(len(points))], axis=1)
            reach = np.clip(np.abs(points[:, 0]) / 8.0, 0.0, 1.0)
        else:
            sign = -1.0 if where == 'front' else 1.0
            direction = np.tile([0.0, sign, 0.0], (len(points), 1))
            reach = np.clip(sign * points[:, 1] / 6.0, 0.0, 1.0)
        swell = peak * band * reach * trunk
        moved = swell > 1e-4
        for index in np.flatnonzero(moved):
            body.data.vertices[int(index)].co = Vector(
                np.array(body.data.vertices[int(index)].co)
                + direction[index] * swell[index] / 100.0)
        report[name] = {'peak_cm': peak, 'vertices': int(moved.sum()),
                        'band_cm': [round(middle - half, 1), round(middle + half, 1)]}
    body.data.update()
    return report


def settle_inside(armature, body, skip=(), margin=.3, reach=3.0):
    """Last pass: anything still outside the final mesh is walked back in along its own bone.

    The first pass runs on the T-pose fit, before the bake, the operator's overrides and the
    finger centring. On a base whose hand is built differently from the one the similarity
    transform was fitted against, finger joints can still end up outside at the end, and a joint
    outside the mesh deforms nothing but the air around it. Bones the operator placed by hand
    are skipped: their position is theirs to decide.
    """
    points = world_points(body)
    bvh = body_bvh(points, body.data)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones, moved = armature.data.edit_bones, {}
    for bone in bones:
        if not bone.use_deform or bone.name in skip:
            continue
        start = np.array(bone.head) * 100
        state = joint_state(bvh, start)[0]
        # 'cavity' is inside her, in the mouth or the nasal passage - which is where the head
        # joint belongs. Only a joint genuinely outside the surface is walked back in.
        if state != 'outside':
            continue
        parent = bones[bone.parent.name].head if bone.parent else None
        target = np.array(bone.head) * 100
        for fraction in np.arange(.1, 1.01, .1):
            location, normal = bvh.find_nearest(Vector(target))[:2]
            inside = np.array(location - normal * margin * 2)
            if parent is not None:
                axis = np.array(parent) * 100 - start
                length = max(float(np.linalg.norm(axis)), 1e-9)
                inside = start + axis / length * min(fraction * reach, length * .6)
            if joint_state(bvh, inside)[0] == 'flesh':
                target = inside
                break
        bones[bone.name].head = Vector(target / 100)
        after = joint_state(bvh, target)
        moved[bone.name] = {'was': state, 'now': after[0],
                            'moved_cm': round(float(np.linalg.norm(target - start)), 3)}
    bpy.ops.object.mode_set(mode='OBJECT')
    return moved


def smooth_joint_weights(body, protect=(), rounds=3, strength=.5, step=.35):
    """Soften the weight steps at the joints, without undoing what the guards shaped.

    A vertex is smoothed when one of its neighbours holds a materially different set of bones -
    which is what a step is. On a mesh with two rows of vertices across a joint, a thigh weight
    that goes 1.00, 0.16, 0.00 makes one row swing with the leg while the row beside it stays,
    and the hip grows a point in the silhouette. None of the band gates see that: the girth and
    the width are unchanged, only the surface between them is broken.

    ``protect`` is the vertices the capsule guards released, where the boundary between a limb
    and the trunk is deliberate. They are read from as neighbours but never written to, so the
    lat does not start following the arm again.
    """
    weights = read_weights(body)
    protect = set(protect)
    neighbours = [[] for _ in range(len(body.data.vertices))]
    for edge in body.data.edges:
        first, second = edge.vertices
        neighbours[first].append(second)
        neighbours[second].append(first)

    def apart(one, other):
        return sum(abs(one.get(bone, 0.0) - other.get(bone, 0.0))
                   for bone in set(one) | set(other))

    blended = [v for v, entries in weights.items()
               if v not in protect and entries
               and any(apart(entries, weights[n]) > step for n in neighbours[v])]
    for _ in range(rounds):
        updated = {}
        for vertex in blended:
            pool = neighbours[vertex]
            if not pool:
                continue
            mixed = {bone: weight * (1 - strength) for bone, weight in weights[vertex].items()}
            for other in pool:
                for bone, weight in weights[other].items():
                    mixed[bone] = mixed.get(bone, 0.0) + strength * weight / len(pool)
            total = sum(mixed.values())
            updated[vertex] = {b: w / total for b, w in mixed.items() if w / total > 1e-4}
        weights.update(updated)
    write_weights(body, weights)
    return {'smoothed_vertices': len(blended), 'rounds': rounds, 'strength': strength,
            'protected_vertices': len(protect)}


# The joints that sit in the middle of a limb, with the bone beyond them that gives the axis.
LIMB_JOINTS = (('lowerarm_{side}', 'hand_{side}'), ('hand_{side}', 'middle_metacarpal_{side}'),
               ('calf_{side}', 'foot_{side}'))


def centre_limb_joints(armature, body, skip=(), trigger=1.5, radius=6.0):
    """Put the elbow, wrist and knee on their own limb's axis where the fit left them off it.

    The arm and leg chains are carried over from Quinn by a similarity transform, which gets
    the length and the direction right but not the cross-section: on a base built to different
    proportions the elbow can land 2.9 cm off the centre of a forearm whose radius is 1.8, and
    the bend then kinks instead of bending. Only joints further off than ``trigger`` are moved,
    and only to the centre of their own ring, so a joint the fit placed well is left alone -
    as are any the operator placed by hand.
    """
    points = world_points(body)
    bvh = body_bvh(points, body.data)
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='EDIT')
    bones, moved = armature.data.edit_bones, {}
    for side in ('l', 'r'):
        for stem, beyond in LIMB_JOINTS:
            name, ahead = stem.format(side=side), beyond.format(side=side)
            if name in skip or name not in bones or ahead not in bones:
                continue
            joint = np.array(bones[name].head) * 100
            direction = np.array(bones[ahead].head) * 100 - joint
            axis = direction / max(float(np.linalg.norm(direction)), 1e-9)
            near = points[np.linalg.norm(points - joint, axis=1) < radius]
            ring = near[np.abs((near - joint) @ axis) < 1.5]
            if len(ring) < 4:
                continue
            centre = ring.mean(axis=0)
            # Keep its position along the limb; only the cross-section placement is corrected.
            target = centre - axis * float((centre - joint) @ axis)
            offset = float(np.linalg.norm(target - joint))
            if offset < trigger or joint_state(bvh, target)[0] != 'flesh':
                continue
            bones[name].head = Vector(target / 100)
            moved[name] = {'before_cm': joint.round(3).tolist(),
                           'after_cm': np.asarray(target).round(3).tolist(),
                           'offset_cm': round(offset, 3)}
    bpy.ops.object.mode_set(mode='OBJECT')
    return moved


if __name__ == '__main__':
    main()
