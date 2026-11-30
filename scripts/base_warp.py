"""Bounded landmark-driven deformation of the PolyOne female base mesh, and its A-pose.

Pure Python plus numpy so the same code runs inside Blender's interpreter (no scipy, PIL or cv2)
and in the project's unit tests. The base has no shape sliders and no rig, so the MPFB fit's
normalised morph weights have no analogue here: every parameter below is a bounded geometric
deformation of the rest (T-pose) mesh in reference-scene centimetres. Three families:

* ``w/`` ``d/`` ``y/`` - horizontal scale, depth scale and depth shift at one control height,
  smoothstep-interpolated along height so the surface stays C1 and each band stays local.
* ``z/`` - the log stretch factor of the height remap at one control height. The remap integrates
  ``exp`` of this field, so it is strictly monotone by construction and cannot fold the figure.
* facial handles - one Gaussian-weighted translation or single-axis scale about a named anchor.

Topology, vertex order and UVs are never touched; only coordinates move. Every parameter is
mirror symmetric about x=0 by construction: scales act about each region's own centre line and
the two limb poses are applied with the sign of the side they act on.
"""
import math

import numpy as np

HEIGHT_CM = 176.784
# Control heights in centimetres of the fitted height. The eight interior heights are exactly
# body_fit.BANDS, so every width parameter has one measured band width answering it.
BAND_CM = {'sole': 0.0, 'ankle': 13.0, 'calf': 38.0, 'knee': 53.0, 'thigh': 78.0, 'crotch': 90.0,
           'hips': 96.0, 'waist': 119.0, 'chest': 132.0, 'shoulders': 143.0, 'chin': 154.24,
           'crown': HEIGHT_CM}
BANDS = tuple(BAND_CM)
# T-pose arms are horizontal, so the fitted pose is a real excursion rather than a correction:
# the ridge pulls arm_pitch towards a plain A-pose instead of towards the source T-pose. The thigh
# rotates the whole leg rigidly, so one degree of adduction already moves the ankle 1.7 cm; the
# source stance is close to the reference's, hence the much smaller neutral and range.
# The source T-pose holds the palms flat to the floor; a plain A-pose turns them to face the
# thighs, with the backs of the hands to the camera, which is what the frontal plates show.
DEFAULTS = {'arm_pitch': 45.0, 'leg_adduct': .8, 'arm_roll': -85.0}
# Height-remap integration grid, in centimetres. 0.5 cm is far below the band spacing.
GRID = np.arange(0.0, 240.0, .5)
# name, anchor, radius cm, axis (None = isotropic), kind, bound. Radii are kept near the feature's
# own size so a handle shapes its feature without dragging the next one with it.
FACE_HANDLES = (
    ('eye_scale', 'eye', 3.6, None, 'scale', .30),
    ('eye_sep', 'eye', 3.6, 0, 'move', 1.5),
    ('eye_lift', 'eye', 3.6, 2, 'move', 1.5),
    ('eye_depth', 'eye', 3.6, 1, 'move', 1.2),
    ('nose_lift', 'nose', 2.8, 2, 'move', 1.5),
    ('nose_depth', 'nose', 2.8, 1, 'move', 1.5),
    ('nose_width', 'nose', 2.8, 0, 'scale', .30),
    ('mouth_width', 'mouth', 2.6, 0, 'move', 1.2),
    ('mouth_lift', 'mouth', 2.8, 2, 'move', 1.5),
    ('mouth_depth', 'mouth', 2.8, 1, 'move', 1.0),
    ('chin_lift', 'chin', 3.2, 2, 'move', 2.0),
    ('chin_depth', 'chin', 3.2, 1, 'move', 2.0),
    ('chin_width', 'chin', 3.2, 0, 'scale', .25),
    ('jaw_width', 'jaw', 4.2, 0, 'scale', .25),
    ('cheek_depth', 'cheek', 3.8, 1, 'move', 1.2),
    ('cheek_width', 'cheek', 3.8, 0, 'scale', .25),
    ('skull_width', 'head', 9.0, 0, 'scale', .22),
    ('skull_depth', 'head', 9.0, 1, 'scale', .22),
    ('skull_taper', 'vertex', 6.5, 0, 'scale', .25),
    ('skull_lift', 'crown', 8.0, 2, 'move', 2.5),
)
ANCHORS = tuple(dict.fromkeys(handle[1] for handle in FACE_HANDLES))
# Anchors the base mesh carries on both sides; the rest sit on the symmetry plane.
SIDED = ('eye', 'mouth', 'jaw', 'cheek')


