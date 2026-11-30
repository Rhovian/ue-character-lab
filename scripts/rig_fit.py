"""Fit the UE5 Mannequin skeleton to AME, and clean the skin weights for UE.

Pure Python plus numpy so the same code runs inside Blender's interpreter and in the project's
unit tests. Everything here works on point clouds and plain dicts; nothing imports bpy.

Coordinates are UE/Quinn convention throughout, in centimetres: Z up, the figure facing -Y, her
left on +X, soles on z=0. AME's source blend has her facing +Y, so the caller turns her 180
degrees about Z first.

The joints are placed in two families, because AME is in a T-pose and Quinn is in UE's A-pose:

* torso and legs - both figures stand upright here, so each Quinn joint is carried over by a
  piecewise-linear height remap through measured landmark pairs, then recentred on AME's own
  cross-section at that height. Her crotch sits at 0.551 of her height against Quinn's 0.479, so
  a single uniform scale would put the hips and the whole spine in the wrong place.
* arms and hands - a per-side similarity transform (uniform scale, rotation, translation) taking
  Quinn's shoulder/wrist/thumb frame onto AME's, applied to the whole chain including the twist
  and finger bones. The rotation part of that transform is also what takes AME back to Quinn's
  A-pose afterwards, so it is returned rather than discarded.
"""
import itertools

import numpy as np

# Bones that are not skinned and carry no anatomy: UE drives them, so they are placed by rule.
IK_BONES = ('ik_foot_root', 'ik_foot_l', 'ik_foot_r', 'ik_hand_root', 'ik_hand_gun',
            'ik_hand_l', 'ik_hand_r', 'interaction', 'center_of_mass')
# Which child defines each bone's own direction. Quinn's bone Y sits 90 degrees off every one
# of his limbs - the mannequin runs X down the bone - so a frame is only in that convention
# when its X follows the limb it belongs to. Bones with several children, and the twist bones
# that share their parent's segment, are named here rather than guessed.
def chain_children():
    spine = {'pelvis': 'spine_01', 'spine_05': 'neck_01', 'neck_01': 'neck_02', 'neck_02': 'head'}
    spine.update({f'spine_0{n}': f'spine_0{n + 1}' for n in (1, 2, 3, 4)})
    for side in ('l', 'r'):
        spine[f'clavicle_{side}'] = f'upperarm_{side}'
        spine[f'hand_{side}'] = f'middle_metacarpal_{side}'
        for stem, target in (('upperarm', 'lowerarm'), ('lowerarm', 'hand'),
                             ('thigh', 'calf'), ('calf', 'foot')):
            spine[f'{stem}_{side}'] = f'{target}_{side}'
            for twist in ('twist_01', 'twist_02'):
                spine[f'{stem}_{twist}_{side}'] = f'{target}_{side}'
        spine[f'foot_{side}'] = f'ball_{side}'
        for finger in ('index', 'middle', 'ring', 'pinky'):
            spine[f'{finger}_metacarpal_{side}'] = f'{finger}_01_{side}'
            spine[f'{finger}_01_{side}'] = f'{finger}_02_{side}'
            spine[f'{finger}_02_{side}'] = f'{finger}_03_{side}'
        spine[f'thumb_01_{side}'] = f'thumb_02_{side}'
        spine[f'thumb_02_{side}'] = f'thumb_03_{side}'
    return spine





# Every bone of the arm chain, per side, as a suffix list. These ride the similarity transform.
ARM_CHAIN = ('upperarm', 'upperarm_twist_01', 'upperarm_twist_02', 'lowerarm', 'lowerarm_twist_01',
             'lowerarm_twist_02', 'hand', 'thumb_01', 'thumb_02', 'index_metacarpal', 'index_01',
             'index_02', 'middle_metacarpal', 'middle_01', 'middle_02', 'ring_metacarpal',
             'ring_01', 'ring_02', 'pinky_metacarpal', 'pinky_01', 'pinky_02')
# UE skeletal meshes allow at most this many bone influences per vertex.
MAX_INFLUENCES = 4


