"""Fit the PolyOne female base mesh to AME. Blender 5.3 background only; CPU; no Unreal, no inference.

Stage 1 fits the banded body warp, the monotone height remap and the two A-pose angles to the
front/side/rear silhouettes. Stage 2 fits the facial handles to the registered head plates. The
uniform scale is re-normalised to 176.784 cm scalp-to-sole on every evaluation, so the fit never
buys silhouette agreement by changing the character's height.

The reference masks and band targets, the winding rasteriser, both objectives, the pattern search,
the cut capping, the frontal-midline scoring and the plate registration are the MPFB fit's, reused
unchanged; only the deformation model is new, because this base has no shape sliders. Run
``scripts/mpfb_prep.py`` first. ``-- --stage none`` renders the undeformed baseline.
"""
import hashlib
import itertools
import json
import math
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import base_warp as bw
from scripts import mpfb_objective as mo
from scripts.mpfb_fit import (
    BAND_VIEWS,
    DIRECTIONS,
    clay_material,
    fit_stage,
    group_from,
    head_cut,
    plate_record,
    project,
    render_view,
    summary,
    triangles,
)
from scripts.mpfb_objective import silhouette

SOURCE = Path('~/Desktop/AME-concept/base-mesh/girl_base_blender.blend').expanduser()
SHA256 = '0143db0852358995bcd832f6703c124cde90bcbaf444e9edce9bb9645a2a626c'
HEIGHT_CM = bw.HEIGHT_CM
OBJECTS = ('Body', 'Eye_L', 'Eye_R')
# The base does carry a sculpted ear, but a shallow one: no |x| threshold and no protrusion test
# against the skull profile separates it, because the skull is widest over the whole ear band.
# ear_top and ear_bottom are therefore taken from the far-lateral patch, which spans 3.3 cm where
# the plate's ear spans 5.5 cm. They are reported for continuity with the MPFB fit's numbers but
# kept out of the objective: scoring a landmark that is this mislocated would pay the fit to
# distort the skull around it. The bald-plate silhouette still constrains the same region. An
# authored ear pair, as the knee is authored, is a decision for the operator.
UNSCORED = ('ear_top_L', 'ear_top_R', 'ear_bottom_L', 'ear_bottom_R')
# Chin-to-ear-base as a fraction of chin-to-crown, measured on the registered bald plate. The head
# cut needs an apex where mpfb_fit used the ear base; this keeps the same measurement convention.
MANDIBLE = .36


def load_base(scene_path):
    """Append the hash-checked base into the registered reference scene and bake measure-space cm.

    Measure space is the reference scene's own frame in centimetres: Z up, +Y front, X right,
    soles on z=0. The base faces -Y like the MPFB base, so the plates take the same half-turn.
    """
    digest = hashlib.sha256(SOURCE.read_bytes()).hexdigest()
    if digest != SHA256:
        raise SystemExit(f'blocked: base mesh sha256 {digest} is not the briefed {SHA256}')
    bpy.ops.wm.open_mainfile(filepath=str(scene_path))
    scene = bpy.context.scene
    turn = Matrix.Rotation(math.pi, 4, 'Z')
    for obj in scene.objects:
        if obj.name.startswith(('REF ', 'HEAD ', 'Check ')) and 'side' not in obj.name:
            obj.matrix_world = turn @ obj.matrix_world
    with bpy.data.libraries.load(str(SOURCE)) as (_, target):
        target.objects = [*OBJECTS, 'Girl_Base']
    for obj in target.objects:
        scene.collection.objects.link(obj)
    bpy.context.view_layer.update()
    rest = {}
    for name in OBJECTS:
        obj = bpy.data.objects[name]
        matrix = np.array(obj.matrix_world)
        flat = np.empty(len(obj.data.vertices) * 3)
        obj.data.vertices.foreach_get('co', flat)
        world = flat.reshape(-1, 3) @ matrix[:3, :3].T + matrix[:3, 3]
        rest[name] = np.column_stack([-world[:, 0], -world[:, 1], world[:, 2]]) * 100
    sole = rest['Body'][:, 2].min()
    for points in rest.values():
        points[:, 2] -= sole
        points.flags.writeable = False
    for name in OBJECTS:          # Drop the source parenting; the fitted coordinates are baked in.
        bpy.data.objects[name].parent = None
    bpy.data.objects.remove(bpy.data.objects['Girl_Base'], do_unlink=True)
    return scene, rest


