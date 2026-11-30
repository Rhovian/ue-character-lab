"""Fit the MPFB anatomical base to AME. Blender 5.3 background only; CPU; no Unreal, no inference.

Stage 1 fits MPFB macro values, bounded body morph weights and two A-pose rig angles to the
front/side/rear silhouettes. Stage 2 fits the facial morph weights to the registered head plates.
The uniform scale is re-normalised to 176.784 cm scalp-to-sole on every evaluation, so the fit
never buys silhouette agreement by changing the character's height.

Silhouettes are rasterised from the evaluated mesh with a non-zero winding scanline fill rather
than rendered: Cycles is far too slow for an optimiser loop, and the final Cycles renders are
scored again by the project's own body_fit.py and head_fit.py so the two agree.
"""
import json
import math
import sys
import time
from pathlib import Path

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Quaternion, Vector

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts import mpfb_objective as mo
from scripts.mpfb_base import PREFIX, service
from scripts.mpfb_objective import silhouette

OUT = ROOT / 'runs/mpfb-fit'
HEIGHT_CM = 176.784
# Arm vertices are excluded from the side silhouette: both of AME's arms hang over the profile and
# body_fit marks them unobservable, so the model's A-pose arms must not be scored there either.
ARM_BONES = ('upperarm', 'lowerarm', 'hand', 'index', 'middle', 'pinky', 'ring', 'thumb')
BAND_VIEWS = ('front', 'side', 'rear')


def head_cut(marks):
    """Mandible surface separating the head the bald plate shows from the neck it does not.

    A cone rising from the chin to the ear base, parameterised by horizontal distance from the
    chin. A plane in depth alone cannot do this: the jawline climbs sideways as well as backwards,
    so a depth-only cut keeps a slab of neck at full width right across the chin line.
    """
    chin, ear = marks['chin'], marks['ear_bottom_R']
    reach = max(float(np.hypot(ear[0], ear[1] - chin[1])), 1e-6)

    def surface(x, y):
        return chin[2] + np.minimum(np.hypot(x, y - chin[1]) / reach, 1.) * (ear[2] - chin[2])
    return surface


def triangles(mesh, keep, drop_faces=None):
    """Triangle indices over the original vertex numbering, with any removed region capped shut."""
    work = bmesh.new()
    work.from_mesh(mesh)
    original = work.verts.layers.int.new('original')
    work.verts.ensure_lookup_table()
    for vertex in work.verts:
        vertex[original] = vertex.index
    bmesh.ops.delete(work, geom=[v for v in work.verts if v.index not in keep], context='VERTS')
    if drop_faces is not None:
        work.verts.ensure_lookup_table()
        doomed = [f for f in work.faces if all(drop_faces(v[original]) for v in f.verts)]
        bmesh.ops.delete(work, geom=doomed, context='FACES')
        bmesh.ops.delete(work, geom=[v for v in work.verts if not v.link_faces], context='VERTS')
    # Every cut is capped shut. Only camera-facing triangles are rasterised, so an open boundary
    # loses the downward-facing fringe behind it: an uncapped neck cost the jaw about 1.7 cm of
    # silhouette, which is exactly the region the bald plate is supposed to constrain.
    bmesh.ops.holes_fill(work, edges=[e for e in work.edges if e.is_boundary])
    bmesh.ops.triangulate(work, faces=list(work.faces))
    bmesh.ops.recalc_face_normals(work, faces=list(work.faces))
    result = np.array([[v[original] for v in f.verts] for f in work.faces], np.int64)
    work.free()
    return result


def plate_record(plate, axis, sign):
    """Pixel registration of one reference plate, in the orientation its camera renders."""
    width, rows = plate.data.size
    return {'size': (width, rows), 'axis': axis, 'sign': sign,
            'centre': 100 * plate.location[axis], 'height': 100 * plate.location[2],
            'scale': 100 * plate.empty_display_size / max(width, rows)}


def project(world, plate):
    column = plate['size'][0] / 2 + plate['sign'] * (world[:, plate['axis']] - plate['centre']) / plate['scale']
    row = plate['size'][1] / 2 - (world[:, 2] - plate['height']) / plate['scale']
    return column, row