def slab(points, axis, centre, half):
    return points[np.abs(points[:, axis] - centre) < half]


def crotch_height(points, midline=1.0):
    """The lowest point on the symmetry plane between the thighs: where the legs separate."""
    tall = points[:, 2].max()
    band = ((np.abs(points[:, 0]) < midline) & (points[:, 2] > .3 * tall) & (points[:, 2] < .65 * tall))
    return float(points[band, 2].min())


def armpit(points, crotch_z):
    """T-pose only: the innermost |x| slab whose lowest vertex jumps far above the crotch.

    In a T-pose the arm leaves the torso at a sharp discontinuity in the lower boundary, and that
    discontinuity separates the arm from the hip at the same |x|, which a plain threshold cannot.
    """
    reach = np.abs(points[:, 0])
    edges = np.arange(0.0, reach.max() + 4.0, 4.0)
    lows = np.array([points[(reach >= low) & (reach < low + 4.0), 2].min()
                     if ((reach >= low) & (reach < low + 4.0)).any() else -1.0 for low in edges])
    index = int(np.argmax(lows > crotch_z + 20.0))
    return float(edges[index]), float(lows[index])


def wrist(points, arm_root_x, side):
    """T-pose only: where the hand's flare ends, walking inboard from the widest knuckle slab.

    A plain "narrowest slab" search finds mid-forearm instead, because this mesh is coarse enough
    that a sparsely sampled ring reads narrower than the real wrist.
    """
    reach = side * points[:, 0]
    tip = reach.max()
    grid = np.arange(arm_root_x + .45 * (tip - arm_root_x), tip, 1.0)
    spread = []
    for low in grid:
        cut = points[(reach >= low) & (reach < low + 2.0)]
        spread.append(cut[:, 1].max() - cut[:, 1].min() if len(cut) > 2 else 0.0)
    spread = np.array(spread)
    knuckles = int(np.argmax(spread))
    inboard = np.flatnonzero(spread[:knuckles] < .6 * spread[knuckles])
    return float(grid[inboard[-1]] if len(inboard) else grid[0])


def ankle_height(points, side):
    """The narrowest lower-leg slab: the waist between the calf above and the foot below."""
    half = points[side * points[:, 0] > 0]
    grid = np.arange(4.0, 26.0, 1.0)
    spread = []
    for low in grid:
        cut = half[(half[:, 2] >= low) & (half[:, 2] < low + 2.0)]
        spread.append((cut[:, 1].max() - cut[:, 1].min()) if len(cut) > 2 else np.inf)
    return float(grid[int(np.argmin(spread))] + 1.0)


def remap(values, pairs):
    """Piecewise-linear height map through measured (quinn, ame) landmark pairs."""
    source, target = np.array([p[0] for p in pairs]), np.array([p[1] for p in pairs])
    order = np.argsort(source)
    return np.interp(values, source[order], target[order])


def recentre(joint, points, side, span=2.5, lateral=False):
    """Pull one joint onto the centre of AME's own cross-section, so it lands inside her.

    ``lateral`` recentres across x as well, for limb joints that must sit on the limb's axis; a
    spine joint keeps x=0 instead, because the mesh's own centroid there is not the symmetry plane.
    """
    cut = slab(points, 2, joint[2], span)
    if side:
        cut = cut[side * cut[:, 0] > 0]
    if len(cut) < 4:
        return joint
    out = joint.copy()
    out[1] = (cut[:, 1].min() + cut[:, 1].max()) / 2
    if lateral:
        out[0] = (cut[:, 0].min() + cut[:, 0].max()) / 2
    return out


def similarity(source, target):
    """Umeyama similarity (uniform scale, rotation, translation) from matched point triples."""
    source_mean, target_mean = source.mean(axis=0), target.mean(axis=0)
    a, b = source - source_mean, target - target_mean
    u, singular, vt = np.linalg.svd(a.T @ b / len(a))
    sign = np.sign(np.linalg.det(u @ vt))
    correct = np.diag([1.0, 1.0, sign])
    rotation = (u @ correct @ vt).T
    scale = float((singular * [1.0, 1.0, sign]).sum() / (a ** 2).sum() * len(a))
    return scale, rotation, target_mean - scale * rotation @ source_mean


