"""Render existing GLBs only; never invoke generation."""
import json
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageOps

from pipeline import ROOT, completed, identity, resolve


def sheet(panels, path, width=480, height=480):
    canvas = Image.new('RGB', (width * len(panels[0]), (height + 30) * len(panels)), '#cccccc')
    draw = ImageDraw.Draw(canvas)
    for y, row in enumerate(panels):
        for x, (label, image) in enumerate(row):
            tile = ImageOps.contain(image.convert('RGB'), (width, height))
            canvas.paste(tile, (x * width + (width - tile.width) // 2, y * (height + 30) + 30))
            draw.text((x * width + 8, y * (height + 30) + 8), label, fill='black')
    canvas.save(path)


def report(settings, rows):
    panels = []
    lines = ['| Run | Status | Seed | Seconds | Peak RSS bytes | Faces | GLB bytes |',
             '|---|---|---:|---:|---:|---:|---:|']
    for key, row in rows.items():
        folder = ROOT / 'runs' / key
        record = folder / 'run.json'
        result = json.loads(record.read_text()) if record.exists() else {}
        try:
            valid = completed(folder, identity(settings, resolve(row, rows)))
        except (ValueError, OSError):
            valid = False
        status = 'complete' if valid else ('failed/stale' if result else 'pending')
        seed = result.get('config', {}).get('row', {}).get('seed', row.get('seed', '?'))
        values = [result.get(k, '-') for k in ('wall_seconds', 'peak_rss_bytes', 'face_count', 'file_size')]
        lines.append(f'| {key} | {status} | {seed} | ' + ' | '.join(map(str, values)) + ' |')
        if not valid:
            continue
        subprocess.run([settings['python'], str(Path(settings['trellis']) / 'scripts/render_glb_witness.py'),
                        '--input', str(folder / 'model.glb'), '--output', str(folder / 'witness.png'),
                        '--report', str(folder / 'witness.json'), '--size', '480'], check=True)
        image = result['config']['row']['image']
        panels.append([(f'{key}: {image}, seed {seed}', Image.open(ROOT / 'runs/prep' / image)),
                       ('front | side | top (software witness)', Image.open(folder / 'witness.png'))])
    target = ROOT / 'reports/results.md'
    target.write_text('# Experiment results\n\n' + '\n'.join(lines) + '\n')
    if panels:
        sheet(panels, ROOT / 'reports/contact-sheet.png', width=1440, height=480)
    print(f'wrote {target}; rendered {len(panels)} completed GLBs (no inference)')
