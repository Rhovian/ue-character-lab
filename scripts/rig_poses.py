"""Deformation check for the fitted rig: test poses rendered front and side, plus a contact sheet.

Two modes, because Blender's interpreter has no PIL and the venv has no bpy:

    Blender --background --python-exit-code 1 --python scripts/rig_poses.py
    python scripts/rig_poses.py --sheet runs/base-rig/poses

Poses are given as world-axis turns about each bone's own head, which keeps the table readable:
these bones carry UE's axis convention, so their local axes do not line up with their limbs and a
local-euler table would say nothing about what is actually being bent. She faces -Y, her left is
+X, up is +Z. Angles are degrees and the sign is per bone, so a pair turns symmetrically.
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

OUT = ROOT / 'runs/base-rig/poses'
SIZE = (520, 760)
# name -> list of (bone, world axis, degrees)
POSES = {
    'rest': [],
    'arms-down': [('upperarm_l', 'Y', 42), ('upperarm_r', 'Y', -42)],
    'arms-forward': [('upperarm_l', 'X', -78), ('upperarm_r', 'X', -78)],
    'arms-up': [('upperarm_l', 'Y', -105), ('upperarm_r', 'Y', 105)],
    'elbows-90': [('lowerarm_l', 'X', -90), ('lowerarm_r', 'X', -90)],
    'knees-90': [('calf_l', 'X', 90), ('calf_r', 'X', 90)],
    'wrist-bend': [('hand_l', 'X', -50), ('hand_r', 'X', -50)],
    # Fingers bend about the line across their own knuckles, not a world axis: these fingers
    # point down and forward in the A-pose, so a world-X curl folds them sideways through one
    # another instead of closing the hand.
    'fist': [(f'{f}_{j}_{s}', 'KNUCKLE', -70) for s in 'lr' for f in
             ('index', 'middle', 'ring', 'pinky') for j in ('01', '02', '03')],
    'head-turn': [('neck_01', 'Z', 22), ('neck_02', 'Z', 22), ('head', 'Z', 24)],
    'squat': [('thigh_l', 'X', -85), ('thigh_r', 'X', -85), ('calf_l', 'X', 100),
              ('calf_r', 'X', 100), ('foot_l', 'X', -20), ('foot_r', 'X', -20)],
    'twist': [('spine_03', 'Z', 20), ('spine_04', 'Z', 20), ('spine_05', 'Z', 18)],
}
VIEWS = (('front', (0.0, -4.2, 0.9)), ('side', (4.2, 0.0, 0.9)))


VIEWS = (('front', (0.0, -4.2, 0.9)), ('side', (4.2, 0.0, 0.9)))


def resolve_axis(armature, bone_name, axis):
    """Turn a named hand axis into a vector in the current pose; pass world axes through."""
    if axis not in ('KNUCKLE', 'NORMAL'):
        return axis
    side = bone_name[-1]
    bones = armature.pose.bones
    across = (bones[f'pinky_01_{side}'].head - bones[f'index_01_{side}'].head).normalized()
    if axis == 'KNUCKLE':
        return across
    along = (bones[f'middle_metacarpal_{side}'].head - bones[f'hand_{side}'].head).normalized()
    return along.cross(across).normalized()


# The operator's review angles for the left hand. Each finger joint is flexed about its own
# local +Z and the thumb takes half, which is the convention the lead verified and tested with.
HAND_ANGLES = (0, 45, 85)
# Camera directions named in the hand's own frame, so each view means the same thing whatever
# the arm is doing: the palm normal, its opposite, and the radial (thumb) side.
HAND_VIEWS = ('front', 'back', 'palm', 'thumb-side')
# Arms brought to the sides about each upper arm's own local +Y, the same convention the
# deformation check measures with. 38 deg is the idle-like angle; 0 is the A-pose rest.
ARM_ANGLES = (0, 38)
ARM_VIEWS = (('front', (0.0, -4.2, 1.25)), ('back', (0.0, 4.2, 1.25)))
# Her bind pose against the exact in-game idle, which is the comparison the operator is making.
IDLE_POSE = ROOT / 'runs/base-rig/ue/gasp-idle-pose.json'
IDLE_TAGS = ('rest', 'idle')
IDLE_VIEWS = (('front', (0.0, -4.2, 0.9)), ('back', (0.0, 4.2, 0.9)), ('side', (4.2, 0.0, 0.9)))
# Close on the shoulders, where the operator is reading the silhouette.
SHOULDER_VIEWS = (('shoulder-front', (0.0, -4.2, 1.43)), ('shoulder-back', (0.0, 4.2, 1.43)))


def render():
    import math

    import bpy
    from mathutils import Matrix, Quaternion, Vector
    OUT.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'runs/base-rig/AME-rigged.blend'))
    scene = bpy.context.scene
    armature = bpy.data.objects['root']
    meshes = [o for o in scene.objects if o.type == 'MESH']
    clay = bpy.data.materials.new('Rig clay')
    clay.use_nodes = True
    clay.diffuse_color = (.44, .43, .42, 1)
    shader = clay.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = clay.diffuse_color
    shader.inputs['Roughness'].default_value = .52
    for obj in meshes:
        obj.data.materials.clear()
        obj.data.materials.append(clay)
    for lamp in [o for o in scene.objects if o.type == 'LIGHT']:
        bpy.data.objects.remove(lamp, do_unlink=True)
    # Key plus an opposing fill, both broad, and a bright world. A single hard sun throws the
    # arms' shadows across the torso as black wedges that read as creases they are not.
    for name, energy, euler in (('Key', 2.6, (55, 0, -40)), ('Fill', 1.7, (62, 0, 150))):
        lamp = bpy.data.objects.new(name, bpy.data.lights.new(name, 'SUN'))
        lamp.data.energy, lamp.data.angle = energy, math.radians(28)
        lamp.rotation_euler = tuple(math.radians(a) for a in euler)
        scene.collection.objects.link(lamp)
    scene.world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.1
    camera = bpy.data.objects.new('Pose camera', bpy.data.cameras.new('Pose camera'))
    scene.collection.objects.link(camera)
    scene.camera, camera.data.type, camera.data.ortho_scale = camera, 'ORTHO', 2.0
    scene.render.engine, scene.cycles.device, scene.cycles.samples = 'CYCLES', 'CPU', 16
    scene.render.film_transparent = False
    scene.render.resolution_x, scene.render.resolution_y = SIZE
    bpy.context.view_layer.objects.active = armature
    for name, turns in POSES.items():
        bpy.ops.object.mode_set(mode='POSE')
        for bone in armature.pose.bones:
            bone.matrix_basis.identity()
        bpy.context.view_layer.update()
        for bone_name, axis, degrees in turns:
            pose_bone = armature.pose.bones[bone_name]
            bpy.context.view_layer.update()
            pivot = pose_bone.head.copy()
            axis = resolve_axis(armature, bone_name, axis)
            turn = Matrix.Rotation(math.radians(degrees), 4, axis)
            pose_bone.matrix = (Matrix.Translation(pivot) @ turn @
                                Matrix.Translation(-pivot) @ pose_bone.matrix)
        bpy.context.view_layer.update()
        bpy.ops.object.mode_set(mode='OBJECT')
        camera.data.ortho_scale = 2.0
        for view, location in VIEWS:
            camera.location = Vector(location)
            camera.rotation_euler = (Vector((0, 0, .9)) - Vector(location)).to_track_quat('-Z', 'Y').to_euler()
            scene.render.filepath = str(OUT / f'{name}-{view}.png')
            bpy.ops.render.render(write_still=True)
    scene.render.resolution_x, scene.render.resolution_y = 620, 620
    for degrees in HAND_ANGLES:
        bpy.ops.object.mode_set(mode='POSE')
        for bone in armature.pose.bones:
            bone.rotation_mode = 'QUATERNION'
            bone.rotation_quaternion = Quaternion()
        for finger in ('index', 'middle', 'ring', 'pinky'):
            for joint in ('01', '02', '03'):
                armature.pose.bones[f'{finger}_{joint}_l'].rotation_quaternion = Quaternion(
                    (0.0, 0.0, 1.0), math.radians(degrees))
        for joint in ('02', '03'):
            armature.pose.bones[f'thumb_{joint}_l'].rotation_quaternion = Quaternion(
                (0.0, 0.0, 1.0), math.radians(degrees / 2))
        bpy.context.view_layer.update()
        bpy.ops.object.mode_set(mode='OBJECT')
        bones = armature.pose.bones
        centre = (bones['hand_l'].head + bones['middle_02_l'].head) / 2
        across = (bones['pinky_01_l'].head - bones['index_01_l'].head).normalized()
        along = (bones['middle_metacarpal_l'].head - bones['hand_l'].head).normalized()
        normal = along.cross(across).normalized()
        # The thumb sits on the -normal side, so that is the palm side.
        directions = {'front': Vector((0.0, -1.0, 0.0)), 'back': normal,
                      'palm': -normal, 'thumb-side': -across}
        camera.data.ortho_scale = .24
        for view in HAND_VIEWS:
            camera.location = centre + directions[view].normalized() * 2.0
            camera.rotation_euler = (centre - camera.location).to_track_quat('-Z', 'Y').to_euler()
            scene.render.filepath = str(OUT / f'hand-{degrees}-{view}.png')
            bpy.ops.render.render(write_still=True)
    scene.render.resolution_x, scene.render.resolution_y = 620, 760
    for degrees in ARM_ANGLES:
        bpy.ops.object.mode_set(mode='POSE')
        for bone in armature.pose.bones:
            bone.rotation_mode = 'QUATERNION'
            bone.rotation_quaternion = Quaternion()
        for side in ('l', 'r'):
            armature.pose.bones[f'upperarm_{side}'].rotation_quaternion = Quaternion(
                (0.0, 1.0, 0.0), math.radians(degrees))
        bpy.context.view_layer.update()
        bpy.ops.object.mode_set(mode='OBJECT')
        camera.data.ortho_scale = .95
        for view, location in ARM_VIEWS:
            camera.location = Vector(location)
            camera.rotation_euler = (Vector((0, 0, 1.25)) - Vector(location)).to_track_quat(
                '-Z', 'Y').to_euler()
            scene.render.filepath = str(OUT / f'arms-{degrees}-{view}.png')
            bpy.ops.render.render(write_still=True)
    if IDLE_POSE.exists():
        sys.path.insert(0, str(ROOT))
        from scripts import rig_uepose as up
        bones, _ = up.load(IDLE_POSE)
        scene.render.resolution_x, scene.render.resolution_y = SIZE
        camera.data.ortho_scale = 2.0
        for tag in IDLE_TAGS:
            up.clear(armature)
            if tag == 'idle':
                up.apply(armature, bones)
            for view, location in IDLE_VIEWS:
                camera.data.ortho_scale = 2.0
                camera.location = Vector(location)
                camera.rotation_euler = (Vector((0, 0, .9)) - Vector(location)).to_track_quat(
                    '-Z', 'Y').to_euler()
                scene.render.filepath = str(OUT / f'ingame-{tag}-{view}.png')
                bpy.ops.render.render(write_still=True)
            for view, location in SHOULDER_VIEWS:
                camera.data.ortho_scale = .62
                camera.location = Vector(location)
                camera.rotation_euler = (Vector((0, 0, 1.43)) - Vector(location)).to_track_quat(
                    '-Z', 'Y').to_euler()
                scene.render.filepath = str(OUT / f'ingame-{tag}-{view}.png')
                bpy.ops.render.render(write_still=True)
        up.clear(armature)
    print('POSES', OUT, flush=True)


def compose(folder):
    from PIL import Image

    from contact_sheet import sheet
    rows = []
    for name in POSES:
        rows.append([(f'{name} | {view}', Image.open(folder / f'{name}-{view}.png'))
                     for view, _ in VIEWS])
    # Two poses per sheet row, so eleven poses read as a compact grid rather than one tall column.
    paired = [rows[i] + (rows[i + 1] if i + 1 < len(rows) else []) for i in range(0, len(rows), 2)]
    sheet(paired, folder / 'pose-sheet.png', width=300, height=440)
    hands = [[(f'{degrees} deg | {view}', Image.open(folder / f'hand-{degrees}-{view}.png'))
              for view in HAND_VIEWS] for degrees in HAND_ANGLES]
    sheet(hands, folder / 'hand-sheet.png', width=430, height=430)
    arms = [[(f'arms {degrees} deg | {view}', Image.open(folder / f'arms-{degrees}-{view}.png'))
             for view, _ in ARM_VIEWS] for degrees in ARM_ANGLES]
    sheet(arms, folder / 'arm-sheet.png', width=460, height=560)
    idle = [[(f'{tag} | {view}', Image.open(folder / f'ingame-{tag}-{view}.png'))
             for view, _ in IDLE_VIEWS + SHOULDER_VIEWS] for tag in IDLE_TAGS
            if (folder / f'ingame-{tag}-front.png').exists()]
    if idle:
        sheet(idle, folder / 'ingame-sheet.png', width=400, height=580)
    print('POSE_SHEET', folder / 'pose-sheet.png', folder / 'hand-sheet.png',
          folder / 'arm-sheet.png', folder / 'ingame-sheet.png', flush=True)


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    if '--sheet' in options:
        compose(Path(options[options.index('--sheet') + 1]))
    else:
        render()


if __name__ == '__main__':
    main()