def arm_frame(points, arm_root_x, wrist_x, side, floor):
    """Shoulder, wrist and thumb-side anchors for one arm, as the rows of a correspondence set.

    ``floor`` is the armpit height: at the arm root the |x| slab still contains hip as well as
    arm, and without that cut the shoulder anchor lands halfway down the torso. It applies to
    the shoulder cut alone - out at the wrist there is nothing but arm, and on a base modelled
    in an A-pose the hand hangs well below the armpit, so flooring that cut empties it.
    """
    reach = side * points[:, 0]
    shoulder = np.array([side * arm_root_x, *recentre_cross(points, reach, arm_root_x, 3.0, floor)])
    wrist_point = np.array([side * wrist_x, *recentre_cross(points, reach, wrist_x, 2.0)])
    hand = points[reach >= wrist_x]
    # The thumb is the forward-most mass of the hand; in UE convention forward is -Y.
    thumb = hand[hand[:, 1] < np.percentile(hand[:, 1], 6)].mean(axis=0)
    return np.array([shoulder, wrist_point, thumb])


def recentre_cross(points, reach, at, span, floor=-1e9):
    """The (y, z) centre of an arm cross-section taken perpendicular to the T-pose arm axis."""
    cut = points[(np.abs(reach - at) < span) & (points[:, 2] > floor)]
    return ((cut[:, 1].min() + cut[:, 1].max()) / 2, (cut[:, 2].min() + cut[:, 2].max()) / 2)


def stem(name):
    """A bone name with its side suffix removed, so the two sides sort identically."""
    return name[:-2] if name.endswith(('_l', '_r')) else name


def normalise_weights(weights, limit=MAX_INFLUENCES):
    """Keep the strongest influences per vertex, at most `limit`, renormalised to sum to one.

    A left/right pair of the same bone is kept or dropped together. A vertex on the symmetry plane
    is its own mirror partner, so after symmetrising it holds thigh_l and thigh_r at equal weight;
    capping them one at a time drops whichever the dict happened to list first and undoes the
    symmetry by the whole of that weight. Groups are taken strongest first, and a group that will
    not fit in what is left of the budget is skipped rather than ending the scan, so a single
    remaining slot can still be filled by a weaker unpaired bone.
    """
    out = {}
    for vertex, entries in weights.items():
        groups = {}
        for bone, weight in entries.items():
            if weight > 1e-5:
                groups.setdefault(stem(bone), []).append((bone, weight))
        order = sorted(groups.items(), key=lambda item: (-sum(w for _, w in item[1]), item[0]))
        kept, budget = {}, limit
        for _, members in order:
            if len(members) <= budget:
                kept.update(members)
                budget -= len(members)
        total = sum(kept.values())
        out[vertex] = {b: w / total for b, w in kept.items()} if total > 0 else {}
    return out


def strip_bones(weights, banned):
    """Drop every influence from a bone UE drives rather than skins, before renormalising."""
    banned = set(banned)
    return {v: {b: w for b, w in e.items() if b not in banned} for v, e in weights.items()}


def mirror_name(name):
    if name.endswith('_l'):
        return name[:-2] + '_r'
    return name[:-2] + '_l' if name.endswith('_r') else name


def mirror_pairs(points, tolerance=.40):
    """Reciprocal mirror partners by nearest match within ``tolerance`` centimetres.

    The tolerance covers the 3.3 mm the lead measured on the thumbs, which the symmetry snap could
    not close; the search takes the nearest candidate, so widening it cannot mis-pair a denser
    region. Only reciprocal pairs are returned: a one-way pairing averages two vertices that do
    not agree they are partners, which leaves the result less symmetric than it started.
    """
    lookup = {}
    for index, point in enumerate(points):
        lookup.setdefault(tuple(np.round(point / tolerance).astype(int)), []).append(index)
    pairs = {}
    for index, point in enumerate(points):
        mirrored = point * [-1.0, 1.0, 1.0]
        base = np.round(mirrored / tolerance).astype(int)
        best, distance = None, tolerance
        # Neighbouring cells too: a partner just across a cell boundary is still a partner.
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for candidate in lookup.get((base[0] + dx, base[1] + dy, base[2] + dz), ()):
                        gap = float(np.linalg.norm(points[candidate] - mirrored))
                        if gap < distance:
                            best, distance = candidate, gap
        if best is not None:
            pairs[index] = best
    return {i: j for i, j in pairs.items() if pairs.get(j) == i}


