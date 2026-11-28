import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import pipeline as p


class PipelineTests(unittest.TestCase):
    def setUp(self):
        self.settings, self.rows = p.config()

    def test_matrix_and_resolution_commands(self):
        self.assertEqual(self.settings['order'], ['03', '04', '05', '01', '02', '06'])
        for key, seed in [('01', 42), ('02', 42), ('03', 42), ('04', 123), ('05', 456)]:
            row = p.resolve(self.rows[key], self.rows)
            self.assertEqual(row['seed'], seed)
            cmd = p.command(self.settings, row)
            self.assertIn('--no-cascade', cmd)
            self.assertNotIn('--resolution', cmd)
            for flag, value in [('--steps', '12'), ('--target-faces', '200000'), ('--texture-size', '1024')]:
                self.assertEqual(cmd[cmd.index(flag) + 1], value)
            for flag in ('--no-rembg', '--simplify-first', '--no-hole-fill', '--repair-exterior-surface'):
                self.assertIn(flag, cmd)
        self.assertEqual([self.rows[k]['image'] for k in ('01', '02', '03')], list(p.INPUTS))

    def test_selection_gate_and_head_only_cascade(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with self.assertRaisesRegex(ValueError, 'blocked'):
                p.resolve(self.rows['06'], self.rows, root)
            for winner in ('01', '02', '06', 'unknown'):
                (root / 'selection.toml').write_text(f'winner = "{winner}"')
                with self.assertRaisesRegex(ValueError, 'head-only'):
                    p.resolve(self.rows['06'], self.rows, root)
            for winner in ('03', '04', '05'):
                (root / 'selection.toml').write_text(f'winner = "{winner}"')
                row = p.resolve(self.rows['06'], self.rows, root)
                self.assertEqual((row['image'], row['seed']), ('head.png', self.rows[winner]['seed']))
                cmd = p.command(self.settings, row, root)
                self.assertNotIn('--no-cascade', cmd)
                for flag, value in [('--resolution', '768'), ('--target-faces', '500000'), ('--texture-size', '4096')]:
                    self.assertEqual(cmd[cmd.index(flag) + 1], value)

    def test_config_rejects_resolution_drift(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'experiments.toml'
            path.write_text((p.ROOT / 'experiments.toml').read_text().replace('resolution = 512', 'resolution = 768', 1))
            with self.assertRaisesRegex(ValueError, 'only row 06'):
                p.config(Path(tmp))

    def test_identity_rejects_changed_source_and_prepared_pixels(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / 'inputs').mkdir()
            (root / 'runs/prep').mkdir(parents=True)
            for name in p.INPUTS:
                (root / 'inputs' / name).write_bytes(name.encode())
            manifest = {name: p.digest(root / 'inputs' / name) for name in p.INPUTS}
            p.write_json(root / 'inputs/manifest.json', manifest)
            prepared = root / 'runs/prep/head.png'
            prepared.write_bytes(b'prepared')
            p.write_json(root / 'runs/prep/prep.json', {'head.png': {
                'source_sha256': manifest['head.png'], 'sha256': p.digest(prepared)}})
            with patch('pipeline.subprocess.check_output', side_effect=['abc123\n', '']):
                spec = p.identity(self.settings, self.rows['03'], root)
            self.assertEqual(spec['trellis_sha'], 'abc123')
            prepared.write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'stale or modified prep'):
                p.identity(self.settings, self.rows['03'], root)
            (root / 'inputs/head.png').write_bytes(b'changed source')
            with self.assertRaisesRegex(ValueError, 'input hash mismatch'):
                p.identity(self.settings, self.rows['03'], root)

    def test_idempotency_requires_success_config_and_artifact(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            spec = {'seed': 42}
            self.assertFalse(p.completed(folder, spec))
            model = folder / 'model.glb'
            model.write_bytes(b'example')
            result = {'config': spec, 'exit_code': 0, 'glb_sha256': p.digest(model)}
            record = folder / 'run.json'
            record.write_text(json.dumps(result))
            self.assertTrue(p.completed(folder, spec))
            self.assertFalse(p.completed(folder, {'seed': 123}))
            result['exit_code'] = 1
            record.write_text(json.dumps(result))
            self.assertFalse(p.completed(folder, spec))
            result['exit_code'] = 0
            record.write_text(json.dumps(result))
            model.write_bytes(b'tampered')
            self.assertFalse(p.completed(folder, spec))
            model.unlink()
            self.assertFalse(p.completed(folder, spec))


if __name__ == '__main__':
    unittest.main()
