"""Measure rendered alpha against visible anatomy in the registered AME body photographs."""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'runs/body-blockout'
# Height and horizontal half-window (cm). Isolate the trunk from A-pose arms at chest/waist/hip.
BANDS = {'shoulders': (143, 24), 'chest': (132, 14), 'waist': (119, 23), 'hips': (96, 25),
         'thigh': (78, 24), 'knee': (53, 21), 'calf': (38, 20), 'ankle': (13, 15)}

# Outlines in the original side plate's top-left pixel coordinates. Both hanging arms occlude the profile.
SIDE_ARMS = [
    [(479,247),(458,247),(438,255),(422,267),(411,285),(409,303),(414,318),(426,335),(427,361),
     (430,389),(430,405),(435,425),(429,452),(428,489),(426,518),(422,538),(414,557),(404,577),
     (398,604),(389,625),(375,645),(373,656),(382,658),(395,650),(408,629),(403,650),(399,669),
     (403,677),(411,676),(423,652),(427,681),(430,698),(441,700),(447,691),(445,665),(457,681),
     (467,683),(471,677),(479,683),(487,677),(481,660),(465,630),(458,601),(456,565),(466,527),
     (479,498),(490,470),(493,444),(489,416),(487,402),(490,371),(488,343),(489,327),(495,313),
     (500,291),(495,270)],
    [(332,553),(322,567),(318,587),(316,606),(302,629),(295,639),(300,646),(310,642),(317,631),
     (311,646),(317,651),(327,646),(332,633),(328,653),(333,663),(341,660),(346,641),(341,612)],
]


def iou(model, ref, valid):
    union = np.count_nonzero((model | ref) & valid)
    return float(np.count_nonzero(model & ref & valid) / union) if union else None


def band_width(model, ref, valid, rows, cols, cm_px, limbs):
    """Mean occupied width on observable pixels. For paired legs return the mean width of one leg."""
    selected = valid[rows][:, cols]
    widths = [np.count_nonzero(m[rows][:, cols] & selected, axis=1).mean() * cm_px / limbs for m in (model, ref)]
    full_width = np.count_nonzero(model[rows][:, cols], axis=1).mean() * cm_px / limbs
    return {'model_cm': widths[0], 'reference_cm': widths[1], 'error_cm': widths[0] - widths[1],
            'full_model_cm': full_width}


def polygons(shape, outlines):
    plate = Image.new('1', shape[::-1])
    for outline in outlines:
        ImageDraw.Draw(plate).polygon(outline, fill=1)
    return np.asarray(plate)


def masks(rgb, view):
    r, _, b = rgb.astype(np.int16).transpose(2, 0, 1)
    peak = rgb.max(axis=2)
    figure = (r - b >= -3) | (peak < 150)  # Warm figure or dark hair against the cool neutral backdrop.
    labels, _ = ndimage.label(figure)
    figure = labels == np.argmax(np.bincount(labels.ravel())[1:]) + 1
    y, x = np.indices(figure.shape)
    # Dark hair ROI bounded by hand at the shoulders, bust and crotch; keep dark cloth and facial features.
    if view == 'front':
        face = [(400,115),(421,77),(448,70),(474,92),(488,118),(488,149),(500,122),(515,137),
                (505,156),(489,166),(482,187),(472,201),(475,236),(487,253),(404,253),(414,228),
                (412,201),(395,181),(389,150),(390,130)]
        hair = ((y < 254) & ~polygons(figure.shape, [face]) |
                (y >= 245) & (y < 600) & (((x > 279) & (x < 406)) | ((x > 472) & (x < 611))) |
                (y > 682) & (y < 758) & (abs(x - 440) < 14))
    elif view == 'rear':
        hair = (y < 205) | (y < 274) & ((x < 407) | (x > 484)) | (y < 413) & (x > 536) & (x < 555)
    else:
        face = [(348,78),(354,74),(385,107),(399,132),(405,181),(399,198),(369,209),(359,204),
                (355,188),(344,182),(343,172),(336,166),(336,155),(348,136),(344,115),(340,101)]
        ear_neck = [(422,118),(432,120),(448,141),(447,160),(437,177),(440,205),(458,228),
                    (482,249),(477,261),(402,263),(413,232),(405,205),(414,182),(420,153)]
        hair = ((y < 249) & ~polygons(figure.shape, [face, ear_neck]) |
                (y >= 240) & (y < 406) & (x < 405) |
                (y >= 397) & (y < 577) & (x < 346) | (y < 368) & (x > 487))
    unknown = ndimage.binary_dilation(hair & (peak < 100), iterations=2)
    if view == 'side':
        unknown |= polygons(figure.shape, SIDE_ARMS)
    return figure, ~unknown