def build_scene():
    """MPFB defaults, female macro only, with separate eyes/teeth/tongue and the UE-named game rig."""
    bpy.ops.wm.open_mainfile(filepath=str(ROOT / 'runs/blender-reference/AME-reference.blend'))
    scene = bpy.context.scene
    turn = Matrix.Rotation(math.pi, 4, 'Z')
    for obj in scene.objects:
        if obj.name.startswith(('REF ', 'HEAD ', 'Check ')) and 'side' not in obj.name:
            obj.matrix_world = turn @ obj.matrix_world
    targets = service('targetservice', 'TargetService')
    human = service('humanservice', 'HumanService')
    defaults = targets.get_default_macro_info_dict()
    defaults['gender'] = 0.0  # v2.0.18 data/targets/macrodetails/macro.json: low=female, high=male.
    body = human.create_human(macro_detail_dict=defaults)
    body.name = 'AME MPFB fit'
    # The rig goes on first so the separate assets are skinned to it and follow the A-pose.
    human.add_builtin_rig(body, 'game_engine')
    data = Path(service('locationservice', 'LocationService').get_user_data())
    for kind, name in [('eyes', 'high-poly'), ('teeth', 'teeth_base'), ('tongue', 'tongue01')]:
        human.add_mhclo_asset(str(data / kind / name / f'{name}.mhclo'), body, asset_type=kind,
                              subdiv_levels=0, material_type='NONE', set_up_rigging=True)
    return scene, body, body.parent


# Each entry rotates its pose bone about the armature's +Y axis by sign x degrees: the arms swing in
# the frontal plane, the thighs adduct, and the feet counter-rotate so the soles stay on the ground.
POSE_BONES = {'arm_pitch': (('upperarm_l', -1), ('upperarm_r', 1)),
              'leg_adduct': (('thigh_l', 1), ('thigh_r', -1), ('foot_l', -1), ('foot_r', 1))}