def body_params(scale=.45, depth=5.0, stretch=.30):
    """Bounded band scales, the monotone height stretch, leg stance, arm girth and the two poses."""
    # The pattern search walks the parameters in order, so the two poses come first: they place
    # whole limbs, and bands fitted around a wrongly placed arm hold it there.
    # arm_pitch is measured from the source T-pose, where 0 is horizontal and 90 is straight down.
    # arm_roll is held inside the anatomical pronation range. A silhouette constrains it only
    # through the projected width of a hand, which is weak enough that a free bound simply runs
    # out to hyper-pronation; -90 is palms back, which is what the frontal plates show.
    params = {'arm_pitch': {'lo': 18.0, 'hi': 72.0}, 'arm_roll': {'lo': -100.0, 'hi': -60.0},
              'leg_adduct': {'lo': -1.0, 'hi': 4.0}, 'stance': {'lo': -3.0, 'hi': 3.0},
              'arm_thick': {'lo': -scale, 'hi': scale}}
    for name in BANDS:
        params[f'w/{name}'] = {'lo': -scale, 'hi': scale}
        params[f'd/{name}'] = {'lo': -scale, 'hi': scale}
        params[f'y/{name}'] = {'lo': -depth, 'hi': depth}
        params[f'z/{name}'] = {'lo': -stretch, 'hi': stretch}
    return params


def face_params():
    return {name: {'lo': -bound, 'hi': bound} for name, _, _, _, _, bound in FACE_HANDLES}


def defaults(params):
    """The undeformed base, except for the two poses whose neutral is a plain A-pose."""
    return {name: DEFAULTS.get(name, 0.0) for name in params}


def ridge(params, values, weight):
    """Squared pull towards the defaults, measured in each parameter's own bounded units."""
    return weight * sum(((value - DEFAULTS.get(name, 0.0)) /
                         max(params[name]['hi'] - params[name]['lo'], 1e-9)) ** 2
                        for name, value in values.items())


