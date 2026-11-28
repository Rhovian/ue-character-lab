"""Pixel-space calibration for AME; no Blender dependency."""
import numpy as np


def detect_bounds(rgb):
    # Blender 5.3 Image.pixels exposes pixels, not silhouettes (bpy.types.Image API).
    width = rgb.shape[1]
    occupied = (rgb[:, int(width * .33):int(width * .66), :3].mean(axis=2) < .48).sum(axis=1) >= 8
    rows = np.flatnonzero(occupied)
    if len(rows) < 2:
        raise ValueError('No usable head/sole silhouette')
    return int(rows[0]), int(rows[-1])


def height_at(row, top, sole, height):
    if height <= 0 or sole <= top:
        raise ValueError('Height and silhouette span must be positive')
    return (sole - row) * height / (sole - top)


def scalp_rows(manifest):
    bald = manifest['head_details']['bald-head']['facial_xy']
    ratio = (bald['chin'][1] - bald['scalp'][1]) / (bald['chin'][1] - bald['eye'][1])
    views = manifest['views']
    rows = {v: e['facial_xy']['chin'][1] - ratio * (e['facial_xy']['chin'][1] - e['facial_xy']['eye'][1])
            for v, e in views.items() if v != 'rear'}
    rows['rear'] = (rows['front'] + views['rear']['landmarks_y']['shoulders'] -
                    views['front']['landmarks_y']['shoulders'])
    return rows


def fit_face(detail, body):
    """Uniform scale fits eye/chin HEIGHTS; translate eye midpoint. Do not warp facial proportions."""
    # NumPy 2.x arrays provide affine arithmetic, not facial landmark registration;
    # explicit 2-anchor constraints are this project's calibration convention (numpy.org/doc/2.0/reference/arrays.html).
    span = detail['chin'][1] - detail['eye'][1]
    target = body['chin'][1] - body['eye'][1]
    if span <= 0 or target <= 0:
        raise ValueError('Eye must be above chin')
    scale = target / span
    offset = np.array(body['eye']) - np.array(detail['eye']) * scale
    return scale, offset


def face_errors(detail, body, scale, offset, metres_per_pixel, mirror=False):
    result = {}
    for key in ('eye', 'nose', 'chin', 'ear'):
        delta = (np.array(detail[key]) * scale + offset - body[key]) * metres_per_pixel * 100
        delta *= [-1 if mirror else 1, -1]  # Screen-right, world-up; depth not recoverable from images.
        result[key] = {'dx_cm': float(delta[0]), 'dz_cm': float(delta[1]), 'distance_cm': float(np.linalg.norm(delta))}
    return result
