"""Build a reversible fitting proxy from run06 using unsigned surface occupancy.

Run with the trellis2mlx venv Python, then render with Blender for visual acceptance.
"""
import hashlib
import json
from pathlib import Path

import numpy as np
import trimesh
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'runs/06/model.glb'
TARGET = ROOT / 'runs/fitting-proxy'
EXPECTED_SHA = '867c511548821765459e41bf3e79696e0186e7a011f4986777975e210a390987'
VOXEL_RESOLUTION = 384


def main():
    source_sha = hashlib.sha256(SOURCE.read_bytes()).hexdigest()
    if source_sha != EXPECTED_SHA:
        raise ValueError('run06 source changed; review before rebuilding this proxy')
    TARGET.mkdir(parents=True, exist_ok=True)
    source = trimesh.load(SOURCE, force='mesh', process=False)
    height = float(source.extents.max())
    pitch = height / VOXEL_RESOLUTION
    print(f'Surface occupancy: pitch={pitch}', flush=True)
    # Trimesh 5.2.2 runtime version is recorded below. Native subdivide voxelization samples
    # unsigned surface occupancy, avoiding signed-volume interpretation of open sheets.
    # trimesh/voxel/creation.py: voxelize_subdivide; voxel/base.py: marching_cubes
    # explicitly returns index-space geometry; apply voxel.transform after reconstruction.
    voxel = source.voxelized(pitch=pitch, method='subdivide')
    matrix = ndimage.binary_closing(np.pad(voxel.matrix, 2), iterations=1)
    matrix = ndimage.binary_fill_holes(matrix)
    proxy = trimesh.voxel.ops.matrix_to_marching_cubes(matrix)
    proxy.apply_translation([-2, -2, -2])
    proxy.apply_transform(voxel.transform)
    labels = trimesh.graph.connected_component_labels(proxy.face_adjacency, node_count=len(proxy.faces))
    sizes = np.bincount(labels)
    removed_faces = int(len(proxy.faces) - sizes.max())
    proxy.update_faces(labels == sizes.argmax())
    proxy.remove_unreferenced_vertices()
    trimesh.smoothing.filter_taubin(proxy, lamb=0.5, nu=0.53, iterations=10)
    if not proxy.is_watertight or not proxy.is_winding_consistent or proxy.body_count != 1:
        raise ValueError('reconstructed proxy failed connected/watertight/winding gate')
    proxy.visual = trimesh.visual.ColorVisuals(mesh=proxy, face_colors=[180, 180, 180, 255])
    proxy.export(TARGET / 'model.glb')
    obj = proxy.copy()
    obj.apply_scale(30 / height)
    obj.export(TARGET / 'head-proxy-cm.obj')
    reference = TARGET / 'reference'
    reference.mkdir(exist_ok=True)
    source.copy().apply_scale(30 / height).export(reference / 'source-06-cm.obj')
    metadata = {
        'source': str(SOURCE), 'source_sha256': source_sha, 'trimesh': trimesh.__version__,
        'method': 'subdivide surface occupancy; one-voxel closing; fill holes; marching cubes; largest face component; Taubin smooth',
        'taubin_iterations': 10,
        'voxel_resolution': VOXEL_RESOLUTION, 'pitch': pitch, 'removed_component_faces': removed_faces,
        'vertices': len(proxy.vertices), 'faces': len(proxy.faces), 'watertight': bool(proxy.is_watertight),
        'winding_consistent': bool(proxy.is_winding_consistent), 'components': int(proxy.body_count),
        'obj_assumed_height_cm': 30, 'obj_axes': 'Y up, +Z front (source GLB coordinates)',
        'proxy_sha256': hashlib.sha256((TARGET / 'model.glb').read_bytes()).hexdigest(),
        'limitations': ['neutral vertex color; no source UV/albedo', 'voxel reconstruction alters small features',
                        'hair, brows and eye artifacts are not anatomical repairs',
                        'OBJ scale is assumed, not a measured human scan',
                        'dense proxy retained because 500K simplification broke topology'],
    }
    (TARGET / 'cleanup.json').write_text(json.dumps(metadata, indent=2) + '\n')
    print(json.dumps(metadata, indent=2), flush=True)


if __name__ == '__main__':
    main()
