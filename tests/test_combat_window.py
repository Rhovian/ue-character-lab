"""Compile the production montage-window math offline; no UE, UBT or editor calls."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class CombatWindowTests(unittest.TestCase):
    def test_tuning_validation_and_half_open_hit_window(self):
        # No pre-existing combat tests. These assertions kill independent validation/boundary mutations;
        # ACF sweep dedup and GAS authority are runtime acceptance checks, not mocked claims here.
        program = r'''
#include "Source/AME/Combat/AMEAttackWindow.h"
#include <cassert>
#include <limits>
int main()
{
    using namespace AMECombat;
    struct Move
    {
        float StartupSeconds, ActiveSeconds, MinimumRecoverySeconds;
    };
    assert(ValidWindow(Move{0.25f, 0.25f, 0.5f}, 1.f));
    assert(ValidWindow(Move{0.f, 0.25f, 0.f}, 1.f));
    assert(!ValidWindow(Move{-0.25f, 0.25f, 0.5f}, 1.f));
    assert(!ValidWindow(Move{0.25f, 0.f, 0.5f}, 1.f));
    assert(!ValidWindow(Move{0.25f, -0.25f, 0.5f}, 1.f));
    assert(!ValidWindow(Move{0.25f, 0.25f, -0.5f}, 1.f));
    assert(!ValidWindow(Move{0.25f, 0.25f, 0.5f}, 0.75f));
    assert(!ValidWindow(Move{0.25f, 0.25f, 0.5f}, std::numeric_limits<float>::infinity()));
    assert(!IsActive(0.249f, 0.25f, 0.25f));
    assert(IsActive(0.25f, 0.25f, 0.25f));
    assert(IsActive(0.375f, 0.25f, 0.25f));
    assert(!IsActive(0.5f, 0.25f, 0.25f));
    assert(IsActive(0.f, 0.f, 0.25f));
}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "combat_window.cpp"
            executable = Path(directory) / "combat_window"
            source.write_text(program)
            compiled = subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT),
                 str(source), "-o", str(executable)], check=False, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            checked = subprocess.run([str(executable)], check=False, capture_output=True, text=True, timeout=5)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
