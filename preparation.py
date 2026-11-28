"""One CPU segmentation per source; retained cutouts and conditioning provenance."""
import json
import sys
from pathlib import Path

from PIL import Image

from pipeline import INPUTS, ROOT, digest, write_json
from reporting import sheet


def prep(settings):
    from rembg import new_session, remove

    sys.path.insert(0, settings['trellis'])
    from trellmlx.preprocess import preprocess_image_with_provenance

    target = ROOT / 'runs/prep'
    target.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((ROOT / 'inputs/manifest.json').read_text())
    record = target / 'prep.json'
    metadata = json.loads(record.read_text()) if record.exists() else {}
    panels, session = [], None
    for name in INPUTS:
        source = ROOT / 'inputs' / name
        if digest(source) != manifest[name]:
            raise ValueError(f'input hash mismatch: {name}')
        cutout, prepared = target / f'{source.stem}-rgba.png', target / name
        old = metadata.get(name, {})
        cached = (old.get('source_sha256') == manifest[name] and prepared.exists() and cutout.exists()
                  and old.get('sha256') == digest(prepared) and old.get('rgba_sha256') == digest(cutout))
        if not cached:
            if session is None:
                session = new_session('u2net', providers=['CPUExecutionProvider'])
            # rembg 2.0.76 remove() accepts a reusable session, but has no disk cache:
            # https://github.com/danielgatis/rembg/blob/v2.0.76/rembg/bg.py
            rgba = remove(Image.open(source).convert('RGB'), session=session)
            rgba.save(cutout)
            result = preprocess_image_with_provenance(cutout)
            if result.provenance.get('fallback') or result.provenance['route'] != 'input-alpha':
                raise ValueError(f'{name}: segmentation has no usable alpha foreground')
            result.image.save(prepared)
            metadata[name] = {'source_sha256': manifest[name], 'sha256': digest(prepared),
                                  'rgba_sha256': digest(cutout), 'provenance': result.provenance,
                                  'model': 'u2net', 'model_sha256': digest(Path(session.download_models()))}
            write_json(record, metadata)
        rgba = Image.open(cutout).convert('RGBA')
        matte = Image.new('RGBA', rgba.size, '#cc66cc')
        matte.alpha_composite(rgba)
        w, h = rgba.size
        panels.append([(name + ' | matte', matte), ('alpha', rgba.getchannel('A')),
                       ('bottom-right signature region', matte.crop((w * 2 // 3, h * 3 // 4, w, h))),
                       ('cropped conditioning RGB', Image.open(prepared))])
        print(f'prep {name}: {"cached" if cached else "segmented on CPU"} sha256={digest(prepared)}')
    sheet(panels, target / 'matte-sheet.png', width=360, height=540)
    print(f'wrote {target / "matte-sheet.png"}')
