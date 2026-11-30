"""Bounded MPFB weight parameters and the uncertainty-weighted body/face objectives.

Pure Python plus numpy so the same code runs inside Blender's interpreter (no scipy, PIL or cv2)
and in the project's unit tests. Weights are normalised MPFB morph weights, never centimetres:
a signed parameter drives the ``-decr``/``-incr`` (or ``-down``/``-up``) halves of one MPFB
category, and a sided parameter drives the ``l-``/``r-`` targets together so the fit stays mirror
symmetric. See MPFB 2.0.18 ``data/targets/target.json`` for the category list.
"""
import numpy as np

# Silhouette edge uncertainty, in reference pixels per side, used where the manifest annotates none.
EDGE_PX = 2.0
# Band widths and landmark heights are in centimetres; IoU is a fraction. These convert a lost
# fraction of silhouette overlap into the same squared-residual currency as one band width.
BODY_IOU_WEIGHT = 1200.0
FACE_IOU_WEIGHT = 6000.0
# Ridge pull towards the MPFB default, in squared residuals at full excursion. Keeps a redundant
# parameter (hip circumference against hip horizontal scale) from running to its bound for free.
# The face is far more under-determined than the body - about sixty weights against thirty
# annotated points - so its ridge is much stronger; without it the fit hits the landmarks exactly
# and distorts everything between them, which is a face that measures right and reads wrong.
BODY_RIDGE = 40.0
FACE_RIDGE = 120.0
# MPFB allows a facial detail weight of 1.0. Half of that is as far as this fit is allowed to go:
# beyond it the targets stack into shapes no photograph of this character supports.
FACE_LIMIT = .5


def silhouette(u, v, tris, shape):
    """Non-zero winding orthographic silhouette of a closed, consistently oriented triangle soup.

    A closed surface projects to winding zero, because its back faces wind opposite to its front
    faces, so only the camera-facing half is filled. For a closed mesh that half already covers the
    whole silhouette, and overlapping folds all wind the same way.
    """
    rows, columns = shape
    first_u, first_v = u[tris[:, 0]], v[tris[:, 0]]
    facing = ((u[tris[:, 1]] - first_u) * (v[tris[:, 2]] - first_v) -
              (u[tris[:, 2]] - first_u) * (v[tris[:, 1]] - first_v)) > 0
    tris = tris[facing]
    start_vertex = np.concatenate([tris[:, 0], tris[:, 1], tris[:, 2]])
    end_vertex = np.concatenate([tris[:, 1], tris[:, 2], tris[:, 0]])
    rising = v[end_vertex] > v[start_vertex]
    low, high = np.minimum(v[start_vertex], v[end_vertex]), np.maximum(v[start_vertex], v[end_vertex])
    u_low = np.where(rising, u[start_vertex], u[end_vertex])
    u_high = np.where(rising, u[end_vertex], u[start_vertex])
    first = np.ceil(np.maximum(low, .5) - .5).astype(np.int64)
    last = np.ceil(np.minimum(high, rows - .5) - .5).astype(np.int64)
    span = np.maximum(last - first, 0)
    edges = np.flatnonzero(span)
    repeats = span[edges]
    index = np.repeat(edges, repeats)
    offset = np.arange(repeats.sum()) - np.repeat(np.cumsum(repeats) - repeats, repeats)
    row = first[index] + offset
    fraction = (row + .5 - low[index]) / np.maximum(high[index] - low[index], 1e-12)
    column = np.clip(np.ceil(u_low[index] + fraction * (u_high[index] - u_low[index]) - .5), 0, columns)
    winding = np.bincount((row * (columns + 1) + column.astype(np.int64)),
                          weights=np.where(rising[index], 1.0, -1.0),
                          minlength=rows * (columns + 1)).reshape(rows, columns + 1)
    return np.cumsum(winding[:, :columns], axis=1).round().astype(np.int64) != 0


def duo(stem, suffixes='decr/incr', sided=False, lo=-1.0, hi=1.0):
    """One signed parameter over an opposed MPFB target pair."""
    negative, positive = suffixes.split('/')
    sides = ('l-', 'r-') if sided else ('',)
    # Several categories share a stem ('nose-trans' moves up/down and backward/forward); name the
    # parameter after its positive target so each stays a distinct, uniquely named parameter.
    name = stem if suffixes == 'decr/incr' else f'{stem}-{positive}'
    return name, {'neg': [f'{side}{stem}-{negative}' for side in sides],
                  'pos': [f'{side}{stem}-{positive}' for side in sides], 'lo': lo, 'hi': hi}


