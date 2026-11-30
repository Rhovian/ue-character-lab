"""Build/restart dispatch with private shell mocks; never query or drive Unreal."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "editor.sh"


class BuildTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.trace = self.root / "trace"
        self.project = self.root / "Character Lab.uproject"
        self.project.touch()
        # Inject only into a private copy, before dispatch; recursive restart calls use it too.
        mocks = '''
running() { [[ ${MOCK_RUNNING:-0} == 1 ]]; }
bounded() { printf '%s\\n' "$@" >> "$TRACE"; return "${MOCK_BUILD_EXIT:-0}"; }
if [[ $1 == close || $1 == open ]]; then
  echo "$1" >> "$TRACE"
  if [[ $1 == close ]]; then exit "${MOCK_CLOSE_EXIT:-0}"; fi
  exit 0
fi
'''
        self.script = self.root / "editor.sh"
        source = SCRIPT.read_text()
        self.assertEqual(source.count('case ${1:-} in'), 1, "private mock injection point changed")
        self.script.write_text(source.replace('case ${1:-} in', mocks + '\ncase ${1:-} in'))
        self.script.chmod(0o755)
        self.env = dict(os.environ, EDITOR_UPROJECT=str(self.project), UE_ROOT=str(self.root / "UE 5.8"),
                        TRACE=str(self.trace), MOCK_RUNNING="0", MOCK_BUILD_EXIT="0", MOCK_CLOSE_EXIT="0")

    def run_script(self, command, **env):
        result = subprocess.run(["bash", str(self.script), command], check=False, env=self.env | env,
                                capture_output=True, text=True, timeout=5)
        trace = self.trace.read_text().splitlines() if self.trace.exists() else []
        return result, trace

    def test_build_uses_project_target_and_propagates_failure(self):
        result, trace = self.run_script("build", MOCK_BUILD_EXIT="7")
        self.assertEqual(result.returncode, 7, result.stderr)
        self.assertEqual(trace, ["3600", str(self.root / "UE 5.8/Engine/Build/BatchFiles/Mac/Build.sh"),
                                 "CharacterLabEditor", "Mac", "Development", f"-Project={self.project}",
                                 "-Architecture=arm64", "-NoHotReload"])

    def test_build_refuses_running_editor(self):
        result, trace = self.run_script("build", MOCK_RUNNING="1")
        self.assertEqual(result.returncode, 1)
        self.assertIn("close the editor first", result.stderr)
        self.assertEqual(trace, [])

    def test_restart_orders_steps_and_stops_on_failure(self):
        for close_exit, build_exit, expected_code, last in [(0, 0, 0, "open"), (9, 0, 9, "close"),
                                                           (0, 8, 8, "-NoHotReload")]:
            with self.subTest(close_exit=close_exit, build_exit=build_exit):
                self.trace.unlink(missing_ok=True)
                result, trace = self.run_script("restart", MOCK_CLOSE_EXIT=str(close_exit),
                                                MOCK_BUILD_EXIT=str(build_exit))
                self.assertEqual(result.returncode, expected_code, result.stderr)
                self.assertEqual(trace[0], "close")
                self.assertEqual(trace[-1], last)
                if close_exit == 0:
                    self.assertEqual(trace[1:4], ["3600",
                                     str(self.root / "UE 5.8/Engine/Build/BatchFiles/Mac/Build.sh"), "CharacterLabEditor"])

    def test_usage_lists_build_and_restart(self):
        for args in ([], ["unknown"]):
            with self.subTest(args=args):
                result = subprocess.run(["bash", str(SCRIPT), *args], check=False, env=self.env,
                                        capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, 2, result.stderr)
                for command in ("build", "restart"):
                    self.assertIn(f"editor.sh {command}", result.stderr)

    def test_missing_module_fails_before_listener_probe(self):
        log = self.root / "startup.log"
        body = '''source "$1"
editor_pid=$$
holders() { echo probed >> "$TRACE"; return 1; }
mcp_up 1
'''
        for warning in ("Incompatible or missing module: AME", "ordinary startup warning"):
            with self.subTest(warning=warning):
                self.trace.unlink(missing_ok=True)
                log.write_text(warning)
                result = subprocess.run(["bash", "-c", body, "test", str(SCRIPT)], check=False,
                                        env=self.env | {"EDITOR_LOG": str(log)},
                                        capture_output=True, text=True, timeout=5)
                self.assertEqual(result.returncode, 1, result.stderr)
                if warning.startswith("Incompatible"):
                    self.assertIn("module missing or incompatible", result.stderr)
                    self.assertIn("editor.sh build", result.stderr)
                    self.assertFalse(self.trace.exists())
                else:
                    self.assertEqual(self.trace.read_text(), "probed\n")