class Character:
    """One MPFB base in one scene; every parameter vector is applied in place and measured."""

    def __init__(self, reference, arrays):
        self.reference, self.arrays = reference, arrays
        self.scene, self.body, self.rig = build_scene()
        self.targets = service('targetservice', 'TargetService')
        self.rigs = service('rigservice', 'RigService')
        self.human = service('humanservice', 'HumanService')
        self.properties = __import__(f'{PREFIX}.entities.objectproperties', fromlist=['x']).HumanObjectProperties
        self.body.modifiers['Hide helpers'].show_viewport = False  # Joint cubes carry the landmarks.
        self.groups = {}
        for vertex in self.body.data.vertices:
            for member in vertex.groups:
                self.groups.setdefault(self.body.vertex_groups[member.group].name, []).append(vertex.index)
        self.groups = {name: np.array(index) for name, index in self.groups.items()}
        self.visible = self.groups['body']
        # Rig weights, not bare membership: an arm bone reaches the pectoral with a trace weight, and
        # cutting on membership alone would take the whole upper torso with the arm.
        carried = {}
        for vertex in self.body.data.vertices:
            for member in vertex.groups:
                if self.body.vertex_groups[member.group].name.startswith(ARM_BONES):
                    carried[vertex.index] = carried.get(vertex.index, 0.0) + member.weight
        self.arms = {index for index, weight in carried.items() if weight > .5}
        keep = set(self.visible.tolist())
        self.tris = {'all': triangles(self.body.data, keep),
                     'noarms': triangles(self.body.data, keep, lambda i: i in self.arms)}
        self.plates = {}
        self.loaded, self.macros, self.poses, self.evaluations = set(), {}, {}, 0
        self.scale, self.sole = 1.0, 0.0
        self.canthi = None

    def load(self, params):
        """Load every target of a stage once as a zero-weight shape key; the loop only sets values."""
        for name in mo.all_targets(params):
            if name not in self.loaded:
                self.targets.load_target(self.body, self.targets.target_full_path(name), weight=0.0, name=name)
                self.loaded.add(name)

    def apply(self, params, values):
        macros, weights, poses = mo.resolve(params, values)
        blocks = self.body.data.shape_keys.key_blocks
        if macros and macros != self.macros:
            for key, value in macros.items():
                self.properties.set_value(key, value, entity_reference=self.body)
            self.targets.reapply_macro_details(self.body, remove_zero_weight_targets=False)
            self.macros = dict(macros)
        for name in self.loaded:
            blocks[name].value = weights.get(name, 0.0)
        if poses and poses != self.poses:
            for key, bones in POSE_BONES.items():
                for name, sign in bones:
                    bone = self.rig.pose.bones[name]
                    rest = bone.bone.matrix_local.to_3x3().normalized()
                    bone.rotation_mode = 'QUATERNION'
                    bone.rotation_quaternion = Quaternion(rest.inverted() @ Vector((0, 1, 0)),
                                                          math.radians(sign * poses[key]))
            self.poses = dict(poses)
        # Joint positions move with the morph, so the rig has to follow before the pose is evaluated.
        self.rigs.refit_existing_armature(self.rig, self.body)

    def world(self):
        """Evaluated vertices in reference-scene centimetres, re-normalised to 176.784 cm scalp-to-sole."""
        bpy.context.view_layer.update()
        evaluated = self.body.evaluated_get(bpy.context.evaluated_depsgraph_get())
        mesh = evaluated.to_mesh()
        coordinates = np.empty(len(mesh.vertices) * 3)
        mesh.vertices.foreach_get('co', coordinates)
        evaluated.to_mesh_clear()
        local = coordinates.reshape(-1, 3)
        sole, scalp = local[self.visible, 2].min(), local[self.visible, 2].max()
        self.scale, self.sole = HEIGHT_CM / ((scalp - sole) * 100), sole
        self.evaluations += 1
        # The MPFB base faces -Y; the reference scene's selected profile faces +Y, hence the half-turn.
        return np.column_stack([-local[:, 0], -local[:, 1], local[:, 2] - sole]) * 100 * self.scale

    def refit_assets(self):
        clothes = service('clothesservice', 'ClothesService')
        for child in [o for o in self.scene.objects if o.type == 'MESH' and o is not self.body]:
            clothes.fit_clothes_to_human(child, self.body, set_parent=False)

    def place(self):
        """Put the rig in the reference scene: half-turned to face +Y, soles on the floor, 176.784 cm."""
        self.rig.rotation_euler = (0, 0, math.pi)
        self.rig.scale = (self.scale,) * 3
        self.rig.location = (0, 0, -self.sole * self.scale)
        bpy.context.view_layer.update()

    def mask(self, world, view, kind='all'):
        column, row = project(world, self.plates[view])
        return silhouette(column, row, self.tris[kind], self.plates[view]['size'][::-1])

    def marks(self, world):
        """Landmarks in the manifest's anatomical sense; joint cubes supply the knee centres."""
        visible = world[self.visible]

        def joint(name):
            return world[self.groups[name]].mean(axis=0)

        neck, jaw = joint('joint-neck'), joint('joint-jaw')
        midline = np.abs(visible[:, 0]) < 1.0
        chin = midline & (visible[:, 1] > jaw[1]) & (jaw[2] - 15 < visible[:, 2]) & (visible[:, 2] < jaw[2] + 3)
        shoulder = (np.abs(visible[:, 0]) > 9) & (visible[:, 2] < neck[2])
        crotch = midline & (.3 * HEIGHT_CM < visible[:, 2]) & (visible[:, 2] < .65 * HEIGHT_CM)
        face = midline & (visible[:, 2] > .86 * HEIGHT_CM)
        lips, ears = world[self.groups['lips']], world[self.groups['ears']]
        found = {'chin': visible[chin][np.argmin(visible[chin][:, 2])],
                 'shoulders': visible[shoulder][np.argmax(visible[shoulder][:, 2])],
                 'crotch': visible[crotch][np.argmin(visible[crotch][:, 2])],
                 'knees': (joint('joint-l-knee') + joint('joint-r-knee')) / 2,
                 'scalp': visible[np.argmax(visible[:, 2])],
                 'nose': visible[face][np.argmax(visible[face][:, 1])],
                 'mouth_R': lips[np.argmin(lips[:, 0])], 'mouth_L': lips[np.argmax(lips[:, 0])]}
        for side, half in (('R', ears[ears[:, 0] < 0]), ('L', ears[ears[:, 0] > 0])):
            found[f'ear_top_{side}'] = half[np.argmax(half[:, 2])]
            found[f'ear_bottom_{side}'] = half[np.argmin(half[:, 2])]
        if self.canthi is None:
            # Freeze the eye corners: the skin vertices nearest each eye helper's medial and lateral
            # pole. Tracking fixed indices keeps the same anatomy under morphs that move the lid rim.
            self.canthi = {}
            for helper, side in (('helper-l-eye', 'R'), ('helper-r-eye', 'L')):
                cage = world[self.groups[helper]]
                for label, pole in (('outer', cage[np.argmax(np.abs(cage[:, 0]))]),
                                    ('inner', cage[np.argmin(np.abs(cage[:, 0]))])):
                    distance = np.linalg.norm(world[self.visible] - pole, axis=1)
                    self.canthi[f'eye_{label}_{side}'] = int(self.visible[np.argmin(distance)])
        found.update({name: world[index] for name, index in self.canthi.items()})
        return found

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
        """Freeze the head region the bald plate shows: above the mandible, capped at the ear base."""
        above = world[:, 2] > head_cut(self.marks(world))(world[:, 0], world[:, 1])
        self.head_keep = {int(i) for i in self.visible if above[i]}
        self.tris['head'] = triangles(self.body.data, self.head_keep)
        return self.head_keep

    def measure_face(self, world):
        marks, plates, scores = self.marks(world), {}, {}
        for view, entry in self.reference['head'].items():
            plate = self.plates[view]
            origin = project(np.zeros((1, 3)), plate)[0][0]
            # Frontal plates are compared on their annotated facial midline, as head_fit reports them.
            # The silhouette is shifted with the landmarks: the frontal plates' midline is 1.09 cm off
            # the symmetry plane, and a mirror-symmetric model cannot answer that offset by any morph.
            # Scoring the overlap where it falls would instead pay the model to grow sideways.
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


