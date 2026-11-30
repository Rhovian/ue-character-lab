"""Compose framing-matched clay/plate/overlay witnesses for an MPFB build.

Append ``--dir <directory>`` to compose a different review, such as the fitted character's.
"""
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from contact_sheet import sheet

ARGS = sys.argv[1:]
OUT = Path(ARGS[ARGS.index('--dir') + 1]) if '--dir' in ARGS else ROOT / 'runs/mpfb-base/review'


def compose():
    rows, heads = [], []
    for name in ('front', 'side', 'rear', 'quarter', 'head', 'head-quarter', 'head-profile'):
        clay_path = OUT / f'{name}-clay.png'
        if not clay_path.exists():
            continue
        clay = Image.open(clay_path).convert('RGBA')
        plate = Image.open(OUT / f'{name}-plate.png').convert('RGBA')
        background = Image.new('RGBA', clay.size, '#cccccc')
        model = Image.alpha_composite(background, clay)
        reference = Image.alpha_composite(background, plate)
        overlay = Image.blend(reference, model, .65)
        overlay.save(OUT / f'{name}-over-reference.png')
        row = [(f'{name} | registered reference', reference), (f'{name} | clay', model),
               (f'{name} | 65% clay over plate', overlay)]
        skin_path = OUT / f'{name}-skin.png'
        if skin_path.exists():
            skin = Image.alpha_composite(background, Image.open(skin_path).convert('RGBA'))
            row[2:2] = [(f'{name} | skin', skin)]
            row.append((f'{name} | 50% skin over plate', Image.blend(reference, skin, .5)))
        (heads if name.startswith('head') else rows).append(row)
    if heads:
        sheet(heads, OUT / 'head-sheet.png', width=400, height=440)
    sheet(rows, OUT / 'body-sheet.png', width=380, height=535)
    print('MPFB_SHEETS', OUT / 'body-sheet.png', OUT / 'head-sheet.png')


if __name__ == '__main__':
    compose()
