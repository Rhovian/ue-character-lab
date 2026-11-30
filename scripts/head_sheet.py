"""Compose the shaded head review sheet from the studio renders and the identically framed reference plates."""
import json
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from contact_sheet import sheet

OUT = ROOT / 'runs/head-model/review'
ROWS = [('front', 'bald-head', 'head-front-2', 'Front'),
        ('quarter', 'head-front-1', 'head-front-2', 'Three-quarter'),
        ('profile', 'side', 'head-side', 'Profile')]


def crop_box(plate, frame):
    """Pixels of a registered plate covering the model's world box: depth for profiles, midline for fronts."""
    scale, (width, height) = plate['scale_cm_px'], plate['size_px']
    half = frame['half_cm']
    centre = frame['centre_cm'][1 if plate['profile'] else 0] - plate['centre_cm']
    return (width / 2 + (centre - half) / scale, height / 2 - (frame['top_cm'] - plate['height_cm']) / scale,
            width / 2 + (centre + half) / scale, height / 2 - (frame['bottom_cm'] - plate['height_cm']) / scale)


def plate_crop(plate, frame):
    image = Image.open(ROOT / plate['file']).convert('RGB').crop(tuple(round(v) for v in crop_box(plate, frame)))
    return image.resize(tuple(frame['render_size']), Image.LANCZOS)


def before_after():
    """Pair each panel with the same view rendered from an earlier builder, when a baseline run exists."""
    if not (OUT / 'baseline/review.json').exists():
        return
    panels = [[(f'{label} | before', Image.open(OUT / f'baseline/{view}-{tone}.png').convert('RGB')),
               (f'{label} | after', Image.open(OUT / f'{view}-{tone}.png').convert('RGB'))]
              for view, _, _, label in ROWS for tone in ('clay',)]
    sheet(panels, OUT / 'before-after-sheet.png', width=460, height=506)
    print('wrote', OUT / 'before-after-sheet.png', flush=True)


def compose():
    record = json.loads((OUT / 'review.json').read_text())
    frame, plates = record['frame'], record['plates']
    panels = []
    for view, primary, secondary, label in ROWS:
        clay = Image.open(OUT / f'{view}-clay.png').convert('RGB')
        skin = Image.open(OUT / f'{view}-skin.png').convert('RGB')
        reference = plate_crop(plates[primary], frame)
        aside = plate_crop(plates[secondary], frame)
        note = 'detail plate, disagrees with the body profile' if secondary == 'head-side' else 'second front plate'
        panels.append([(f'{label} | {primary}.png', reference), (f'{label} | model clay', clay),
                       (f'{label} | model skin', skin),
                       (f'{label} | 50/50 skin over {primary}' if view == 'front' else f'{secondary}.png | {note}',
                        Image.blend(reference, skin, .5) if view == 'front' else aside)])
    sheet(panels, OUT / 'shaded-review-sheet.png', width=400, height=440)
    print('wrote', OUT / 'shaded-review-sheet.png', flush=True)
    before_after()


if __name__ == '__main__':
    compose()