def solo(stem, sided=False, lo=0.0, hi=1.0):
    """One unopposed MPFB target, such as a head outline shape."""
    sides = ('l-', 'r-') if sided else ('',)
    return stem, {'neg': [], 'pos': [f'{side}{stem}' for side in sides], 'lo': lo, 'hi': hi}


def macro(name, lo, hi):
    return name, {'macro': name, 'lo': lo, 'hi': hi}


def pose(name, lo, hi):
    """A rest-pose bone rotation in degrees, applied to the game-engine rig rather than to weights."""
    return name, {'pose': name, 'lo': lo, 'hi': hi}


# Gender stays at 0.0 (female) and race at the MPFB defaults: both are identity decisions the
# reference images do not constrain, so the optimiser is not allowed to trade likeness against them.
BODY_PARAMS = dict([
    macro('age', .35, .70), macro('muscle', .15, .80), macro('weight', .20, .80),
    macro('proportions', .05, .95), macro('height', .15, .90), macro('cupsize', .25, 1.0),
    macro('firmness', .15, 1.0),
    pose('arm_pitch', -22.0, 22.0), pose('leg_adduct', -4.0, 11.0),
    duo('measure-shoulder-dist'), duo('measure-bust-circ'), duo('measure-underbust-circ'),
    duo('measure-waist-circ'), duo('measure-hips-circ'), duo('measure-waisttohip-dist'),
    duo('torso-scale-horiz'), duo('torso-scale-depth'), duo('torso-scale-vert'), duo('torso-vshape'),
    duo('hip-scale-horiz'), duo('hip-scale-depth'), duo('hip-scale-vert'), duo('hip-waist', 'down/up'),
    duo('stomach-tone'), duo('buttocks-volume'),
    duo('breast-point'), duo('breast-dist'), duo('breast-volume-vert', 'down/up'),
    duo('breast-trans', 'down/up'),
    duo('measure-thigh-circ'), duo('measure-knee-circ'), duo('measure-calf-circ'),
    duo('measure-ankle-circ'), duo('measure-upperleg-height'), duo('measure-lowerleg-height'),
    duo('upperleg-scale-horiz', sided=True), duo('upperleg-scale-depth', sided=True),
    duo('lowerleg-scale-horiz', sided=True), duo('upperleg-fat', sided=True),
    duo('leg-valgus', sided=True),
    duo('measure-upperarm-length'), duo('measure-lowerarm-length'), duo('measure-upperarm-circ'),
    duo('upperarm-scale-horiz', sided=True), duo('lowerarm-scale-horiz', sided=True),
    duo('measure-neck-circ'), duo('measure-neck-height'), duo('foot-scale', sided=True),
])

def tighten(entries, limit):
    """Clamp a stage's bounds inside MPFB's own range, keeping each parameter's sign convention."""
    return {name: {**spec, 'lo': max(spec['lo'], -limit), 'hi': min(spec['hi'], limit)}
            for name, spec in dict(entries).items()}


FACE_PARAMS = tighten([
    duo('head-scale-horiz'), duo('head-scale-depth'), duo('head-scale-vert'),
    duo('head-angle', 'in/out'), duo('head-back-scale-depth'), duo('head-fat'),
    solo('head-oval'), solo('head-round'), solo('head-square'), solo('head-triangular'),
    solo('head-invertedtriangular'), solo('head-diamond'),
    duo('forehead-scale-vert'), duo('forehead-temple'), duo('forehead-trans', 'backward/forward'),
    duo('forehead-nubian'),
    duo('eye-scale', sided=True), duo('eye-height1', sided=True), duo('eye-height2', sided=True),
    duo('eye-height3', sided=True), duo('eye-trans', 'down/up', sided=True),
    duo('eye-trans', 'in/out', sided=True), duo('eye-push1', 'in/out', sided=True),
    duo('eye-corner1', 'down/up', sided=True), duo('eye-corner2', 'down/up', sided=True),
    duo('eye-eyefold', 'down/up', sided=True), duo('eye-epicanthus', 'in/out', sided=True),
    duo('nose-scale-horiz'), duo('nose-scale-vert'), duo('nose-scale-depth'),
    duo('nose-width1'), duo('nose-width2'), duo('nose-width3'), duo('nose-nostrils-width'),
    duo('nose-point-width'), duo('nose-trans', 'down/up'), duo('nose-trans', 'backward/forward'),
    duo('nose-hump'), duo('nose-curve', 'concave/convex'), duo('nose-point', 'down/up'),
    duo('nose-base', 'down/up'), duo('nose-volume'), duo('nose-flaring'),
    duo('mouth-scale-horiz'), duo('mouth-scale-vert'), duo('mouth-scale-depth'),
    duo('mouth-trans', 'down/up'), duo('mouth-upperlip-volume'), duo('mouth-lowerlip-volume'),
    duo('mouth-angles', 'down/up'), duo('mouth-cupidsbow'),
    duo('chin-height'), duo('chin-width'), duo('chin-prominent'), duo('chin-bones'),
    duo('chin-jaw-drop'), duo('chin-prognathism'), solo('chin-triangle'),
    duo('cheek-bones', sided=True), duo('cheek-volume', sided=True), duo('cheek-inner', sided=True),
    duo('cheek-trans', 'down/up', sided=True),
    duo('ear-scale', sided=True), duo('ear-scale-vert', sided=True),
    duo('ear-trans', 'down/up', sided=True), duo('ear-trans', 'backward/forward', sided=True),
    duo('head-trans', 'backward/forward'),
], FACE_LIMIT)