def symmetry_error(weights, points, tolerance=.40):
    """Worst left/right weight disagreement, and how many vertices had no mirror partner."""
    pairs = mirror_pairs(points, tolerance)
    worst = 0.0
    for index, partner in pairs.items():
        mine = weights.get(index, {})
        theirs = {mirror_name(b): w for b, w in weights.get(partner, {}).items()}
        for bone in set(mine) | set(theirs):
            worst = max(worst, abs(mine.get(bone, 0.0) - theirs.get(bone, 0.0)))
    return {'worst_abs_difference': round(worst, 6), 'paired_vertices': len(pairs),
            'unpaired_vertices': len(points) - len(pairs)}


def symmetrise(weights, points, tolerance=.40):
    """Average each vertex's weights with its mirror partner's, so the two sides deform alike.

    A vertex without a partner within ``tolerance`` centimetres keeps its own weights.
    """
    pairs = mirror_pairs(points, tolerance)
    out = {}
    for index, entries in weights.items():
        partner = pairs.get(index)
        if partner is None or partner not in weights:
            out[index] = dict(entries)
            continue
        merged = {}
        for bone, weight in entries.items():
            merged[bone] = merged.get(bone, 0.0) + weight / 2
        for bone, weight in weights[partner].items():
            name = mirror_name(bone)
            merged[name] = merged.get(name, 0.0) + weight / 2
        out[index] = merged
    return out


def axis_centre(points, joint, direction, radius, span):
    """Pull a joint onto its limb's own axis: the centre of the surface ring around it.

    The ring is the mesh points lying within ``span`` of the joint along the limb direction and
    within ``radius`` of it across. The radius matters: without it a finger joint would be
    recentred on the whole hand, and an elbow on the torso behind it.
    """
    direction = np.asarray(direction, float)
    direction = direction / max(float(np.linalg.norm(direction)), 1e-9)
    offset = points - joint
    along = offset @ direction
    across = np.linalg.norm(offset - np.outer(along, direction), axis=1)
    ring = points[(np.abs(along) < span) & (across < radius)]
    if len(ring) < 4:
        return np.array(joint, float)
    centre = ring.mean(axis=0)
    # Keep the joint where it sits along the limb; only its position across the limb is corrected.
    return centre - direction * float((centre - joint) @ direction)


def segment_distance(points, start, end):
    """Perpendicular distance from each point to the segment, and how far along it they fall."""
    span = np.asarray(end, float) - np.asarray(start, float)
    length = max(float(np.linalg.norm(span)), 1e-9)
    unit = span / length
    along = np.clip((points - start) @ unit, 0.0, length)
    return np.linalg.norm(points - (np.asarray(start, float) + np.outer(along, unit)), axis=1)


def nearest_chain(points, chains):
    """Which polyline each point lies closest to, and how far. Keeps fingers from stealing each
    other's vertices, which a plain radius around a joint cannot do when they sit 1 cm apart."""
    best = np.full(len(points), np.inf)
    owner = np.full(len(points), -1, int)
    for index, chain in enumerate(chains):
        for start, end in itertools.pairwise(chain):
            distance = segment_distance(points, start, end)
            closer = distance < best
            best[closer], owner[closer] = distance[closer], index
    return owner, best


def clusters(values, gap):
    """Split sorted 1-D values wherever they jump by more than ``gap``; return cluster means."""
    order = np.sort(values)
    if not len(order):
        return []
    out, start = [], 0
    for index in range(1, len(order) + 1):
        if index == len(order) or order[index] - order[index - 1] > gap:
            out.append(float(order[start:index].mean()))
            start = index
    return out