def smoothstep(x):
    t = np.clip(x, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def ramp(z, heights, values):
    """C1 smoothstep interpolation of per-band values along height, held constant outside."""
    index = np.clip(np.searchsorted(heights, z) - 1, 0, len(heights) - 2)
    span = np.maximum(heights[index + 1] - heights[index], 1e-9)
    blend = smoothstep((z - heights[index]) / span)
    return values[index] * (1.0 - blend) + values[index + 1] * blend


def height_map(z, geom, values):
    """Strictly monotone height remap: the integral of a smoothly banded, strictly positive rate."""
    rate = np.exp(ramp(GRID, geom['heights'], np.array([values[f'z/{n}'] for n in BANDS])))
    mapped = np.concatenate([[0.0], np.cumsum((rate[1:] + rate[:-1]) * .5 * np.diff(GRID))])
    return np.interp(z, GRID, mapped)


def arm_blend(points, geom):
    """Per-vertex arm membership: far enough out along x, and high enough to be past the hips."""
    return (smoothstep((np.abs(points[:, 0]) - geom['arm_root_x'] + 4.0) / 10.0) *
            smoothstep((points[:, 2] - geom['armpit_z'] + 6.0) / 6.0))


def band_warp(points, geom, values):
    """Banded horizontal/depth scale and depth shift, each about its own region's centre line."""
    z = points[:, 2]
    pull = {key: ramp(z, geom['heights'], np.array([values[f'{key}/{n}'] for n in BANDS]))
            for key in ('w', 'd', 'y')}
    side = np.where(points[:, 0] >= 0, 1.0, -1.0)
    # Below the crotch the two legs each scale about their own axis; a single midline centre would
    # splay them apart instead of thinning them. The smoothstep hands over across the crotch.
    leg = smoothstep((geom['crotch_z'] + 8.0 - z) / 16.0)
    centre_x = side * np.interp(z, geom['axis_z'], geom['axis_x']) * leg
    centre_y = np.interp(z, geom['axis_z'], geom['axis_y'])
    out = np.empty_like(points)
    out[:, 0] = centre_x + (points[:, 0] - centre_x) * (1.0 + pull['w']) + side * values['stance'] * leg
    out[:, 1] = centre_y + (points[:, 1] - centre_y) * (1.0 + pull['d']) + pull['y']
    out[:, 2] = height_map(z, geom, values)
    return out


def arm_warp(points, geom, values, shift):
    """Arms ride the shoulder rigidly and take one girth scale and one roll about their long axis.

    The roll is a wrist/forearm degree of freedom the single shoulder bone cannot supply. Without
    it the T-pose palms stay facing the floor through any amount of pitch, which reads as a blade
    edge-on in the frontal plates and is not the pose any reference shows.
    """
    side = np.where(points[:, 0] >= 0, 1.0, -1.0)
    reach = np.abs(points[:, 0])
    axis_y = np.interp(reach, geom['arm_x'], geom['arm_y'])
    axis_z = np.interp(reach, geom['arm_x'], geom['arm_z'])
    girth = 1.0 + values['arm_thick']
    dy, dz = (points[:, 1] - axis_y) * girth, (points[:, 2] - axis_z) * girth
    # Not mirrored by side: reflection in x leaves y alone, so the mirror-symmetric roll is the
    # same signed turn on both arms. That is also the anatomy, both palms facing the same way.
    cos, sin = math.cos(math.radians(values['arm_roll'])), math.sin(math.radians(values['arm_roll']))
    out = points.copy()
    out[:, 0] = points[:, 0] + side * shift[0]
    out[:, 1] = axis_y + cos * dy - sin * dz + shift[1]
    out[:, 2] = axis_z + sin * dy + cos * dz + shift[2]
    return out


def rest_shape(points, geom, values):
    """The body shape warp: bands everywhere, blended into the arms' own rigid-plus-girth rule."""
    band = band_warp(points, geom, values)
    pivot = np.array([[geom['shoulder'][0], geom['shoulder'][1], geom['shoulder'][2]]])
    shift = (band_warp(pivot, geom, values) - pivot)[0]
    weight = arm_blend(points, geom)[:, None]
    return band * (1.0 - weight) + arm_warp(points, geom, values, shift) * weight


def face_warp(points, anchors, values):
    """Sum of Gaussian handles: each a local translation or a single-axis scale about its anchor."""
    out = points.copy()
    for name, anchor, radius, axis, kind, _ in FACE_HANDLES:
        amount = values.get(name, 0.0)
        if abs(amount) < 1e-9:
            continue
        for centre in anchors[anchor]:
            weight = np.exp(-(np.linalg.norm(points - centre, axis=1) / radius) ** 2) * amount
            if kind == 'move':
                # A sideways handle on a sided anchor moves each side outward, not both one way.
                out[:, axis] += weight * ((1.0 if centre[0] >= 0 else -1.0) if axis == 0 else 1.0)
            elif axis is None:
                out += weight[:, None] * (points - centre)
            else:
                out[:, axis] += weight * (points[:, axis] - centre[axis])
    return out


def rotate(points, pivot, degrees, weight):
    """Rotate about the +Y axis through (+-pivot_x, pivot_z) by weight*degrees, mirrored by side.

    This is one blended bone per limb: the weight is the skinning weight a rigger would reuse, and
    negating the angle undoes the pose exactly, so the source T-pose is always recoverable.
    """
    side = np.where(points[:, 0] >= 0, 1.0, -1.0)
    angle = np.radians(degrees) * weight * side
    dx, dz = points[:, 0] - side * pivot[0], points[:, 2] - pivot[1]
    cos, sin = np.cos(angle), np.sin(angle)
    out = points.copy()
    out[:, 0] = side * pivot[0] + cos * dx + sin * dz
    out[:, 2] = pivot[1] - sin * dx + cos * dz
    return out


def joints(geom, values):
    """The three pose pivots carried through the shape warp, so they stay on the body they move."""
    return rest_shape(np.array([[geom['shoulder'][0], geom['shoulder'][1], geom['shoulder'][2]],
                                [geom['hip'][0], 0.0, geom['hip'][1]],
                                [geom['ankle'][0], 0.0, geom['ankle'][1]]]), geom, values)


def pose(points, rest, geom, values):
    """T-pose to A-pose: arms pitch about the shoulder, thighs adduct, feet counter-rotate level.

    Both the blend weights and the pivots behave as a skin cluster's do: the weights are bound on
    the rest mesh, and the joints ride the shape warp. Reading the weights off the warped points
    instead would silently switch a limb off as soon as the height remap moved it past its gate.
    """
    shoulder, hip, ankle = joints(geom, values)
    out = rotate(points, (shoulder[0], shoulder[2]), values['arm_pitch'], arm_blend(rest, geom))
    leg = smoothstep((geom['crotch_z'] + 6.0 - rest[:, 2]) / 12.0)
    out = rotate(out, (hip[0], hip[2]), values['leg_adduct'], leg)
    turned = rotate(ankle[None, :], (hip[0], hip[2]), values['leg_adduct'], np.ones(1))[0]
    heel = smoothstep((geom['ankle'][1] + 4.0 - rest[:, 2]) / 8.0) * leg
    return rotate(out, (turned[0], turned[2]), -values['leg_adduct'], heel)


def apply(points, geom, anchors, values):
    """Shape, then face handles about the moved anchors, then the pose. Anchors are rest points."""
    moved = {name: rest_shape(np.asarray(centres, float), geom, values)
             for name, centres in anchors.items()}
    return pose(face_warp(rest_shape(points, geom, values), moved, values), points, geom, values)


def eyeball_scale(geom, values, eye_z):
    """Uniform scale for the separate eyeballs: the socket handle times the skull's own band scale.

    The warp field is anisotropic, so pushing the eyeballs through it would shear them out of
    round. They take the field's displacement at their own centre and this one uniform scale.
    """
    band = ramp(np.array([eye_z]), geom['heights'],
                np.array([values[f'w/{n}'] for n in BANDS]))[0]
    return (1.0 + values.get('eye_scale', 0.0)) * (1.0 + band)