def review(out=OUT):
    scales = json.loads((out / 'geometry.json').read_text())['cm_per_px']
    landmarks = json.loads((ROOT / 'runs/blender-reference/landmarks.json').read_text())
    results, panels = {}, []
    for view in ('front', 'side', 'rear'):
        directory = out if view == 'side' else ROOT / 'runs/blender-reference'
        pixels = np.array(Image.open(directory / f'{view}-prepared.png').convert('RGB'))
        # The prepared RGB plates bake the caption cutouts to black. Extend only the floor in those corners.
        pixels[1310:, :285], pixels[1310:, 760:] = pixels[1310:, 285:286], pixels[1310:, 759:760]
        src = Image.fromarray(pixels)
        clay = Image.open(out / f'{view}-clay.png').convert('RGBA')
        fit = Image.open(out / 'side-no-arms-clay.png') if view == 'side' else clay
        model = np.asarray(fit)[:, :, 3] >= 128
        ref, valid = masks(np.asarray(src), view)
        cm_px = scales[view]
        z = (landmarks[view]['sole_px'] - np.arange(src.height)) * cm_px
        x = (np.arange(src.width) + .5 - src.width / 2) * cm_px
        bands = {name: band_width(model, ref, valid, abs(z - height) <= 1,
                                  abs(x) <= (40 if view == 'side' else window), cm_px,
                                  2 if height < 80 and view != 'side' else 1)
                 for name, (height, window) in BANDS.items()}
        score = iou(model, ref, valid)
        if score is None:
            raise ValueError(f'{view} has no observable silhouette')
        results[view] = {'iou': score, 'bands': bands}
        alpha = clay.getchannel('A')
        overlay = Image.composite(Image.blend(src, clay.convert('RGB'), .43), src, alpha)
        edge = np.asarray(alpha) >= 128
        contour = edge ^ ndimage.binary_erosion(edge, iterations=2)
        overlay.paste('#00767d', mask=Image.fromarray(contour))
        overlay.save(out / f'{view}-overlay.png')
        diff = np.full((*ref.shape, 3), 235, np.uint8)
        diff[model & ref], diff[ref & ~model], diff[model & ~ref], diff[~valid] = (
            (68, 92, 99), (208, 86, 43), (28, 154, 177), (194, 183, 207))
        diagnostic = Image.fromarray(diff)
        diagnostic.save(out / f'{view}-comparison.png')
        panels.append((view, overlay, diagnostic))
        print(view, f'IoU {results[view]["iou"]:.4f}', {k: round(float(v['error_cm']), 2) for k, v in bands.items()})
    sheet = Image.new('RGB', (3 * 420, 2 * 630 + 64), 'white')
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.load_default(size=18)
    for i, (view, overlay, diagnostic) in enumerate(panels):
        draw.text((i * 420 + 12, 8), view.upper(), fill='black', font=font)
        for j, im in enumerate((overlay, diagnostic)):
            sheet.paste(im.resize((420, 630), Image.Resampling.LANCZOS), (420 * i, 32 + 630 * j))
    draw.text((10, 1294), 'Fit masks    Slate = overlap    Orange = reference only    Cyan = mesh only'
              '    Lavender = hair or occluding arm (unscored)', fill='black', font=font)
    sheet.save(out / 'fit-sheet.png')
    (out / 'fit.json').write_text(json.dumps(results, indent=2) + '\n')


if __name__ == '__main__':
    # --dir scores a different build's renders; the default keeps the hand-built blockout's output.
    arguments = sys.argv[1:]
    review(Path(arguments[arguments.index('--dir') + 1]).resolve() if '--dir' in arguments else OUT)