def ring_offset(points, joint, direction, gap=.3, reach=.8, band=.25):
    """How far along its finger a joint must slide to reach the nearest surface ring.

    The base mesh's edge loops sit at the knuckle creases, so the nearest ring is the crease.
    Only the distance along the finger is returned: the ring's own centroid is not used as the
    joint, because a band that catches a partial ring puts its centroid out near the surface.
    Centring across the finger is left to ``axis_centre``, which is iterated and cannot do that.
    """
    direction = np.asarray(direction, float)
    direction = direction / max(float(np.linalg.norm(direction)), 1e-9)
    along = (points - joint) @ direction
    window = along[np.abs(along) < reach + band]
    centres = clusters(window, gap)
    if not centres:
        return 0.0
    target = min(centres, key=abs)
    enough = int(np.count_nonzero(np.abs(along - target) < band))
    return float(target) if enough >= 4 and abs(target) <= reach else 0.0


def centring_offset(points, joint, direction, band=.45, radius=1.6):
    """How far a joint sits from the centroid of its own local cross-section, across the limb.

    The radius keeps the measurement local. Without it the band can pick up palm vertices metres
    of arc away along the finger's own assigned set, and the metric reports offsets larger than
    the hand.
    """
    direction = np.asarray(direction, float)
    direction = direction / max(float(np.linalg.norm(direction)), 1e-9)
    offsets = points - joint
    along = offsets @ direction
    across = np.linalg.norm(offsets - np.outer(along, direction), axis=1)
    near = points[(np.abs(along) < band) & (across < radius)]
    if len(near) < 4:
        return float('nan')
    offset = near.mean(axis=0) - joint
    return float(np.linalg.norm(offset - (offset @ direction) * direction))


def chain_arc(points, chain):
    """Where each point projects onto a polyline: distance along it, and distance to it."""
    chain = [np.asarray(node, float) for node in chain]
    best_along = np.zeros(len(points))
    best_gap = np.full(len(points), np.inf)
    travelled = 0.0
    for start, end in itertools.pairwise(chain):
        span = end - start
        length = max(float(np.linalg.norm(span)), 1e-9)
        unit = span / length
        along = np.clip((points - start) @ unit, 0.0, length)
        gap = np.linalg.norm(points - (start + np.outer(along, unit)), axis=1)
        closer = gap < best_gap
        best_gap[closer] = gap[closer]
        best_along[closer] = travelled + along[closer]
        travelled += length
    return best_along, best_gap


def chain_weights(arc, knots, blend=.35):
    """Trapezoid weights per bone from arc position: narrow sharing only at the joints.

    A point in the body of a segment belongs wholly to that segment's bone, and only a band of
    ``blend`` either side of a joint is shared. Linear blend skinning collapses whatever it
    averages, so a wide shared band is exactly what thins a finger segment when it flexes - and
    automatic weighting produces exactly that, plus influence from the finger next door.
    """
    knots = np.asarray(knots, float)
    weights = np.zeros((len(arc), len(knots) - 1))
    for index in range(len(knots) - 1):
        rising = np.clip((arc - (knots[index] - blend)) / (2 * blend), 0.0, 1.0)
        falling = np.clip(((knots[index + 1] + blend) - arc) / (2 * blend), 0.0, 1.0)
        weights[:, index] = rising * falling
    total = weights.sum(axis=1, keepdims=True)
    return np.divide(weights, total, out=np.zeros_like(weights), where=total > 1e-9)