def default_values(params):
    """MPFB's own defaults: macros keep their neutral value, every morph weight starts at zero."""
    return {name: (0.5 if 'macro' in spec else 0.0) for name, spec in params.items()}


def clip(params, values):
    return {name: float(min(max(values[name], params[name]['lo']), params[name]['hi'])) for name in values}


def at_bounds(params, values, tol=1e-3):
    """Parameters resting on a bound: the fit wanted more than the bound allows, so flag them."""
    hit = []
    for name, value in values.items():
        spec = params[name]
        if value <= spec['lo'] + tol or value >= spec['hi'] - tol:
            hit.append(f"{name}={value:+.3f}@{'lo' if value <= spec['lo'] + tol else 'hi'}")
    return sorted(hit)


def resolve(params, values):
    """Split a parameter vector into MPFB macro values, shape-key weights and rig pose angles."""
    macros, targets, poses = {}, {}, {}
    for name, value in clip(params, values).items():
        spec = params[name]
        if 'macro' in spec:
            macros[spec['macro']] = value
        elif 'pose' in spec:
            poses[spec['pose']] = value
        else:
            for target in spec['neg']:
                targets[target] = targets.get(target, 0.0) + max(0.0, -value)
            for target in spec['pos']:
                targets[target] = targets.get(target, 0.0) + max(0.0, value)
    return macros, targets, poses


def all_targets(params):
    return sorted({t for spec in params.values() for t in spec.get('neg', []) + spec.get('pos', [])})


def ridge(params, values, weight=BODY_RIDGE):
    """Squared pull towards the defaults, measured in each parameter's own bounded units."""
    defaults = default_values(params)
    total = sum(((value - defaults[name]) / max(params[name]['hi'] - params[name]['lo'], 1e-9)) ** 2
                for name, value in values.items())
    return weight * total


def residuals(measured, reference):
    """Uncertainty-normalised residuals for every band width and landmark height."""
    out = {}
    for view, bands in reference['bands'].items():
        for band, (target_cm, sigma) in bands.items():
            out[f'{view}/{band}'] = (measured['bands'][view][band] - target_cm) / sigma
    for view, marks in reference['landmarks'].items():
        for mark, (target_cm, sigma) in marks.items():
            out[f'{view}/{mark}'] = (measured['landmarks'][mark] - target_cm) / sigma
    return out


def body_cost(measured, reference, params=None, values=None, iou_weight=BODY_IOU_WEIGHT):
    """Squared band/landmark residuals, the silhouette miss on each view, and the ridge."""
    total = float(sum(r * r for r in residuals(measured, reference).values()))
    total += iou_weight * sum(1.0 - score for score in measured['iou'].values())
    return total + (ridge(params, values, BODY_RIDGE) if params and values else 0.0)


def face_cost(measured, reference, params=None, values=None, iou_weight=FACE_IOU_WEIGHT):
    """Squared 2-D landmark residuals per registered plate, plus the bald-head silhouette miss."""
    total = 0.0
    for plate, marks in reference['plates'].items():
        for mark, (dx_sigma, dz_sigma) in marks.items():
            dx, dz = measured['plates'][plate][mark]
            total += (dx / dx_sigma) ** 2 + (dz / dz_sigma) ** 2
    total += iou_weight * sum(1.0 - score for score in measured['iou'].values())
    return total + (ridge(params, values, FACE_RIDGE) if params and values else 0.0)


def band_sigma(cm_per_px, limbs=1):
    """Segmentation uncertainty of one measured width: EDGE_PX per side, halved for paired legs."""
    return EDGE_PX * cm_per_px * np.sqrt(2.0) / limbs
