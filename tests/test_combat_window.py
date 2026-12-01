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
    assert(ValidWindow(0.25f, 0.25f, 0.5f, 1.f));
    assert(ValidWindow(0.f, 0.25f, 0.f, 1.f));
    assert(!ValidWindow(-0.25f, 0.25f, 0.5f, 1.f));
    assert(!ValidWindow(0.25f, 0.f, 0.5f, 1.f));
    assert(!ValidWindow(0.25f, -0.25f, 0.5f, 1.f));
    assert(!ValidWindow(0.25f, 0.25f, -0.5f, 1.f));
    assert(!ValidWindow(0.25f, 0.25f, 0.5f, 0.75f));
    // One input dimension at a time; no Cartesian workflow multiplication.
    for (int field = 0; field < 4; ++field)
    {
        for (float invalid : {std::numeric_limits<float>::infinity(),
                              std::numeric_limits<float>::quiet_NaN()})
        {
            float values[] = {0.25f, 0.25f, 0.5f, 1.f};
            values[field] = invalid;
            assert(!ValidWindow(values[0], values[1], values[2], values[3]));
        }
    }
    const float positions[] = {-1.f, 0.f, 0.249f, 0.25f, 0.375f, 0.5f, 0.501f, 1.f};
    const bool active[] = {false, false, false, true, true, false, false, false};
    for (int i = 0; i < 8; ++i)
        assert(IsActive(positions[i], 0.25f, 0.25f) == active[i]);
    assert(IsActive(0.f, 0.f, 0.25f));
}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "combat_window.cpp"
            executable = Path(directory) / "combat_window"
            source.write_text('#include <initializer_list>\n' + program)
            compiled = subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT),
                 str(source), "-o", str(executable)], check=False, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            checked = subprocess.run([str(executable)], check=False, capture_output=True, text=True, timeout=5)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
