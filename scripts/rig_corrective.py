"""Pose-driven corrective shapes for the arms-down shoulder, built by script, no sculpting.

Blender 5.3 background only; CPU, no Unreal.

Her source is a T-pose sculpt: the shoulder girdle is raised and abducted and the lats are
stretched thin, and the UE skeleton has no scapula or helper bones, so linear skinning cannot
produce the relaxed arms-down state. She keeps T-pose shoulders and a T-pose axilla in every
idle. The remedy is a corrective shape per side, driven by that arm's adduction.

The shape is not sculpted. It is fitted to Quinn's own relaxed shoulder in the same in-game
pose, scaled to her height: at a ladder of heights around the clavicle root, her posed profile
is compared with his, and the arm is brought inward by the difference, the acromion dropped in
proportion, and the axillary hollow filled by what is left of the gap. The displacement is
built in the posed frame, where the measurement means something, and then carried back through
each vertex's own skinning matrix so it can ship as a bind-space morph target.

    Blender --background --python-exit-code 1 --python scripts/rig_corrective.py -- \
        --blend runs/base-rig/AME-rigged.blend --out runs/base-rig/ue/AME_Body_morphs.fbx
"""
import json
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import rig_build as rb
from scripts import rig_deformcheck as dc
from scripts import rig_fit as rf
from scripts import rig_uepose as up

NAMES = {'l': 'AME_ShoulderDown_L', 'r': 'AME_ShoulderDown_R'}
OUT = ROOT / 'runs/base-rig'
# Heights above (+) and below (-) the clavicle root at which the profiles are compared.
STATIONS = np.arange(6.0, -22.1, -2.0)
# Quinn's posed half-width at those stations under gasp-idle-pose.json, scaled to her 176.784 cm
# (his 180.1, factor 0.9814). Measured with quinn_profile() below; cached because measuring it
# needs his FBX loaded into a scene of its own, which would wipe hers mid-build.
QUINN = {'l': (12.90, 17.91, 19.78, 21.02, 21.51, 22.18, 22.37, 22.48, 22.41, 22.27, 22.40,
               22.81, 23.33, 23.87, 24.50),
         'r': (16.63, 18.68, 20.22, 21.31, 21.69, 22.12, 22.18, 22.14, 21.90, 21.71, 21.97,
               22.35, 22.75, 23.09, 23.43)}
# How far the acromion drops, as a fraction of how far the arm comes in. A relaxed shoulder
# girdle depresses as it adducts; this keeps the two in step rather than inventing a number.
DROP_RATIO = .45


def profile(points, clavicle, side, depth=9.0, band=1.2):
    """Posed half-width at each station, which is what the two figures are compared on."""
    return rf.station_profile(points, clavicle, STATIONS, side, depth, band)


def quinn_profile():
    """Re-measure the reference. Wipes the scene, so it is a step of its own."""
    bones, _ = up.load(dc.IDLE_POSE)
    bpy.ops.wm.open_mainfile(filepath=str(OUT / 'AME-rigged.blend'))
    basis = up.apply(bpy.data.objects['root'], bones)
    armature, body = dc.quinn_rig()
    up.clear(armature)
    rest, _ = dc.evaluated(body)
    joints = {b.name: np.array(armature.matrix_world @ b.head_local) * 100
              for b in armature.data.bones}
    trunk = dc.trunk_mask(rest, joints, reach=30.0)
    clavicle_z = joints['clavicle_l'][2]
    slab = trunk & (rest[:, 2] > clavicle_z - 39) & (rest[:, 2] <= clavicle_z)
    up.put(armature, basis)
    posed, _ = dc.evaluated(body)
    rotation, posed_centre, rest_centre = rf.rigid_fit(posed[slab], rest[slab])
    settled = (posed - posed_centre) @ rotation + rest_centre
    scale = 176.784 / float(rest[:, 2].max())
    return {side: [round(v * scale, 2) for v in
                   profile(settled, joints[f'clavicle_{side}'], side, depth=9.0 / scale)]
            for side in ('l', 'r')}


def skin_matrices(armature, body, weights):
    """Each vertex's own 3x3 skinning matrix in the current pose.

    A morph target is a delta on the bind mesh and UE applies it before skinning, so a shape
    measured in the posed frame has to come back through this to be stored.
    """
    deltas = {}
    for bone in armature.data.bones:
        rest = np.array(armature.matrix_world @ bone.matrix_local)
        posed = np.array(armature.matrix_world @ armature.pose.bones[bone.name].matrix)
        deltas[bone.name] = (posed @ np.linalg.inv(rest))[:3, :3]
    out = np.tile(np.eye(3), (len(weights), 1, 1))
    for vertex, entries in weights.items():
        total = sum(entries.values())
        if total < 1e-9:
            continue
        out[vertex] = sum(weight / total * deltas[bone] for bone, weight in entries.items()
                          if bone in deltas)
    return out