def profile(key, value, select, grid):
    """Mean of one coordinate over slabs of another: a smooth centre curve for the band warp."""
    out = []
    for low, high in itertools.pairwise(grid):
        slab = select & (key >= low) & (key < high)
        out.append(value[slab].mean() if slab.sum() > 2 else np.nan)
    out, centres = np.array(out), (grid[:-1] + grid[1:]) / 2
    good = ~np.isnan(out)
    return np.interp(centres, centres[good], out[good])


def derive(points):
    """Region boundaries, limb axes and pose pivots, all measured on the rest mesh."""
    tall, reach = points[:, 2].max(), np.abs(points[:, 0])
    midline = reach < 1.0
    waist = midline & (points[:, 2] > .3 * tall) & (points[:, 2] < .65 * tall)
    crotch_z = float(points[waist, 2].min())
    # The arm root is the innermost |x| slab whose lowest vertex sits far above the crotch: in a
    # T-pose that jump is the armpit, and it separates the arm from the hip at the same |x|.
    edges = np.arange(0.0, reach.max() + 4.0, 4.0)
    slabs = [(reach >= low) & (reach < low + 4.0) for low in edges]
    lows = np.array([points[slab, 2].min() if slab.any() else -1.0 for slab in slabs])
    root = int(np.argmax(lows > crotch_z + 20.0))
    arm = reach >= edges[root]
    leg_grid = np.arange(0.0, crotch_z + 4.0, 4.0)
    body_grid = np.arange(0.0, tall + 4.0, 4.0)
    arm_grid = np.arange(edges[root], reach.max() + 4.0, 4.0)
    leg_centres = (leg_grid[:-1] + leg_grid[1:]) / 2
    leg_axis = profile(points[:, 2], reach, points[:, 0] > .5, leg_grid)
    depth = profile(points[:, 2], points[:, 1], ~arm, body_grid)
    return {
        'heights': np.array([bw.BAND_CM[n] for n in bw.BANDS]) * tall / HEIGHT_CM,
        'crotch_z': crotch_z, 'arm_root_x': float(edges[root]), 'armpit_z': float(lows[root]),
        'axis_z': leg_centres, 'axis_x': leg_axis,
        'axis_y': np.interp(leg_centres, (body_grid[:-1] + body_grid[1:]) / 2, depth),
        'arm_x': (arm_grid[:-1] + arm_grid[1:]) / 2,
        'arm_y': profile(reach, points[:, 1], arm, arm_grid),
        'arm_z': profile(reach, points[:, 2], arm, arm_grid),
        # The glenohumeral pivot sits just inboard of and above the armpit; the blend weight, not
        # the pivot, keeps the deltoid from creasing.
        'shoulder': (float(edges[root]) - 2.0, 0.0, float(lows[root]) + 5.0),
        'hip': (float(np.interp(crotch_z, leg_centres, leg_axis)), crotch_z),
        'ankle': (float(reach[points[:, 2] < 12.0].mean()), 8.0),
    }


def nearest(points, target):
    return int(np.argmin(np.linalg.norm(points - np.asarray(target, float), axis=1)))


def lip_fold(points, mesh, nose_z):
    """The sealed lip seam: the sharpest concave edge of the lower face, as the mouth corner.

    The base is a closed manifold, so the mouth is a fold rather than a boundary loop. That fold
    is by far the sharpest concavity between the nose and the chin, and it is symmetric.
    """
    work = bmesh.new()
    work.from_mesh(mesh)
    work.verts.ensure_lookup_table()
    fold, sharpest = None, 0.0
    for edge in work.edges:
        pair = [vertex.index for vertex in edge.verts]
        middle = points[pair].mean(axis=0)
        if abs(middle[0]) < 8.0 and middle[1] > 4.0 and nose_z - 8.0 < middle[2] < nose_z:
            angle = edge.calc_face_angle_signed()
            if angle < sharpest:
                fold, sharpest = pair, angle
    work.free()
    corner = points[fold][np.argmax(np.abs(points[fold][:, 0]))]
    return abs(corner[0]), corner[1], corner[2]