def limb_radius(along, perp, owned, length, bins=6, quantile=90.0, floor=.5):
    """The limb's own cross-section radius at its start and at its end, fitted from its vertices.

    Automatic weighting bleeds arm influence across the chest and the side ribcage, so the weights
    cannot say where the arm stops. The vertices a limb owns outright can: their spread about the
    bone line is the limb's actual thickness, and a straight line through the per-band spread
    gives a taper rather than one radius for a shoulder and a wrist.
    """
    centres, radii = [], []
    for low, high in itertools.pairwise(np.linspace(0.0, length, bins + 1)):
        band = owned & (along >= low) & (along < high)
        if band.sum() >= 3:
            centres.append((low + high) / 2)
            radii.append(float(np.percentile(perp[band], quantile)))
    if len(centres) < 2:
        flat = float(np.percentile(perp[owned], quantile)) if owned.any() else floor
        return max(flat, floor), max(flat, floor)
    slope, intercept = np.polyfit(centres, radii, 1)
    return max(float(intercept), floor), max(float(intercept + slope * length), floor)


def capsule_share(points, start, end, radii, blend=4.0, overhang=None):
    """How much of each point belongs to a limb: 1 inside its tapered capsule, 0 beyond the band.

    The segment is clamped at both ends, so the shoulder end is a hemisphere: the cap above the
    joint stays with the arm, while a rib 10 cm medial of the same joint does not.

    The hand-over band lies wholly outside the capsule rather than straddling it: a vertex on the
    limb's own surface must keep all of its weight, and the band has to span several edges or the
    skin tears where one vertex follows the arm and its neighbour does not.

    ``overhang`` limits how far back past its own joint the limb may reach, which the radius
    cannot: at the hip the thigh is as thick as the pelvis is wide, so a capsule wide enough to
    hold the thigh also swallows the iliac crest five centimetres above the joint. The deltoid
    does sit above the shoulder joint, so the arm is given room and the leg is not.
    """
    start, end = np.asarray(start, float), np.asarray(end, float)
    length = max(float(np.linalg.norm(end - start)), 1e-9)
    unit = (end - start) / length
    reach = (np.asarray(points, float) - start) @ unit
    along = np.clip(reach, 0.0, length)
    perp = np.linalg.norm(points - (start + np.outer(along, unit)), axis=1)
    radius = radii[0] + (radii[1] - radii[0]) * (along / length)
    share = np.clip((radius + blend - perp) / blend, 0.0, 1.0)
    if overhang is not None:
        share = np.minimum(share, np.clip((overhang + blend + reach) / blend, 0.0, 1.0))
    return share


def rigid_fit(source, target):
    """Kabsch: the rotation and translation that best carry one point set onto another.

    Returned as ``(rotation, source_centre, target_centre)`` with the convention
    ``(source - source_centre) @ rotation + target_centre`` approximating the target. The
    determinant is forced positive, so a mirrored cloud is reported as the misfit it is rather
    than being matched by a reflection.

    Taking this fit out of a posed body is what separates proportion from pose: an idle that
    leans, sways and yaws moves every vertex without changing a single measurement.
    """
    source, target = np.asarray(source, float), np.asarray(target, float)
    source_centre, target_centre = source.mean(axis=0), target.mean(axis=0)
    u, _, vt = np.linalg.svd((source - source_centre).T @ (target - target_centre))
    rotation = u @ np.diag([1., 1., np.sign(np.linalg.det(u @ vt))]) @ vt
    return rotation, source_centre, target_centre


def aligned(source, target):
    """The source carried onto the target by its best rigid fit, and the leftover per-point gap."""
    rotation, source_centre, target_centre = rigid_fit(source, target)
    moved = (source - source_centre) @ rotation + target_centre
    return moved, np.linalg.norm(moved - target, axis=1)


def cap_influence(weights, bone, ceiling, takers):
    """Cap one bone's share of every vertex, handing the excess to the bones it shares with.

    Keeps each vertex's total, and prefers the takers the vertex already uses, in proportion;
    a vertex that uses none of them is split evenly between them.
    """
    capped = 0
    for entries in weights.values():
        excess = entries.get(bone, 0.0) - ceiling
        if excess <= 1e-4:
            continue
        entries[bone] = ceiling
        held = {name: entries.get(name, 0.0) for name in takers}
        total = sum(held.values())
        for name in takers:
            portion = held[name] / total if total > 1e-6 else 1.0 / len(takers)
            entries[name] = entries.get(name, 0.0) + excess * portion
        capped += 1
    return weights, capped


