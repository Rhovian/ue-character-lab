"""Serial, reproducible TRELLIS experiment driver (Python 3.11)."""
import argparse
import fcntl
import hashlib
import json
import re
import shlex
import subprocess
import sys
import time
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parent


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(value, indent=2) + '\n')
    tmp.replace(path)


def config(root=ROOT):
    data = tomllib.loads((root / 'experiments.toml').read_text())
    rows = {row['id']: row for row in data['experiments']}
    if len(rows) != 6 or len(data['settings']['order']) != 6 or set(rows) != set(data['settings']['order']):
        raise ValueError('expected six unique rows and an order containing each once')
    for row in rows.values():
        if row['resolution'] != (768 if row['id'] == '06' else 512):
            raise ValueError('only row 06 may use 768; other rows must use 512')
        if row['id'] != '06' and (row['image'] not in INPUTS or type(row['seed']) is not int):
            raise ValueError('invalid image or seed')
    return data['settings'], rows


INPUTS = ('body-stylized.png', 'body-stylized-realism.png', 'head.png')


def resolve(row, rows, root=ROOT):
    row = dict(row)
    if row['id'] == '06':
        path = root / row['selection']
        if not path.exists():
            raise ValueError('06 blocked: fill selection.toml after reviewing 03–05')
        winner = tomllib.loads(path.read_text()).get('winner')
        if winner not in ('03', '04', '05') or rows[winner]['image'] != 'head.png':
            raise ValueError('06 winner must be a head-only run 03, 04 or 05')
        row.update(image=rows[winner]['image'], seed=rows[winner]['seed'], winner=winner)
    return row


def command(settings, row, root=ROOT):
    folder = root / 'runs' / row['id']
    return [settings['python'], str(Path(settings['trellis']) / 'generate.py'),
            '--image', str(root / 'runs/prep' / row['image']), '--output', str(folder / 'model.glb'),
            '--seed', str(row['seed']), '--steps', str(settings['steps']),
            *(['--no-cascade'] if row['resolution'] == 512 else ['--resolution', '768']),
            '--target-faces', str(200000 if row['resolution'] == 512 else 500000),
            '--texture-size', str(1024 if row['resolution'] == 512 else 4096),
            '--no-rembg', '--simplify-first', '--no-hole-fill', '--repair-exterior-surface',
            '--save-checkpoints', str(folder / 'checkpoints')]


def identity(settings, row, root=ROOT):
    manifest = json.loads((root / 'inputs/manifest.json').read_text())
    for name in INPUTS:
        if digest(root / 'inputs' / name) != manifest[name]:
            raise ValueError(f'input hash mismatch: {name}')
    prep = json.loads((root / 'runs/prep/prep.json').read_text())
    image = root / 'runs/prep' / row['image']
    if prep[row['image']]['source_sha256'] != manifest[row['image']] or digest(image) != prep[row['image']]['sha256']:
        raise ValueError('stale or modified prep: rerun prep')
    repo = Path(settings['trellis'])
    sha = subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip()
    if subprocess.check_output(['git', '-C', str(repo), 'status', '--porcelain'], text=True).strip():
        raise ValueError('trellis2mlx must be clean for reproducible runs')
    return {'argv': command(settings, row, root), 'trellis_sha': sha, 'input_sha256': manifest[row['image']],
                'prepared_sha256': digest(image), 'row': row}


# Python 3.11 subprocess.run has no persistent result cache; match provenance and artifact hashes.
# https://docs.python.org/3.11/library/subprocess.html#subprocess.run

def completed(folder, spec):
    try:
        result = json.loads((folder / 'run.json').read_text())
        return (result['config'] == spec and result['exit_code'] == 0
                and result['glb_sha256'] == digest(folder / 'model.glb'))
    except (OSError, ValueError, KeyError):
        return False


def execute(settings, row, root=ROOT):
    spec = identity(settings, row, root)
    folder = root / 'runs' / row['id']
    folder.mkdir(parents=True, exist_ok=True)
    if completed(folder, spec):
        print(f"{row['id']}: skipped (matching completed run)")
        return
    # Keep every failed attempt; subprocess.run itself does not retry (Python 3.11 docs above).
    attempt = folder / f'attempt-{time.time_ns()}'
    attempt.mkdir()
    output = folder / 'model.glb'
    output.unlink(missing_ok=True)
    started = time.monotonic()
    result = {'config': spec, 'exit_code': None, 'wall_seconds': None, 'peak_rss_bytes': None,
                  'face_count': None, 'file_size': None, 'glb_sha256': None, 'attempt': str(attempt)}
    write_json(folder / 'run.json', result)
    with (attempt / 'generate.log').open('w') as log:
        proc = subprocess.run(['/usr/bin/time', '-l', '-o', str(attempt / 'time.txt'), *spec['argv']],
                              cwd=settings['trellis'], stdout=log, stderr=subprocess.STDOUT, check=False)
    timing = (attempt / 'time.txt').read_text()
    # macOS time(1), -l: maximum resident set size is bytes; no structured output option.
    rss = re.search(r'(\d+)\s+maximum resident set size', timing)
    result.update(exit_code=proc.returncode, wall_seconds=time.monotonic() - started,
                  peak_rss_bytes=int(rss[1]) if rss else None)
    if proc.returncode == 0 and output.exists():
        try:
            import trimesh
            result.update(face_count=len(trimesh.load(output, force='mesh', process=False).faces),
                          file_size=output.stat().st_size, glb_sha256=digest(output))
        except (ValueError, OSError, TypeError) as exc:
            result.update(exit_code=1, error=f'GLB inspection failed: {exc}')
    elif proc.returncode == 0:
        result.update(exit_code=1, error='generate returned success without GLB')
    write_json(folder / 'run.json', result)
    print(f"{row['id']}: exit={result['exit_code']} log={attempt / 'generate.log'}")
    if result['exit_code']:
        raise RuntimeError(f"run {row['id']} failed; logs retained, rerun to retry")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['prep', 'run', 'report'])
    parser.add_argument('--ids', nargs='+')
    parser.add_argument('--dry-run', action='store_true')
    args = parser.parse_args()
    settings, rows = config()
    ids = args.ids or settings['order']
    if any(key not in rows for key in ids):
        parser.error('unknown experiment id')
    if args.action == 'run' and args.dry_run:
        for key in ids:
            try:
                print(f'{key}: {shlex.join(command(settings, resolve(rows[key], rows)))}')
            except ValueError as exc:
                print(exc)
                # Enumerate all legitimate exact commands without inventing a winning seed.
                if key != '06':
                    raise
                for winner in ('03', '04', '05'):
                    row = dict(rows[key], image='head.png', seed=rows[winner]['seed'])
                    print(f'06 IF winner={winner}: {shlex.join(command(settings, row))}')
        return
    (ROOT / 'runs').mkdir(exist_ok=True)
    with (ROOT / 'runs/pipeline.lock').open('w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            parser.error('another pipeline process is running')
        if args.action == 'prep':
            from preparation import prep
            prep(settings)
        elif args.action == 'report':
            from reporting import report
            report(settings, rows)
        else:
            for key in ids:
                execute(settings, resolve(rows[key], rows))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, RuntimeError) as exc:
        sys.exit(str(exc))