def landmarks(points, eyes, mesh):
    """Freeze the scored anatomy as rest vertex indices, derived from the mesh wherever it can be.

    Eye corners come from the separate eyeballs' own medial and lateral poles, the mouth corners
    from the lip fold, the chin from the lowest midline vertex still on the front of the jaw. The
    knee is authored: this base has no patella to find, so it is pinned at the reference's own knee
    fraction, where it starts at zero residual and only moves if other evidence demands it. Every
    index and anchor is written to warp.json, and head_fit draws them for visual review.
    """
    tall = points[:, 2].max()
    midline = np.abs(points[:, 0]) < .7
    index = {'scalp': int(np.argmax(points[:, 2]))}
    face = midline & (points[:, 2] > tall - 35.0)
    index['nose'] = int(np.flatnonzero(face)[np.argmax(points[face, 1])])
    corner = lip_fold(points, mesh, points[index['nose'], 2])
    index['mouth_L'] = nearest(points, [corner[0], corner[1], corner[2]])
    index['mouth_R'] = nearest(points, [-corner[0], corner[1], corner[2]])
    mouth_z = points[index['mouth_L'], 2]
    below = np.flatnonzero(midline & (points[:, 2] < mouth_z) & (points[:, 2] > mouth_z - 10.0))
    jawline = below[points[below, 1] > points[below, 1].max() - 1.5]
    index['chin'] = int(jawline[np.argmin(points[jawline, 2])])
    chin_z = points[index['chin'], 2]
    for side, sign in (('L', 1.0), ('R', -1.0)):
        # Pick the eyeball by the side it actually lands on. head_fit names landmarks by screen
        # side on a front view, which is +x in measure space; the half-turn puts the source object
        # named Eye_L on -x, so trusting the object names would swap every eye corner.
        ball = next(ball for ball in eyes if sign * ball[:, 0].mean() > 0)
        for label, pole in (('outer', ball[np.argmax(sign * ball[:, 0])]),
                            ('inner', ball[np.argmin(sign * ball[:, 0])])):
            index[f'eye_{label}_{side}'] = nearest(points, pole)
        # The far-lateral patch of the head, standing in for the ear. See UNSCORED.
        head = points[(points[:, 2] > chin_z) & (sign * points[:, 0] > 0)]
        flank = head[np.abs(head[:, 0]) > np.abs(head[:, 0]).max() - 1.0]
        index[f'ear_top_{side}'] = nearest(points, flank[np.argmax(flank[:, 2])])
        index[f'ear_bottom_{side}'] = nearest(points, flank[np.argmin(flank[:, 2])])
    waist = midline & (points[:, 2] > .3 * tall) & (points[:, 2] < .65 * tall)
    index['crotch'] = int(np.flatnonzero(waist)[np.argmin(points[waist, 2])])
    girdle = np.flatnonzero((np.abs(points[:, 0]) > 12.0) & (points[:, 2] < chin_z))
    index['shoulders'] = int(girdle[np.argmax(points[girdle, 2])])
    leg = np.flatnonzero((points[:, 0] > .5) &
                         (np.abs(points[:, 2] - 52.82537405398505 / HEIGHT_CM * tall) < 4.0))
    index['knees'] = int(leg[np.argmax(points[leg, 1])])
    crown, nose_z = points[index['scalp']], points[index['nose'], 2]
    chin = points[index['chin']]
    anchors = {'nose': np.array([points[index['nose']]]), 'chin': np.array([chin]),
               'crown': np.array([crown]),
               'head': np.array([[0.0, chin[1] / 2, (chin_z + crown[2]) / 2]]),
               'vertex': np.array([[0.0, chin[1] / 2, crown[2] - 3.0]]),
               'eye': np.array([eyes[0].mean(axis=0), eyes[1].mean(axis=0)]),
               'mouth': points[[index['mouth_L'], index['mouth_R']]].copy()}
    for name, height in (('jaw', mouth_z), ('cheek', (nose_z + chin_z) / 2)):
        wide = points[(np.abs(points[:, 2] - height) < 2.5) & (points[:, 2] > chin_z)]
        pick = wide[np.argmax(np.abs(wide[:, 0]))]
        anchors[name] = np.array([[abs(pick[0]), pick[1], height], [-abs(pick[0]), pick[1], height]])
    return index, anchors


