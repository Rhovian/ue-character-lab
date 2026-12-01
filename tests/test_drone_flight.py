"""Exercise the production policy without loading Unreal or its build tools."""

import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class DroneFlightTests(unittest.TestCase):
    def test_command_authority_stopping_and_bounded_recovery(self):
        # No earlier Drone tests exist. This compiles the production header, not a Python model.
        source = r'''
#include "Source/AME/Drone/DroneFlightPolicy.h"
#include <cassert>
#include <limits>
int main() {
    using namespace AME::Drone;
    assert(AcceptCommand(true, true, false, 3000, 3000));
    assert(!AcceptCommand(false, true, false, 100, 3000));
    assert(!AcceptCommand(true, false, false, 100, 3000));
    assert(!AcceptCommand(true, true, true, 100, 3000));
    for (double distance : {-1., 3001., std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::quiet_NaN()})
        assert(!AcceptCommand(true, true, false, distance, 3000));
    assert(ApproachSpeed(35, 35, 1000, 500) == 0);
    assert(ApproachSpeed(10000, 35, 1000, 500) == 500);
    assert(ApproachSpeed(40, 35, 1000, 500) == 100);
    ProgressWatch watch;
    watch.Reset(1000);
    assert(!watch.Update(995, 1, 10, 2));
    assert(watch.Update(991, 1, 10, 2)); // Small gains cannot reset the timeout forever.
    watch.Reset(1000);
    assert(!watch.Update(990, 1.9, 10, 2)); // Meaningful progress resets elapsed time.
    assert(!watch.Update(990, 1.9, 10, 2));
    assert(watch.Update(990, .1, 10, 2));
    watch.Reset(400);
    assert(!watch.Update(400, 1, 10, 2)); // A new explicit command starts a new window.
}
'''
        with tempfile.TemporaryDirectory() as folder:
            cpp = pathlib.Path(folder) / "flight.cpp"
            exe = pathlib.Path(folder) / "flight"
            cpp.write_text(source)
            subprocess.run(
                ["clang++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT), str(cpp), "-o", str(exe)],
                check=True,
                capture_output=True,
                text=True,
            )
            subprocess.run([str(exe)], check=True, capture_output=True, text=True)
