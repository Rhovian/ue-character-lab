"""Exercise production decisions without Unreal or its build tools."""

import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class DroneFlightTests(unittest.TestCase):
    def test_command_range_follow_tracking_and_bounded_recovery(self):
        program = r'''
#include "Source/AME/Drone/DroneFlightPolicy.h"
#include <cassert>
#include <limits>
int main() {
    using namespace AME::Drone;
    FlightEligibility eligibility;
    for (bool drone : {false, true}) {
        eligibility.DroneCanAct = drone;
        for (bool engineer : {false, true}) {
            eligibility.EngineerCanAct = engineer;
            assert(eligibility.Allows(FlightControl::Direct) == drone);
            for (auto control : {FlightControl::Autonomous, FlightControl::DirectEntry})
                assert(eligibility.Allows(control) == (drone && engineer));
        }
    }
    assert(IsTerminal(RouteIntent::Reposition));
    assert(!IsTerminal(RouteIntent::Follow));
    for (double elapsed : {0., .24, .25, 10.})
        assert(ShouldReplan(elapsed, .25) == (elapsed >= .25));
    for (double interval : {0., -.5}) {
        assert(!ShouldReplan(.09, interval));
        assert(ShouldReplan(.1, interval)); // Runtime values cannot bypass minimum query spacing.
    }
    const Point slope[] = {{0,0,0}, {100,0,0}, {100,100,50}};
    for (const auto& ground : slope) {
        auto raised = AboveGround(ground, 150);
        assert(raised.X == ground.X && raised.Y == ground.Y && raised.Z == ground.Z+150);
    }
    const Point corners[] = {{0,0,150}, {200,0,150}, {200,200,150}, {400,200,150}};
    int cursor = 1;
    // Sparse full-speed samples miss both 10cm spheres but pass each incoming plane.
    const Point samples[] = {{180,30,150}, {220,30,150}, {230,180,150}, {230,220,150}};
    const int expectedCursor[] = {1,2,2,3};
    for (int i = 0; i < 4; ++i) {
        if (AdvanceWaypoint(cursor, 4, samples[i], corners[cursor-1], corners[cursor], 10)) ++cursor;
        assert(cursor == expectedCursor[i]);
    }
    assert(AdvanceWaypoint(1, 4, {190,0,150}, corners[0], corners[1], 10)); // Inclusive radius boundary fallback.
    assert(!AdvanceWaypoint(3, 4, {420,220,150}, corners[2], corners[3], 10)); // No final overshoot completion.
    assert(!AdvanceWaypoint(3, 4, corners[3], corners[2], corners[3], 10));
    assert(!AdvanceWaypoint(0, 2, {0,0,170}, {0,0,800}, {0,0,150}, 10));
    assert(AdvanceWaypoint(0, 2, {0,0,130}, {0,0,800}, {0,0,150}, 10)); // Vertical return passage.
    assert(!AdvanceWaypoint(0, 2, {100,0,700}, {0,0,800}, {75,0,150}, 10)); // XY passage cannot skip descent.
    assert(AdvanceWaypoint(0, 2, {80,0,140}, {0,0,800}, {75,0,150}, 10));
    assert(AdvanceWaypoint(1, 4, {}, corners[1], corners[1], 10)); // Duplicate corner has no segment to chase.
    for (double distance : {0., 3000.}) assert(InRange(distance, 3000));
    for (double distance : {-1., 3001., std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::quiet_NaN()})
        assert(!InRange(distance, 3000));
    assert(RouteSpeed(WaypointRole::Final, 35, 35, 1000, 500) == 0);
    assert(RouteSpeed(WaypointRole::Final, 10000, 35, 1000, 500) == 500);
    assert(RouteSpeed(WaypointRole::Final, 40, 35, 1000, 500) == 100);
    assert(RouteSpeed(WaypointRole::Corner, 11, 10, 1000, 500) == 500); // Carry speed through intermediate corners.
    assert(RouteSpeed(WaypointRole::Entry, 10, 10, 1000, 500) == 0); // Altitude entry settles before carrying corner speed.
    assert(ResolveProjection(ProjectionUse::HeightSample, false) == ProjectionAction::KeepCorner);
    assert(ResolveProjection(ProjectionUse::Route, false) == ProjectionAction::FailRoute);
    for (auto use : {ProjectionUse::Route, ProjectionUse::HeightSample})
        assert(ResolveProjection(use, true) == ProjectionAction::UseSurface);
    assert(StartProjectionDepth(500, 3000, 150) >= 3000+150); // Entire in-range altitude envelope.
    assert(StartProjectionDepth(4000, 3000, 150) == 4000); // Explicit larger projection remains usable.
    const Point offset{-250,100,150}, engineer{1000,2000,20};
    const Point expected[] = {{750,2100,170}, {900,1750,170}, {1250,1900,170}};
    for (int i = 0; i < 3; ++i)
        assert(Distance(FollowTarget(engineer, i*90, offset), expected[i]) < 1e-8);
    AutonomyPolicy policy;
    auto step = [&](bool follow, Point location, Point target, double dt) {
        return policy.Step(follow, location, target, dt, 35, 3000, 10, 2);
    };
    policy.Reset({}, {35,0,0});
    assert(step(true, {}, {35,0,0}, 3) == AutonomyAction::Wait);
    assert(step(false, {}, {35,0,0}, 3) == AutonomyAction::Hold);
    // Walking at a steady follow distance, then sprinting away, still makes flight progress.
    for (int i = 1; i <= 50; ++i) {
        const double x = i*50;
        const double gap = i <= 25 ? 60 : 60+(i-25)*20;
        assert(step(true, {x,0,0}, {x+gap,0,0}, .1) == AutonomyAction::Steer);
    }
    // A yaw-driven target jump is not a stall while we approach the new point.
    policy.Reset({}, {100,0,0});
    assert(step(true, {}, {-500,0,0}, .1) == AutonomyAction::Steer);
    for (int i = 1; i <= 25; ++i)
        assert(step(true, {-i*10.,0,0}, {-500,0,0}, .1) == AutonomyAction::Steer);
    // Moving target alone cannot reset the timeout for an obstructed drone.
    policy.Reset({}, {100,0,0});
    assert(step(true, {}, {200,0,0}, 1) == AutonomyAction::Steer);
    assert(step(true, {}, {300,0,0}, 1) == AutonomyAction::Blocked);
    // Neither tiny gains nor back-and-forth motion can evade the same bound.
    for (double lastX : {9., 0.}) {
        policy.Reset({}, {1000,0,0});
        assert(step(false, {5,0,0}, {1000,0,0}, 1) == AutonomyAction::Steer);
        assert(step(false, {lastX,0,0}, {1000,0,0}, 1) == AutonomyAction::Blocked);
    }
    policy.Reset({}, {100,0,0});
    assert(step(false, {10,0,0}, {100,0,0}, 1.9) == AutonomyAction::Steer);
    assert(step(false, {10,0,0}, {100,0,0}, 1.9) == AutonomyAction::Steer);
    assert(step(false, {10,0,0}, {100,0,0}, .1) == AutonomyAction::Blocked);
    policy.Reset({}, {1000,0,0});
    assert(step(false, {-500,0,0}, {1000,0,0}, 1) == AutonomyAction::Steer);
    assert(step(false, {-450,0,0}, {1000,0,0}, .1) == AutonomyAction::Steer);
    assert(policy.Stalled == 0); // A recovered shove cannot poison the whole progress window.
    policy.Reset({}, {100,0,0}); // Explicit new command resets the window.
    assert(step(false, {}, {100,0,0}, 1) == AutonomyAction::Steer);
    assert(step(true, {}, {3001,0,0}, 0) == AutonomyAction::Blocked);
    assert(step(true, {}, {std::numeric_limits<double>::quiet_NaN(),0,0}, 0) == AutonomyAction::Blocked);
    // Range rejection takes priority even if misconfigured tolerance is larger.
    assert(policy.Step(true, {}, {3001,0,0}, 0, 4000, 3000, 10, 2) == AutonomyAction::Blocked);

}
'''
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "flight.cpp"
            executable = Path(directory) / "flight"
            source.write_text(program)
            compiled = subprocess.run(
                ["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", str(ROOT),
                 str(source), "-o", str(executable)], check=False, capture_output=True, text=True, timeout=30,
            )
            self.assertEqual(compiled.returncode, 0, compiled.stdout + compiled.stderr)
            checked = subprocess.run([str(executable)], check=False, capture_output=True, text=True, timeout=5)
            self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)