class Base:
    """One base mesh in the registered reference scene; every parameter vector is warped and measured."""

    def __init__(self, reference, arrays, state):
        self.reference, self.arrays, self.state = reference, arrays, dict(state)
        self.scene, self.rest = load_base(ROOT / 'runs/blender-reference/AME-reference.blend')
        self.body = bpy.data.objects['Body']
        self.eyes = [bpy.data.objects['Eye_L'], bpy.data.objects['Eye_R']]
        self.geom = derive(self.rest['Body'])
        self.index, self.anchors = landmarks(self.rest['Body'],
                                             [self.rest['Eye_L'], self.rest['Eye_R']], self.body.data)
        self.arms = {int(i) for i in np.flatnonzero(bw.arm_blend(self.rest['Body'], self.geom) > .5)}
        keep = set(range(len(self.rest['Body'])))
        self.tris = {'all': triangles(self.body.data, keep),
                     'noarms': triangles(self.body.data, keep, lambda i: i in self.arms)}
        self.plates, self.evaluations, self.head_keep = {}, 0, keep
        self.scale, self.sole = 1.0, 0.0
        group_from(self.body, 'body', keep)
        self.body.modifiers.new('Hide helpers', 'MASK').vertex_group = 'body'

    def apply(self, params, values):
        self.state.update(values)

    def world(self):
        """Warped vertices in reference-scene centimetres, re-normalised to 176.784 scalp-to-sole."""
        points = bw.apply(self.rest['Body'], self.geom, self.anchors, self.state)
        self.sole, scalp = points[:, 2].min(), points[:, 2].max()
        self.scale = HEIGHT_CM / (scalp - self.sole)
        self.evaluations += 1
        return (points - [0.0, 0.0, self.sole]) * self.scale

    def eyeballs(self):
        """The separate eyeballs: the field's displacement at each centre, and one uniform scale."""
        centres = self.anchors['eye']
        moved = (bw.apply(centres, self.geom, self.anchors, self.state) -
                 [0.0, 0.0, self.sole]) * self.scale
        factor = bw.eyeball_scale(self.geom, self.state, centres[0, 2]) * self.scale
        return [moved[i] + (self.rest[name] - centres[i]) * factor
                for i, name in enumerate(OBJECTS[1:])]

    def mask(self, world, view, kind='all'):
        column, row = project(world, self.plates[view])
        return silhouette(column, row, self.tris[kind], self.plates[view]['size'][::-1])

    def marks(self, world):
        marks = {name: world[index] for name, index in self.index.items()}
        marks['scalp'] = world[np.argmax(world[:, 2])]
        return marks

    def score(self, model, view, group):
        ref, valid = self.arrays[f'{group}/{view}/ref'], self.arrays[f'{group}/{view}/valid']
        union = np.count_nonzero((model | ref) & valid)
        return float(np.count_nonzero(model & ref & valid) / union) if union else 0.0

    def measure_body(self, world):
        bands, scores = {}, {}
        for view in BAND_VIEWS:
            model = self.mask(world, view, 'noarms' if view == 'side' else 'all')
            scores[view] = self.score(model, view, 'body')
            entry = self.reference['body'][view]
            valid = self.arrays[f'body/{view}/valid']
            bands[view] = {}
            for name, (_, _, limbs) in entry['bands'].items():
                block = np.ix_(self.arrays[f'body/{view}/{name}/rows'], self.arrays[f'body/{view}/{name}/cols'])
                width = np.count_nonzero(model[block] & valid[block], axis=1)
                bands[view][name] = float(width.mean() * entry['cm_per_px'] / limbs)
        marks = self.marks(world)
        return {'bands': bands, 'iou': scores, 'landmarks': {k: float(v[2]) for k, v in marks.items()},
                'marks': {k: [float(c) for c in v] for k, v in marks.items()}}

    def cut_head(self, world):
        """Freeze the head region the bald plate shows, cut on mpfb_fit's mandible cone.

        That cone rises from the chin to the ear base. This base's ear base is not locatable (see
        UNSCORED), so the apex is the widest head vertex at MANDIBLE of chin-to-crown, which is
        where the registered bald plate puts the ear base.
        """
        chin = world[self.index['chin']]
        apex_z = chin[2] + MANDIBLE * (world[:, 2].max() - chin[2])
        near = world[np.abs(world[:, 2] - apex_z) < 2.5]
        apex = near[np.argmax(np.abs(near[:, 0]))]
        surface = head_cut({'chin': chin, 'ear_bottom_R': np.array([abs(apex[0]), apex[1], apex_z])})
        self.head_keep = {int(i) for i in np.flatnonzero(world[:, 2] > surface(world[:, 0], world[:, 1]))}
        self.tris['head'] = triangles(self.body.data, self.head_keep)
        return self.head_keep

    def measure_face(self, world):
        marks, plates, scores = self.marks(world), {}, {}
        for view, entry in self.reference['head'].items():
            plate = self.plates[view]
            origin = project(np.zeros((1, 3)), plate)[0][0]
            # Frontal plates are compared on their annotated facial midline, as head_fit reports
            # them: the plates' midline is 1.09 cm off the symmetry plane and a mirror-symmetric
            # model cannot answer that by any warp, so the silhouette is shifted with the landmarks.
            offset = 0.0 if entry['profile'] else entry['eye_x'] - origin
            shift = offset * plate['scale']
            column, row = project(world, plate)
            model = silhouette(column + offset, row, self.tris['head'], plate['size'][::-1])
            scores[view] = self.score(model, view, 'head')
            plates[view] = {}
            for name, target in entry['points'].items():
                column, row = project(marks[name][None, :], plate)
                plates[view][name] = ((column[0] - target[0]) * plate['scale'] + shift,
                                      (target[1] - row[0]) * plate['scale'])
        return {'plates': plates, 'iou': scores,
                'marks': {k: [float(c) for c in v] for k, v in marks.items()}}

    def push(self, world):
        """Write the fitted coordinates back as metres; topology, vertex order and UVs untouched."""
        for obj, points in zip([self.body, *self.eyes], [world, *self.eyeballs()]):
            obj.data.vertices.foreach_set('co', np.ascontiguousarray(points / 100, np.float32).ravel())
            obj.data.update()


