"""Summarize one or more PIE takes from capture_stance_transition.py."""

import argparse
import json
import math
from itertools import pairwise
from pathlib import Path


def angle(a, b):
    q, r = a[3:], b[3:]
    cosine = abs(sum(x * y for x, y in zip(q, r, strict=True))) / (math.hypot(*q) * math.hypot(*r))
    return math.degrees(2 * math.acos(min(1, cosine)))


def summarize(path, bones):
    take = json.loads(path.read_text())
    setup = take["setup"]
    print(f"{path.name}  {setup['stance']}  {setup['start_speed_cm_s']:.0f} cm/s  yaw offset {setup['yaw']:g}°")
    for name in ("draw", "stow"):
        frames = [f for f in take["frames"] if f["take"] == name]
        steps = list(pairwise(frames))
        settled = next((f["t"] for f in frames if not f["transferring"]), frames[-1]["t"])
        contacts = []
        print(f"  {name}  stance settled at {settled:.3f} s")
        for index, side in enumerate(("Left", "Right")):
            component = "StanceWeapon" + side
            contact = next(
                (b["t"] for a, b in steps if a["sockets"].get(component) != b["sockets"].get(component)), None
            )
            handoff = next(
                (b["t"] for a, b in steps if not a["at_destination"][index] and b["at_destination"][index]), None
            )
            if contact is not None:
                contacts.append(contact)

            def event(t):
                return "unobserved" if t is None else f"{t:.3f} s"

            gap = next((f.get("mount_gap_cm", {}).get(side.lower()) for f in frames if f["t"] == contact), None)
            reach = f", mount origins {gap:.1f} cm apart" if gap is not None else ""
            print(f"    {side:<5} socket {event(contact)}, destination flag {event(handoff)}{reach}")
        if len(contacts) != 2:
            print("    Both socket changes are needed to measure the post-contact window.")
            continue
        late = [(a, b, b["t"] - a["t"]) for a, b in steps if b["t"] > max(contacts) and b["t"] > a["t"]]
        if not late:
            print("    No evaluated frames after the last contact.")
            continue
        at_settle = min(frames, key=lambda f: abs(f["t"] - settled))
        for bone in bones or setup["bones"]:
            visual = setup["bones"][bone]
            speeds = [math.dist(a["visible"][visual][:3], b["visible"][visual][:3]) / dt for a, b, dt in late]
            angular_speeds = [angle(a["visible"][visual], b["visible"][visual]) / dt for a, b, dt in late]
            delta = angle(at_settle["source"][bone], at_settle["input"][bone])
            print(
                f"    {bone:<12} visible peak after contact {max(speeds):6.1f} cm/s, "
                f"{max(angular_speeds):6.1f}°/s, source vs input at settle {delta:5.1f}°"
            )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("take", type=Path, nargs="+")
    parser.add_argument("--bone", action="append", help="Report this recorded source bone. May be repeated.")
    args = parser.parse_args()
    for path in args.take:
        summarize(path, args.bone)
