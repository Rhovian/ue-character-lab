"""Exercise the ported startup queue with an in-memory Unreal facade, never an editor."""
import json
import runpy
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch


class QueueTests(unittest.TestCase):
    def test_queue_returns_success_and_errors_and_respects_closing(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            fake = types.SimpleNamespace(Paths=types.SimpleNamespace(project_saved_dir=lambda: str(root)),
                                         register_slate_post_tick_callback=lambda callback: None)
            with patch.dict('sys.modules', unreal=fake):
                queue = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'Content/Python/init_unreal.py'))
            inbox, outbox = root / 'EditorPy/in', root / 'EditorPy/out'
            for name, code, success in [('ok', 'print("visible output")', True),
                                         ('exit', 'raise SystemExit(7)', False),
                                         ('error', 'raise RuntimeError("defect")', False)]:
                with self.subTest(name=name):
                    (inbox / (name + '.py')).write_text(code)
                    queue['_tick'](.3)
                    result = json.loads((outbox / (name + '.json')).read_text())
                    self.assertEqual(result['ok'], success)
                    self.assertTrue(result['output'])
                    self.assertFalse((inbox / (name + '.py')).exists())
            (root / 'EditorPy/closing').touch()
            (inbox / 'pending.py').write_text('raise AssertionError("must not run after close")')
            queue['_tick'](.3)
            self.assertTrue((inbox / 'pending.py').exists())
            self.assertFalse((outbox / 'pending.json').exists())