def pose_groups(base):
    """Export the pose blend weights as the vertex groups a rigger would reuse to undo the A-pose."""
    rest = base.rest['Body']
    for name, weight in (('pose-arm', bw.arm_blend(rest, base.geom)),
                         ('pose-leg', bw.smoothstep((base.geom['crotch_z'] + 6.0 - rest[:, 2]) / 12.0))):
        group = base.body.vertex_groups.get(name) or base.body.vertex_groups.new(name=name)
        for index in np.flatnonzero(weight > 1e-4):
            group.add([int(index)], float(weight[index]), 'REPLACE')


def render_all(base, world, out):
    body_dir, head_dir = out / 'body', out / 'head'
    for folder in (body_dir, head_dir):
        folder.mkdir(parents=True, exist_ok=True)
    group_from(base.body, 'fit-no-arms', set(range(len(world))) - base.arms)
    group_from(base.body, 'fit-head', base.head_keep)
    pose_groups(base)
    base.push(world)
    clay_material([o for o in base.scene.objects if o.type == 'MESH'])
    for view in BAND_VIEWS:
        render_view(base, body_dir / f'{view}-clay.png', view, 'body', DIRECTIONS[view])
    render_view(base, body_dir / 'side-no-arms-clay.png', 'side', 'fit-no-arms', DIRECTIONS['side'])
    for view in ('bald-head', 'front', 'side'):
        render_view(base, head_dir / f'{view}-clay.png', view, 'fit-head', DIRECTIONS[view], samples=12)
    base.body.modifiers['Hide helpers'].vertex_group = 'body'
    (body_dir / 'geometry.json').write_text(json.dumps(
        {'cm_per_px': {v: base.plates[v]['scale'] for v in BAND_VIEWS},
         'uniform_scale': base.scale}, indent=2) + '\n')
    marks = base.marks(world)
    (head_dir / 'geometry.json').write_text(json.dumps(
        {'landmarks_cm': {k: [float(c) for c in v] for k, v in marks.items()},
         'plates': {v: [base.plates[v][k] for k in ('scale', 'centre', 'height', 'sign')]
                    for v in ('bald-head', 'front', 'side')}}, indent=2) + '\n')