def descend(cost, params, values, rounds=6, log=print):
    """Bounded pattern search: walk each parameter while it pays, then halve every step."""
    best, history = cost(values), []
    for round_index in range(rounds):
        opening = best
        for name, spec in params.items():
            step = (spec['hi'] - spec['lo']) / (8 * 2 ** round_index)
            for direction in (1, -1):
                while True:
                    moved = min(max(values[name] + direction * step, spec['lo']), spec['hi'])
                    if abs(moved - values[name]) < 1e-9:
                        break
                    trial = {**values, name: moved}
                    score = cost(trial)
                    if score >= best - 1e-7:
                        break
                    best, values = score, trial
        history.append(best)
        log(f'  round {round_index + 1}: cost {best:.2f}')
        if opening - best < 1e-3 * max(1.0, best):
            break
    return values, best, history


def clay_material(objects):
    material = bpy.data.materials.new('AME fit clay')
    material.use_nodes = True
    material.diffuse_color = (.44, .43, .42, 1)
    shader = material.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = material.diffuse_color
    shader.inputs['Roughness'].default_value = .52
    for obj in objects:
        obj.data.materials.clear()
        obj.data.materials.append(material)
    return material


def render_view(character, path, view, group, direction, samples=8):
    """One Cycles alpha pass framed exactly on a reference plate, for body_fit.py and head_fit.py."""
    scene, plate = character.scene, character.plates[view]
    character.body.modifiers['Hide helpers'].vertex_group = group
    camera = scene.objects['Fit camera']
    centre = [0.0, 0.0, plate['height'] / 100]
    centre[plate['axis']] = plate['centre'] / 100
    offset = Vector(direction) * 4
    camera.location = Vector(centre) + offset
    camera.rotation_euler = (-offset).to_track_quat('-Z', 'Y').to_euler()
    camera.data.type, camera.data.ortho_scale = 'ORTHO', plate['scale'] * max(plate['size']) / 100
    scene.camera = camera
    scene.render.resolution_x, scene.render.resolution_y = plate['size']
    scene.render.engine, scene.cycles.device, scene.cycles.samples = 'CYCLES', 'CPU', samples
    scene.render.film_transparent = True
    scene.render.image_settings.color_mode = 'RGBA'
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)