# Unreal's component space is left handed and the mesh faces +Y in it; Blender's world is right
# handed and she faces -Y. Both the world map and the bone-frame map are therefore the same
# reflection in y. The frame map was fitted from the lead's pose dump: for all 83 parented bones
# the rest offset in the parent's Blender frame is the dumped local translation with y negated,
# to within 0.09 cm, and the lengths agree exactly.
UE_WORLD = np.diag([1., -1., 1.])
UE_FRAME = np.diag([1., -1., 1.])


def ue_quaternion(xyzw):
    """Rotation matrix from UE's x, y, z, w quaternion order."""
    x, y, z, w = xyzw
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def ue_pose_target(entry):
    """A dumped bone's Blender world rotation and head position in centimetres.

    Two reflections compose to a proper rotation, so the bone frames that come out of this are
    right handed and a UE animation means on her what it means in game.
    """
    rotation = UE_WORLD @ ue_quaternion(entry['component_rotation_xyzw']) @ UE_FRAME
    return rotation, UE_WORLD @ np.asarray(entry['component_translation'], float)


# Where the outer deltoid sits, measured out from the clavicle root rather than from the shoulder
# joint, so the number means the same thing whatever is done with the pivot.
DELTOID_STATION_CM = 22.0


def shoulder_slope(local, span=13.0, fractions=(-.6, -.3, 0., .3, .6)):
    """Top of the shoulder surface at distances out from the joint, in the shoulder's own frame.

    This is the line the eye reads from the neck over the deltoid, so a shoulder that flattens
    into a shelf shows here even when its girth and its width have not moved.
    """
    out = []
    for fraction in fractions:
        x = fraction * span
        band = (np.abs(local[:, 0] - x) < 1.6) & (np.abs(local[:, 1]) < 8)
        out.append(round(float(local[band][:, 2].max()), 2) if band.sum() else None)
    return out


def deltoid_top(points, clavicle, side, station=DELTOID_STATION_CM):
    """Height of the shoulder surface above the clavicle root, at a fixed distance out from it."""
    sign = 1.0 if side == 'l' else -1.0
    band = ((np.abs(points[:, 0] - sign * station) < 1.5)
            & (np.abs(points[:, 1] - clavicle[1]) < 9)
            & (points[:, 2] > clavicle[2] - 16) & (points[:, 2] < clavicle[2] + 9))
    return round(float(points[band][:, 2].max() - clavicle[2]), 2) if band.sum() else None


def bake_share(arm_weight, capsule, low=.35, high=.75):
    """How much of each vertex the arm may carry through the one-off A-pose bake.

    Two readings of "this is arm", combined by taking whichever is more certain. The capsule is
    geometric and is what keeps the ribs out of it; the sharpened automatic weight is what keeps
    the forearm, hand and fingers in, since they are far from the upper arm's own capsule but
    unambiguously the arm's. Sharpening matters: it is the fractional automatic weight on the
    lats and the chest - a fifth to a half - that pinched them when the bake rotated the arm.
    """
    sharpened = np.clip((np.asarray(arm_weight, float) - low) / (high - low), 0.0, 1.0)
    return np.maximum(sharpened, np.asarray(capsule, float))


def pin_weights(weights, share, arm_bones, pin):
    """Weights for the A-pose bake alone: the arm keeps its own chain, everything else is pinned.

    A vertex the arm does not own outright is held, in proportion, by a bone the bake never
    turns, so it cannot move at all. Only the share band across the shoulder blends the two.
    """
    arm_bones, out = set(arm_bones), {}
    for vertex, entries in weights.items():
        portion = float(share[vertex])
        arm = {b: w for b, w in entries.items() if b in arm_bones and w > 1e-6}
        total = sum(arm.values())
        kept = {b: w / total * portion for b, w in arm.items()} if total > 1e-9 else {}
        if portion < 1.0 - 1e-6:
            kept[pin] = kept.get(pin, 0.0) + (1.0 - portion)
        out[vertex] = {b: w for b, w in kept.items() if w > 1e-6}
    return out