def shoulder_delta(rest, settled, joints, side, reference, radius, fill=1.2,
                   blend=1.5, scale=1.0):
    """Posed-space displacement taking her shoulder and axilla onto the reference profile.

    Three parts, all read off the same measurement: the arm comes inward by however much wider
    than the reference she is at that height, the acromion drops with it, and the axillary
    hollow is filled by what the inward move leaves. Nothing below the ribcage, at the neck or
    on the bust is touched: the field is bounded by the arm's own capsule and by the band of
    heights the stations cover.
    """
    sign = 1.0 if side == 'l' else -1.0
    clavicle, shoulder = joints[f'clavicle_{side}'], joints[f'upperarm_{side}']
    elbow = joints[f'lowerarm_{side}']
    mine = profile(settled, clavicle, side)
    excess = np.clip(np.nan_to_num(mine - np.asarray(reference, float), nan=0.0), 0.0, None)
    # One bad station - a band that falls between the arm and the torso - must not cut a notch.
    excess = np.convolve(excess, np.ones(3) / 3.0, mode='same')
    height = settled[:, 2] - clavicle[2]
    inward = np.interp(height, STATIONS[::-1], excess[::-1], left=0.0, right=0.0)
    # Only the arm itself moves inward, and only while it is still the upper arm. The capsule
    # has to be generous enough to hold the outer deltoid, which stands 8.1 cm off the bone
    # where the fitted arm radius is 7.0, and that same generosity reaches the lat - so it is
    # cut medially instead: the deltoid is outboard of the shoulder joint, the lat is inboard.
    arm = rf.capsule_share(rest, shoulder, elbow, tuple(r + 2.0 for r in radius), blend,
                           overhang=6.0)
    arm = arm * np.clip((sign * rest[:, 0] - (sign * shoulder[0] - 3.0)) / 3.0, 0.0, 1.0)
    along = np.clip((rest - shoulder) @ ((elbow - shoulder) /
                                         max(float(np.linalg.norm(elbow - shoulder)), 1e-9)), 0, None)
    taper = np.clip(1.0 - along / float(np.linalg.norm(elbow - shoulder)), 0.0, 1.0)
    pull = arm * taper * inward * scale
    delta = np.zeros_like(settled)
    delta[:, 0] -= sign * pull
    delta[:, 2] -= DROP_RATIO * pull
    # The axilla: the side of the ribcage under the armpit, filled outward by what the inward
    # move leaves. Bounded to the lateral surface in depth and to within 3 cm of the widest
    # point at its own height, so the bust and the back are not pushed out with it, and stopped
    # 14 cm down, which is the bottom of the fold rather than the waist.
    half = np.zeros(len(rest))
    for low in np.arange(-16.0, 1.0, 2.0):
        rows = ((rest[:, 2] - clavicle[2] >= low) & (rest[:, 2] - clavicle[2] < low + 2.0)
                & (sign * rest[:, 0] > 2) & (arm < .5))
        if rows.sum():
            half[rows] = float((sign * rest[rows][:, 0]).max())
    hollow = (np.clip((clavicle[2] - 1.0 - rest[:, 2]) / 5.0, 0.0, 1.0)
              * np.clip((rest[:, 2] - (clavicle[2] - 14.0)) / 5.0, 0.0, 1.0)
              * np.clip(1.0 - np.abs(rest[:, 1] - clavicle[1]) / 7.0, 0.0, 1.0)
              * np.clip(1.0 - (half - sign * rest[:, 0]) / 3.0, 0.0, 1.0)
              * (1.0 - arm) * (sign * rest[:, 0] > 4))
    delta[:, 0] += sign * fill * hollow
    return delta, {'excess_cm': [round(v, 2) for v in excess],
                   'arm_vertices': int((pull > .05).sum()),
                   'axilla_vertices': int((hollow > .05).sum()),
                   'max_pull_cm': round(float(pull.max()), 3), 'fill_cm': fill}


