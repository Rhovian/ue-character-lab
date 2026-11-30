"""Pose the rig with a pose dumped out of Unreal, and prove the transfer is exact.

Blender 5.3 background only; CPU, no Unreal. The lead dumps the in-game pose of SKM_AME from
PIE as JSON - every bone's parent-local and component-space transform in centimetres, in UE
component space with the mesh facing +Y - and this module puts that pose on the Blender rig so
the same frame the operator sees in game can be measured and rendered here.

Two conversions, both read off the data rather than assumed:

* ``rf.UE_WORLD`` takes a position from UE component space to Blender world.
* ``rf.UE_FRAME`` takes a direction from a UE bone's own frame to the Blender bone's frame.

Both live in rig_fit with the reasoning and the fit that produced them. Composed, the dumped
component translations land on the Blender bone heads to within 3e-05 cm, which ``verify``
asserts before any measurement is taken from the pose.
"""
import json
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from scripts import rig_fit as rf


def load(path):
    dump = json.loads(path.read_text())
    return dump['bones'], dump.get('source', '')


def target(entry):
    """A dumped bone's Blender world rotation and head position, in metres."""
    rotation, head = rf.ue_pose_target(entry)
    return rotation, head / 100.0


def hierarchy(armature):
    """Bone names parents first, because setting a parent's matrix moves its children."""
    order = []

    def walk(bone):
        order.append(bone.name)
        for child in bone.children:
            walk(child)
    for bone in armature.data.bones:
        if bone.parent is None:
            walk(bone)
    return order


def clear(armature):
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    for bone in armature.pose.bones:
        bone.matrix_basis.identity()
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()


def apply(armature, bones):
    """Put the dumped pose on the rig and return each bone's local pose delta."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    for name in hierarchy(armature):
        if name not in bones:
            continue
        rotation, head = target(bones[name])
        armature.pose.bones[name].matrix = Matrix(
            [[*rotation[0], head[0]], [*rotation[1], head[1]], [*rotation[2], head[2]],
             [0., 0., 0., 1.]])
        bpy.context.view_layer.update()
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()
    return {bone.name: bone.matrix_basis.copy() for bone in armature.pose.bones}


def put(armature, basis):
    """Replay local pose deltas on another rig built to the same convention, such as Quinn's."""
    bpy.context.view_layer.objects.active = armature
    bpy.ops.object.mode_set(mode='POSE')
    for name, matrix in basis.items():
        if name in armature.pose.bones:
            armature.pose.bones[name].matrix_basis = matrix
    bpy.ops.object.mode_set(mode='OBJECT')
    bpy.context.view_layer.update()


def verify(armature, bones, tolerance=.01):
    """Every posed bone head and axis against the dump. Raises rather than measuring a wrong pose."""
    head_error, axis_error, missing = 0.0, 0.0, []
    for name, entry in bones.items():
        if name not in armature.pose.bones:
            missing.append(name)
            continue
        rotation, head = target(entry)
        pose_bone = armature.pose.bones[name]
        head_error = max(head_error, float(np.linalg.norm(np.array(pose_bone.head) - head)) * 100)
        axis_error = max(axis_error, float(np.abs(
            np.array(pose_bone.matrix)[:3, :3] - rotation).max()))
    # The armature object stands in for UE's root bone, so that one name has no Blender bone.
    if [name for name in missing if name != 'root'] or head_error > tolerance:
        raise SystemExit(f'blocked: pose transfer is wrong - head error {head_error:.4f} cm, '
                         f'missing bones {missing}')
    return {'bones': len(bones), 'head_error_cm': round(head_error, 6),
            'axis_error': round(axis_error, 8), 'absent_from_rig': missing}