def band_half_widths(points, low, high):
    """How far the mesh reaches left and right in a horizontal slab, for comparing two meshes."""
    band = (points[:, 2] > low) & (points[:, 2] <= high)
    if band.sum() < 4:
        return None, None
    return (round(float(points[band][:, 0].max()), 3), round(float(-points[band][:, 0].min()), 3))


def smooth_field(values, neighbours, rounds=3, strength=.5, floor=.03):
    """Relax a per-vertex field over the mesh's own edges, then re-zero what is barely touched.

    The bake share is a product of hard anatomical gates, and a share that steps from 0 to 1
    between two vertices folds the skin where it steps - visible as a spike in the armpit.
    Relaxing it spreads the step over a few edges. The floor puts back the vertices that
    smoothing has only grazed, so the ribs stay pinned exactly rather than nearly.
    """
    out = np.clip(np.asarray(values, float), 0.0, 1.0)
    for _ in range(rounds):
        averaged = np.array([out[list(near)].mean() if len(near) else out[index]
                             for index, near in enumerate(neighbours)])
        out = (1.0 - strength) * out + strength * averaged
    out[out < floor] = 0.0
    return np.clip(out, 0.0, 1.0)


def station_profile(points, origin, stations, side, depth=9.0, band=1.2):
    """Half-width from the midline at a ladder of heights around a reference joint.

    This is how two differently built figures are compared: not vertex to vertex, which has no
    meaning across meshes, but profile against profile at the same heights.
    """
    sign = 1.0 if side == 'l' else -1.0
    out = []
    for station in np.asarray(stations, float):
        rows = ((np.abs(points[:, 2] - (origin[2] + station)) < band)
                & (np.abs(points[:, 1] - origin[1]) < depth) & (sign * points[:, 0] > 2))
        out.append(float((sign * points[rows][:, 0]).max()) if rows.sum() else np.nan)
    return np.array(out)


def inverse_skin(deltas, matrices):
    """Carry a displacement measured in the posed frame back to the bind frame.

    A morph target is a delta on the bind mesh and the engine applies it before skinning, so a
    shape designed against a pose has to come back through each vertex's own skinning matrix.
    """
    return np.einsum('vij,vj->vi', np.linalg.inv(np.asarray(matrices, float)),
                     np.asarray(deltas, float))


def profile_weights(values, table):
    """Weight at each position, from a table of (position, weight) stops, clamped at both ends.

    The measured edits - how far the shoulder girdle comes down at each distance out from the
    midline, how much the ribcage fills at each depth below the armpit - are written as tables
    of what was measured, not as formulas, so the number at each stop can be checked against the
    reference it came from.
    """
    stops = sorted(table)
    return np.interp(np.asarray(values, float), [p for p, _ in stops], [w for _, w in stops])


def roughness(motion, neighbours, rest=None):
    """How far each vertex's movement departs from its neighbours', per centimetre of spacing.

    A skin that bends smoothly moves smoothly: neighbouring vertices travel almost the same
    distance in almost the same direction. Where a weight steps from one bone to the next
    between two rows of vertices, one row swings with the limb and the next stays, and the
    silhouette grows a spike. That shows here and in no other measurement: girth, width and
    band extents all pass straight over it.

    Dividing by the rest spacing is what makes the number mean the same thing on two meshes:
    the same bend across 6 cm edges displaces twice as much as across 3 cm ones, and a base
    with coarse arms would otherwise fail a gate a finer one passes.
    """
    motion, out = np.asarray(motion, float), np.zeros(len(motion))
    rest = None if rest is None else np.asarray(rest, float)
    for index, near in enumerate(neighbours):
        if not len(near):
            continue
        gap = float(np.linalg.norm(motion[index] - motion[list(near)].mean(axis=0)))
        if rest is None:
            out[index] = gap
            continue
        spacing = float(np.linalg.norm(rest[list(near)] - rest[index], axis=1).mean())
        out[index] = gap / max(spacing, 1e-6)
    return out