def build(blend_path, fill=1.2, scale=1.0, strength=1.0):
    """Add one corrective shape key per side to the rig, fitted in the in-game pose."""
    bones, _ = up.load(dc.IDLE_POSE)
    bpy.ops.wm.open_mainfile(filepath=str(blend_path))
    armature, body = bpy.data.objects['root'], bpy.data.objects['Body']
    weights = rb.read_weights(body)
    up.clear(armature)
    rest, _ = dc.evaluated(body)
    joints = {b.name: np.array(armature.matrix_world @ b.head_local) * 100
              for b in armature.data.bones}
    trunk = dc.trunk_mask(rest, joints, reach=30.0)
    slab = trunk & (rest[:, 2] > joints['clavicle_l'][2] - 39) & (rest[:, 2] <= joints['clavicle_l'][2])
    up.apply(armature, bones)
    posed, _ = dc.evaluated(body)
    rotation, posed_centre, rest_centre = rf.rigid_fit(posed[slab], rest[slab])
    settled = (posed - posed_centre) @ rotation + rest_centre
    linear = skin_matrices(armature, body, weights)
    neighbours = [[] for _ in range(len(rest))]
    for edge in body.data.edges:
        first, second = edge.vertices
        neighbours[first].append(second)
        neighbours[second].append(first)
    report = {}
    if body.data.shape_keys is None:
        body.shape_key_add(name='Basis', from_mix=False)
    for side in ('l', 'r'):
        # The arm's own thickness, fitted the way the production guard fits it.
        held = np.array([sum(weights[v].get(f'{stem}_{side}', 0.0) for stem in
                             ('upperarm', 'upperarm_twist_01', 'upperarm_twist_02'))
                         for v in range(len(rest))])
        shoulder, elbow = joints[f'upperarm_{side}'], joints[f'lowerarm_{side}']
        axis = (elbow - shoulder) / max(float(np.linalg.norm(elbow - shoulder)), 1e-9)
        along = (rest - shoulder) @ axis
        perp = np.linalg.norm(rest - shoulder - np.outer(along, axis), axis=1)
        radius = rf.limb_radius(along, perp, held >= .9, float(np.linalg.norm(elbow - shoulder)))
        delta, stats = shoulder_delta(rest, settled, joints, side, QUINN[side], radius,
                                      fill, scale=scale)
        stats['arm_radius_cm'] = [round(r, 2) for r in radius]
        # No graph smoothing here: every term of the field is already a smooth function of
        # position, and relaxing it over the edges bled the arm's inward pull onto the lat and
        # the bust - 8.8% off the lat's width before this was taken out.
        # Back through each vertex's own skinning matrix, because the morph is a bind-space delta.
        bind = rf.inverse_skin(delta, linear) * strength
        key = body.shape_key_add(name=NAMES[side], from_mix=False)
        for vertex in np.flatnonzero(np.linalg.norm(bind, axis=1) > 1e-4):
            index = int(vertex)
            key.data[index].co = Vector(np.array(body.data.vertices[index].co)
                                        + bind[vertex] / 100.0)
        key.value = 0.0
        moved = np.flatnonzero(np.linalg.norm(bind, axis=1) > 1e-3)
        stats['moved_vertices'] = len(moved)
        stats['moved_indices'] = [int(i) for i in moved]
        stats['max_delta_cm'] = round(float(np.linalg.norm(bind, axis=1).max()), 3)
        report[NAMES[side]] = stats
    return armature, body, report


def driver(report):
    """What UE has to do with the shapes: one Pose Driver per side on that arm's adduction."""
    return {
        'shapes': sorted(report),
        'convention': 'angle is the upperarm pose rotation about its own local +Y, relative to '
                      'the ref pose; positive is adduction, bringing the arm toward the body',
        # The shape is fitted at the in-game idle, where her left arm is only 12.2 degrees
        # adducted, so full strength has to arrive by then or the fit is never reached.
        'curve': [{'degrees': 0.0, 'weight': 0.0}, {'degrees': 4.0, 'weight': 0.3},
                  {'degrees': 8.0, 'weight': 0.7}, {'degrees': 12.0, 'weight': 1.0},
                  {'degrees': 60.0, 'weight': 1.0}],
        'drivers': [{'shape': NAMES[side], 'bone': f'upperarm_{side}',
                     'axis': 'local +Y', 'clamp': [0.0, 1.0],
                     'measured_in_gasp_idle_deg': {'l': 12.23, 'r': 19.95}[side]}
                    for side in ('l', 'r')],
        'notes': ['0 at the bind pose and with the arm raised, so the shape is inert there.',
                  ('A second shape for the arm forward is not needed yet: the axilla fold the '
                   'corrective fills is the same one a forward reach opens, and the fit here is '
                   'measured only against the arms-down reference. Revisit if a reach pose '
                   'shows the shoulder reading thin.')],
    }


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    if '--profile' in options:
        print('QUINN PROFILE', json.dumps(quinn_profile()), flush=True)
        return
    blend = Path(options[options.index('--blend') + 1]) if '--blend' in options else \
        OUT / 'AME-rigged.blend'
    fill = float(options[options.index('--fill') + 1]) if '--fill' in options else 1.2
    scale = float(options[options.index('--scale') + 1]) if '--scale' in options else 1.0
    armature, body, report = build(blend, fill, scale)
    target = Path(options[options.index('--out') + 1]) if '--out' in options else \
        OUT / 'ue/AME_Body_morphs.fbx'
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'AME-corrective.blend'))
    # What Blender holds, handed to the exporter's own check so the written deltas have
    # something to be wrong against.
    expected = {name: {'vertices': stats['moved_vertices'], 'max_cm': stats['max_delta_cm'],
                       'indices': stats.pop('moved_indices')}
                for name, stats in report.items()}
    export = rb.export_fbx(target, armature, [body, *[bpy.data.objects[n] for n in
                                                      ('Eye_L', 'Eye_R')]], shapes=expected)
    spec = driver(report)
    (OUT / 'corrective-driver.json').write_text(json.dumps(spec, indent=2) + '\n')
    (OUT / 'corrective-report.json').write_text(json.dumps(report, indent=2) + '\n')
    print('CORRECTIVE', json.dumps(report), flush=True)
    print('FBX', target, json.dumps(export['verify']['checks']), export['verify']['problems'],
          flush=True)
    print('MORPHS', json.dumps(export['verify']['morph_deltas']), flush=True)


if __name__ == '__main__':
    main()