def group_from(body, name, indices):
    group = body.vertex_groups.get(name) or body.vertex_groups.new(name=name)
    group.add(sorted(indices), 1.0, 'REPLACE')
    return group


# Camera placements, in the plate's own orientation. The side views are taken from -X so the render
# lands in the unmirrored reference plate's pixel coordinates, which body_fit and head_fit both use.
DIRECTIONS = {'front': (0, 1, 0), 'rear': (0, -1, 0), 'side': (-1, 0, 0), 'bald-head': (0, 1, 0)}


def render_all(character, world):
    body_dir, head_dir = OUT / 'body', OUT / 'head'
    for folder in (body_dir, head_dir):
        folder.mkdir(parents=True, exist_ok=True)
    group_from(character.body, 'fit-no-arms', set(character.visible.tolist()) - character.arms)
    # The same frozen head region the face stage scored, so the render and the loop agree.
    group_from(character.body, 'fit-head', character.head_keep)
    # Eyes, teeth and tongue are mhclo assets bound to the basemesh at the shape they were added
    # to: without this refit they stay where the default head was, which the morphs have moved.
    character.refit_assets()
    character.place()
    clay_material([o for o in character.scene.objects if o.type == 'MESH'])
    for view in BAND_VIEWS:
        render_view(character, body_dir / f'{view}-clay.png', view, 'body', DIRECTIONS[view])
    render_view(character, body_dir / 'side-no-arms-clay.png', 'side', 'fit-no-arms', DIRECTIONS['side'])
    for view in ('bald-head', 'front', 'side'):
        render_view(character, head_dir / f'{view}-clay.png', view, 'fit-head', DIRECTIONS[view], samples=12)
    character.body.modifiers['Hide helpers'].vertex_group = 'body'
    (body_dir / 'geometry.json').write_text(json.dumps(
        {'cm_per_px': {v: character.plates[v]['scale'] for v in BAND_VIEWS},
         'uniform_scale': character.scale}, indent=2) + '\n')
    marks = character.marks(world)
    (head_dir / 'geometry.json').write_text(json.dumps(
        {'landmarks_cm': {k: [float(c) for c in v] for k, v in marks.items()},
         'plates': {v: [character.plates[v][k] for k in ('scale', 'centre', 'height', 'sign')]
                    for v in ('bald-head', 'front', 'side')}}, indent=2) + '\n')


def summary(measured):
    bands = {v: {b: round(w, 2) for b, w in e.items()} for v, e in measured['bands'].items()}
    return {'iou': {v: round(s, 4) for v, s in measured['iou'].items()}, 'bands': bands,
            'landmarks': {k: round(v, 2) for k, v in measured['landmarks'].items()}}


def fit_stage(character, label, params, values, measure, cost_of, rounds):
    before = measure()
    character.evaluations = 0
    started = time.time()
    print(f'{label}: start cost {cost_of(values):.2f}', flush=True)
    values, best, history = descend(cost_of, params, values, rounds=rounds)
    character.apply(params, values)
    after = measure()
    print(f'{label}: {character.evaluations} evaluations in {time.time() - started:.0f}s, '
          f'cost {history[0]:.2f} -> {best:.2f}', flush=True)
    return values, {'before': before, 'after': after, 'cost': [history[0], best],
                    'at_bounds': mo.at_bounds(params, values), 'evaluations': character.evaluations}


