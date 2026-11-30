"""Cache the registered reference masks for the MPFB fit, outside Blender.

Blender 5.3 ships numpy but not scipy, PIL or cv2, so the hair/arm-occlusion masks of
``body_fit`` and the grab-cut bald-head mask of ``head_fit`` are built once here and written to
``runs/mpfb-fit/reference.npz``. Only the reference side of the comparison is cached; the model
silhouette is rasterised inside Blender on every optimiser evaluation.
"""
import json
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from scripts.body_fit import BANDS, masks
from scripts.head_fit import LANDMARKS, reference_mask
from scripts.mpfb_objective import band_sigma

OUT = ROOT / 'runs/mpfb-fit'
# body_fit reads the unmirrored side plate from its own output directory; reuse the prepared copy.
SIDE_PREPARED = ROOT / 'runs/body-blockout/side-prepared.png'
# Annotation uncertainty per landmark family, in reference pixels. The manifest states these for the
# bald plate only; the same manual precision is assumed on the body plates, where a pixel is coarser.
FAMILY = {'eye': 'eye', 'mouth': 'nose', 'ear': 'ear', 'nose': 'nose', 'chin': 'chin'}
SCALP_PX = 10  # manifest: "Bald scalp outline annotated at y=122 +/-10px".


def prepared(view):
    source = SIDE_PREPARED if view == 'side' else ROOT / f'runs/blender-reference/{view}-prepared.png'
    pixels = np.array(Image.open(source).convert('RGB'))
    # Same floor extension as body_fit.review: the prepared plates bake the caption cutouts to black.
    pixels[1310:, :285], pixels[1310:, 760:] = pixels[1310:, 285:286], pixels[1310:, 759:760]
    return pixels


def body_reference(arrays, scales, landmarks):
    """Reference silhouettes and the per-band target widths body_fit scores the model against."""
    report = {}
    for view in ('front', 'side', 'rear'):
        ref, valid = masks(prepared(view), view)
        arrays[f'body/{view}/ref'], arrays[f'body/{view}/valid'] = ref, valid
        cm_px = scales[view]
        rows = (landmarks[view]['sole_px'] - np.arange(ref.shape[0])) * cm_px
        columns = (np.arange(ref.shape[1]) + .5 - ref.shape[1] / 2) * cm_px
        bands = {}
        for name, (height, window) in BANDS.items():
            selected = abs(rows - height) <= 1
            inside = abs(columns) <= (40 if view == 'side' else window)
            limbs = 2 if height < 80 and view != 'side' else 1
            arrays[f'body/{view}/{name}/rows'] = np.flatnonzero(selected)
            arrays[f'body/{view}/{name}/cols'] = np.flatnonzero(inside)
            width = np.count_nonzero(ref[selected][:, inside] & valid[selected][:, inside], axis=1)
            bands[name] = [float(width.mean() * cm_px / limbs), band_sigma(cm_px, limbs), limbs]
        report[view] = {'cm_per_px': cm_px, 'size': list(ref.shape), 'bands': bands,
                        'sole_px': landmarks[view]['sole_px']}
    return report


def head_reference(arrays, manifest):
    """head_fit's own reference masks and landmark annotations, with their per-family uncertainty."""
    report = {}
    for view in ('bald-head', 'front', 'side'):
        pixels = np.array(Image.open(ROOT / f'references/{view}.png').convert('RGB'))
        ref, valid = reference_mask(pixels, view)
        arrays[f'head/{view}/ref'], arrays[f'head/{view}/valid'] = ref, valid
        entry = manifest['head_details' if view == 'bald-head' else 'views'][view]
        # Only the bald plate annotates facial uncertainty; the body plates reuse it, so a landmark
        # there is looser in centimetres by exactly the ratio of the two plates' pixel scales.
        anchors = entry['facial_xy']
        sigma = manifest['head_details']['bald-head']['uncertainty_px']
        points = {**LANDMARKS[view], **{k: anchors[k] for k in ('nose', 'chin', 'scalp') if k in anchors}}
        report[view] = {'size': list(ref.shape), 'profile': view == 'side', 'eye_x': anchors['eye'][0],
                        'points': {k: list(v) for k, v in points.items()},
                        'sigma_px': {k: SCALP_PX if k == 'scalp' else sigma[FAMILY[k.split('_')[0]]]
                                     for k in points}}
    return report


def prepare():
    OUT.mkdir(parents=True, exist_ok=True)
    scales = json.loads((ROOT / 'runs/body-blockout/geometry.json').read_text())['cm_per_px']
    landmarks = json.loads((ROOT / 'runs/blender-reference/landmarks.json').read_text())
    manifest = json.loads((ROOT / 'references/manifest.json').read_text())
    arrays = {}
    report = {'body': body_reference(arrays, scales, landmarks), 'head': head_reference(arrays, manifest)}
    (OUT / 'body').mkdir(exist_ok=True)
    shutil.copyfile(SIDE_PREPARED, OUT / 'body/side-prepared.png')
    np.savez_compressed(OUT / 'reference.npz', **arrays)
    (OUT / 'reference.json').write_text(json.dumps(report, indent=2) + '\n')
    for view, entry in report['body'].items():
        print('PREP', view, entry['size'], {k: round(v[0], 2) for k, v in entry['bands'].items()}, flush=True)
    print('PREP head', {k: v['size'] for k, v in report['head'].items()}, flush=True)


if __name__ == '__main__':
    prepare()
