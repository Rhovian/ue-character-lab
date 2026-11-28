"""Blender geometry and facial-distance gate for the separate fitting proxy."""
import hashlib
import json
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.geometry import intersect_point_tri_2d, tessellate_polygon

sys.path.insert(0, str(Path(__file__).resolve().parent))
from blender_review import ROOT, audit, review

# Explicit run06 front-view skin mask, in its 640px source review camera.
# Excludes the hairline/ears; the broader ROI diagnostic is retained separately.
FACE_MASK = [(260, 175), (380, 175), (418, 245), (420, 350), (391, 415),
             (350, 450), (290, 450), (249, 415), (220, 350), (222, 245)]


def load(path):
    previous = set(bpy.context.scene.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    return next(obj for obj in bpy.context.scene.objects if obj not in previous and obj.type == 'MESH')


def tree(obj):
    return BVHTree.FromPolygons([obj.matrix_world @ v.co for v in obj.data.vertices],
                               [tuple(p.vertices) for p in obj.data.polygons], all_triangles=True)


def facial_points(obj, center, height):
    points = [obj.matrix_world @ v.co for v in obj.data.vertices]
    points = [p for p in points if abs(p.x - center.x) < height * .22 and p.y < center.y
              and -.24 * height < p.z - center.z < .28 * height]
    if not points:
        raise ValueError('facial ROI is empty')
    triangles = tessellate_polygon([[Vector((x, y, 0)) for x, y in FACE_MASK]])
    def inside(point):
        pixel = Vector((320 + (point.x - center.x) / height / 1.15 * 640,
                        320 - (point.z - center.z) / height / 1.15 * 640))
        return any(intersect_point_tri_2d(pixel, *(Vector(FACE_MASK[index]) for index in tri)) for tri in triangles)
    points = [point for point in points if inside(point)]
    samples = [points[i] for i in np.linspace(0, len(points) - 1, min(20000, len(points)), dtype=int)]
    bvh = tree(obj)
    visible = []
    for point in samples:
        hit, _, _, _ = bvh.ray_cast(Vector((point.x, center.y - 3 * height, point.z)), Vector((0, 1, 0)))
        if hit is not None and abs(hit.y - point.y) <= height * 1e-4:
            visible.append(point)
    if len(visible) < 100:
        raise ValueError('too few front-visible facial samples')
    return visible


def main():
    metadata = json.loads((ROOT / 'runs/fitting-proxy/cleanup.json').read_text())
    for file, key in [('runs/06/model.glb', 'source_sha256'), ('runs/fitting-proxy/model.glb', 'proxy_sha256')]:
        if hashlib.sha256((ROOT / file).read_bytes()).hexdigest() != metadata[key]:
            raise ValueError(f'changed geometry: {file}')
    bpy.ops.wm.read_factory_settings(use_empty=True)
    source = load(ROOT / 'runs/06/model.glb')
    proxy = load(ROOT / 'runs/fitting-proxy/model.glb')
    corners = [source.matrix_world @ Vector(v) for v in source.bound_box]
    lo = Vector([min(v[i] for v in corners) for i in range(3)])
    hi = Vector([max(v[i] for v in corners) for i in range(3)])
    height, center = max(hi - lo), (hi + lo) / 2
    evidence = {'source_sha256': metadata['source_sha256'], 'proxy_sha256': metadata['proxy_sha256'],
                'blender_geometry': audit(proxy), 'facial_roi': {'source_front_mask_pixels': FACE_MASK, 'scope': 'central facial skin; not ears or hair',
        'x': 'center +/- .22 source height', 'y': 'in front of source bbox center',
        'z': 'center + [-.24,.28] source height', 'sampling': 'up to 20000 deterministic vertex samples, filtered by front-ray visibility within 1e-4 height'}}
    for label, a, b in [('source_to_proxy', source, proxy), ('proxy_to_source', proxy, source)]:
        bvh = tree(b)
        points = facial_points(a, center, height)
        distances = np.array([bvh.find_nearest(p)[3] for p in points])
        evidence[label] = {'samples': len(points), 'p95': float(np.percentile(distances, 95)),
                           'p99': float(np.percentile(distances, 99)), 'max': float(distances.max()),
                           'outlier_pixels': [[round(320 + (p.x - center.x) / height / 1.15 * 640, 1),
                                               round(320 - (p.z - center.z) / height / 1.15 * 640, 1),
                                               round(float(d), 6)] for p, d in zip(points, distances, strict=True)
                                              if d > 4 * metadata['pitch']]}
    geo = evidence['blender_geometry']
    evidence['passed'] = (all(geo[key] == 0 for key in ['boundary_edges', 'nonmanifold_edges', 'degenerate_faces'])
                          and all(evidence[key]['p95'] <= 2 * metadata['pitch'] and
                                  evidence[key]['p99'] <= 4 * metadata['pitch']
                                  for key in ['source_to_proxy', 'proxy_to_source']))
    (ROOT / 'runs/fitting-proxy/validation.json').write_text(json.dumps(evidence, indent=2) + '\n')
    print(json.dumps(evidence, indent=2), flush=True)
    if not evidence['passed']:
        raise ValueError('proxy failed geometry or facial-distance gate; see validation.json')
    review('fitting-proxy')


if __name__ == '__main__':
    main()