def main():
    options = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    rounds = int(options[options.index('--rounds') + 1]) if '--rounds' in options else 6
    stages = options[options.index('--stage') + 1] if '--stage' in options else 'both'
    record = json.loads((OUT / 'reference.json').read_text())
    arrays = dict(np.load(OUT / 'reference.npz'))
    heights = json.loads((ROOT / 'runs/blender-reference/landmarks.json').read_text())
    reference = {
        'body': record['body'], 'head': record['head'],
        'bands': {v: {b: tuple(t[:2]) for b, t in e['bands'].items()} for v, e in record['body'].items()},
        'landmarks': {v: {k: (heights[v]['height_cm'][k], heights[v]['uncertainty_cm'][k])
                          for k in ('chin', 'shoulders', 'crotch', 'knees')} for v in BAND_VIEWS}}
    character = Character(reference, arrays)
    scene = character.scene
    camera = bpy.data.objects.new('Fit camera', bpy.data.cameras.new('Fit camera'))
    scene.collection.objects.link(camera)
    for view, name, axis, sign in (('front', 'REF front', 0, -1), ('rear', 'REF rear', 0, 1),
                                   ('side', 'REF side', 1, -1), ('bald-head', 'HEAD bald-head', 0, -1)):
        character.plates[view] = plate_record(scene.objects[name], axis, sign)
    for view, entry in reference['head'].items():
        entry['sigma'] = {k: s * character.plates[view]['scale'] for k, s in entry['sigma_px'].items()}
    face_reference = {'plates': {v: {k: (s, s) for k, s in e['sigma'].items()}
                                 for v, e in reference['head'].items()}}

    values = {'body': mo.default_values(mo.BODY_PARAMS), 'face': mo.default_values(mo.FACE_PARAMS)}
    if '--apply' in options:
        values.update(json.loads(Path(options[options.index('--apply') + 1]).read_text())['values'])
    report = {}
    character.load(mo.BODY_PARAMS)
    character.apply(mo.BODY_PARAMS, values['body'])
    character.cut_head(character.world())
    if stages in ('body', 'both'):
        def body_cost(trial):
            character.apply(mo.BODY_PARAMS, trial)
            return mo.body_cost(character.measure_body(character.world()), reference, mo.BODY_PARAMS, trial)
        values['body'], report['body'] = fit_stage(
            character, 'BODY', mo.BODY_PARAMS, values['body'],
            lambda: summary(character.measure_body(character.world())), body_cost, rounds)
    character.apply(mo.BODY_PARAMS, values['body'])
    # Refresh the head cut on the fitted body, then hold it fixed: it is a measurement convention.
    character.cut_head(character.world())
    character.load(mo.FACE_PARAMS)
    if stages in ('face', 'both'):
        combined = {**mo.BODY_PARAMS, **mo.FACE_PARAMS}

        def face_cost(trial):
            character.apply(combined, {**values['body'], **trial})
            return mo.face_cost(character.measure_face(character.world()), face_reference,
                                mo.FACE_PARAMS, trial)

        def face_summary():
            measured = character.measure_face(character.world())
            return {'iou': {v: round(s, 4) for v, s in measured['iou'].items()},
                    'plates': {v: {k: [round(d[0], 2), round(d[1], 2),
                                       round(float(np.hypot(*d)), 2)] for k, d in e.items()}
                               for v, e in measured['plates'].items()}}
        values['face'], report['face'] = fit_stage(
            character, 'FACE', mo.FACE_PARAMS, values['face'], face_summary, face_cost, rounds)
    combined = {**mo.BODY_PARAMS, **mo.FACE_PARAMS}
    character.apply(combined, {**values['body'], **values['face']})
    world = character.world()
    report['final_body'] = summary(character.measure_body(world))
    report['uniform_scale'] = character.scale
    report['pose_degrees'] = {k: values['body'][k] for k in POSE_BONES}
    (OUT / 'weights.json').write_text(json.dumps(
        {'base': 'MPFB 2.0.18 defaults, gender 0.0 (female), race at defaults, game_engine rig',
         'height_cm': HEIGHT_CM, 'values': values,
         'macros': mo.resolve(mo.BODY_PARAMS, values['body'])[0],
         'targets': {k: round(v, 4) for k, v in
                     sorted(mo.resolve(combined, {**values['body'], **values['face']})[1].items()) if v > 1e-4}},
        indent=2) + '\n')
    render_all(character, world)
    (OUT / 'fit-report.json').write_text(json.dumps(report, indent=2) + '\n')
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(OUT / 'AME-mpfb-fit.blend'))
    print('FIT', json.dumps(report['final_body']), flush=True)


if __name__ == '__main__':
    main()