def option(options, name, cast, fallback):
    return cast(options[options.index(name) + 1]) if name in options else fallback


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    rounds = option(options, '--rounds', int, 6)
    stages = option(options, '--stage', str, 'both')
    out = option(options, '--out', lambda value: Path(value).resolve(), ROOT / 'runs/base-fit')
    out.mkdir(parents=True, exist_ok=True)
    prep = ROOT / 'runs/mpfb-fit'
    record = json.loads((prep / 'reference.json').read_text())
    arrays = dict(np.load(prep / 'reference.npz'))
    heights = json.loads((ROOT / 'runs/blender-reference/landmarks.json').read_text())
    reference = {
        'body': record['body'], 'head': record['head'],
        'bands': {v: {b: tuple(t[:2]) for b, t in e['bands'].items()} for v, e in record['body'].items()},
        'landmarks': {v: {k: (heights[v]['height_cm'][k], heights[v]['uncertainty_cm'][k])
                          for k in ('chin', 'shoulders', 'crotch', 'knees')} for v in BAND_VIEWS}}
    body_params, face_params = bw.body_params(), bw.face_params()
    combined = {**body_params, **face_params}
    state = {**bw.defaults(body_params), **bw.defaults(face_params)}
    if '--apply' in options:
        state.update(json.loads(Path(options[options.index('--apply') + 1]).read_text())['values'])
    base = Base(reference, arrays, state)
    camera = bpy.data.objects.new('Fit camera', bpy.data.cameras.new('Fit camera'))
    base.scene.collection.objects.link(camera)
    for view, name, axis, sign in (('front', 'REF front', 0, -1), ('rear', 'REF rear', 0, 1),
                                   ('side', 'REF side', 1, -1), ('bald-head', 'HEAD bald-head', 0, -1)):
        base.plates[view] = plate_record(base.scene.objects[name], axis, sign)
    face_reference = {'plates': {}}
    for view, entry in reference['head'].items():
        entry['sigma'] = {k: s * base.plates[view]['scale'] for k, s in entry['sigma_px'].items()}
        face_reference['plates'][view] = {k: (s, s) for k, s in entry['sigma'].items()
                                          if k not in UNSCORED}
    report = {'at_rest': summary(base.measure_body(base.world()))}
    base.cut_head(base.world())
    if stages in ('body', 'both'):
        def body_cost(trial):
            base.apply(body_params, trial)
            return (mo.body_cost(base.measure_body(base.world()), reference) +
                    bw.ridge(body_params, trial, mo.BODY_RIDGE))
        _, report['body'] = fit_stage(base, 'BODY', body_params, {k: base.state[k] for k in body_params},
                                      lambda: summary(base.measure_body(base.world())), body_cost, rounds)
    # Refresh the head cut on the fitted body, then hold it fixed: it is a measurement convention.
    base.cut_head(base.world())
    if stages in ('face', 'both'):
        def face_cost(trial):
            base.apply(face_params, trial)
            return (mo.face_cost(base.measure_face(base.world()), face_reference) +
                    bw.ridge(face_params, trial, mo.FACE_RIDGE))

        def face_summary():
            measured = base.measure_face(base.world())
            return {'iou': {v: round(s, 4) for v, s in measured['iou'].items()},
                    'plates': {v: {k: [round(d[0], 2), round(d[1], 2), round(float(np.hypot(*d)), 2)]
                                   for k, d in e.items()} for v, e in measured['plates'].items()}}
        _, report['face'] = fit_stage(base, 'FACE', face_params, {k: base.state[k] for k in face_params},
                                      face_summary, face_cost, rounds)
    world = base.world()
    report['final_body'] = summary(base.measure_body(world))
    report['final_face'] = {v: round(s, 4) for v, s in base.measure_face(world)['iou'].items()}
    report['uniform_scale'] = base.scale
    report['at_bounds'] = mo.at_bounds(combined, base.state)
    report['unscored_landmarks'] = list(UNSCORED)
    (out / 'warp.json').write_text(json.dumps(
        {'base': {'file': SOURCE.name, 'sha256': SHA256, 'objects': list(OBJECTS), 'source_pose': 'T-pose',
                  'rest_height_cm': float(base.rest['Body'][:, 2].max())},
         'height_cm': HEIGHT_CM, 'uniform_scale': base.scale,
         'pose_degrees': {k: base.state[k] for k in ('arm_pitch', 'arm_roll', 'leg_adduct')},
         'geometry': {k: (v.tolist() if isinstance(v, np.ndarray) else v) for k, v in base.geom.items()},
         'landmark_vertices': base.index,
         'anchors': {k: v.tolist() for k, v in base.anchors.items()},
         'values': {k: round(v, 5) for k, v in base.state.items()}}, indent=2) + '\n')
    render_all(base, world, out)
    (out / 'fit-report.json').write_text(json.dumps(report, indent=2) + '\n')
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(out / 'AME-base-fit.blend'))
    print('FIT', json.dumps(report['final_body']), flush=True)


if __name__ == '__main__':
    main()
