"""Compile Core's production authority/damage/defeat rules without Unreal or UBT."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class CoreVitalsTests(unittest.TestCase):
    def test_authority_chip_defeat_and_control_retention(self):
        # No Core tests existed. The blade window test and the drone flight test do not exercise these rules.
        # One native run covers independent rule dimensions without repeating a gameplay workflow.
        program = r'''
#include "Source/AME/Core/AMEVitalsPolicy.h"
#include <cassert>
#include <limits>
int main() {
    using namespace AME::Core;
    assert(DamageAmount(true, true, true, false, 40, false, .1f) == 40);
    assert(DamageAmount(true, true, true, false, 40, true, .05f) == 2);
    assert(DamageAmount(true, true, true, false, 40, true, 0) == 0);
    assert(DamageAmount(true, true, true, false, 40, true, 1) == 40);
    // Flip each eligibility input independently: client, disabled source, dead target, friendly/self.
    for (int field = 0; field < 4; ++field) {
        bool flags[] = {true, true, true, false};
        flags[field] = !flags[field];
        assert(DamageAmount(flags[0], flags[1], flags[2], flags[3], 40, false, .1f) == 0);
    }
    const float badDamage[] = {0, -1, std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()};
    for (float damage : badDamage)
        assert(DamageAmount(true, true, true, false, damage, false, .1f) == 0);
    const float badChip[] = {-.01f, 1.01f, std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()};
    for (float chip : badChip)
        assert(DamageAmount(true, true, true, false, 40, false, chip) == 0);
    DefeatLatch latch;
    assert(!latch.Update(false, 0)); // A client cannot consume the server's future notification.
    assert(!latch.IsDefeated());
    assert(!latch.Update(true, 1));
    assert(!latch.Update(true, std::numeric_limits<float>::quiet_NaN()));
    assert(latch.Update(true, 0));
    assert(latch.IsDefeated());
    assert(!latch.Update(true, -10)); // Reentrant/duplicate lethal hits do not notify twice.
    assert(!latch.Update(true, 100));
    assert(!latch.Update(true, 0)); // Healing does not reset the per-lifetime latch.
    DefeatLatch overkill;
    assert(overkill.Update(true, -10));
    assert(KeepDroneControlAfterDefeat(true, true, true));
    // Independently reject live engineer, unavailable drone, and absent direct possession.
    assert(!KeepDroneControlAfterDefeat(false, true, true));
    assert(!KeepDroneControlAfterDefeat(true, false, true));
    assert(!KeepDroneControlAfterDefeat(true, true, false));
}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "vitals.cpp"
            executable = Path(directory) / "vitals"
            source.write_text(program)
            compiled = subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT),
                 str(source), "-o", str(executable)], check=False, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            checked = subprocess.run([str(executable)], check=False, capture_output=True, text=True, timeout=5)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
