"""Summarize takes from capture_exchange.py: a timeline per take and contact sheets around the contact."""

import argparse
import json
import math
from itertools import pairwise
from pathlib import Path

OFFSETS = (-8, -6, -4, -2, -1, 0, 1, 2, 3, 4, 6, 8, 12, 16, 24, 36)
GUARD_HIT = 3


def first(frames, test):
    return next((f["i"] for f in frames if test(f)), None)


def outcome(setup, frames):
    """What the contact resolved to, read from the two melee components at the contact frame."""
    contact = setup["contact_frame"]
    if contact is None:
        return "miss"
    after = frames[min(contact + 1, len(frames) - 1)]
    if after[setup["defender"]]["melee"].get("GuardPhase") != GUARD_HIT:
        return "clean"
    return "deflected" if after[setup["attacker"]]["melee"].get("Reacting") else "blocked"


def timeline(setup, frames):
    fps, attacker, defender = setup["fps"], setup["attacker"], setup["defender"]
    contact = setup["contact_frame"]

    def ms(count):
        return "unobserved" if count is None else f"{1000 * count / fps:.0f} ms"

    def span(a, b):
        return None if a is None or b is None else b - a

    key = "LeftMouseButton" if attacker == "engineer" else "RightMouseButton"
    press = first(frames, lambda f: key in f["keys"])
    swing = first(frames, lambda f: f[attacker]["montage"])
    lines = [f"{setup['take']}: {outcome(setup, frames)}, {attacker} strikes {defender}, started {setup['range_cm']:g} cm apart"]
    if attacker == "engineer":
        lines.append(f"  press to swing start {ms(span(press, swing))}, swing start to contact {ms(span(swing, contact))}")
    else:
        lines.append(f"  swing start to contact {ms(span(swing, contact))}, guard pressed {ms(span(press, contact))} before contact")
    if contact is None:
        return lines
    at = frames[contact]
    gap = math.dist(at["engineer"]["loc"][:2], at["opponent"]["loc"][:2])
    lines.append(f"  at contact: {at[attacker]['montage']} at {at[attacker]['position']:.3f} s, bodies {gap:.0f} cm apart")
    for name in (attacker, defender):
        rows = [f[name] for f in frames[contact:]]
        frozen = sum(1 for r in rows if r["rate"] == 0)
        slowed = [r["rate"] for r in rows if 0 < r["rate"] < 1]
        moved = first(frames[contact:], lambda f, n=name: math.dist(f[n]["loc"][:2], at[n]["loc"][:2]) > 0.5)
        travel = math.dist(rows[-1]["loc"][:2], at[name]["loc"][:2])
        # Root motion sources leave the reported velocity at zero, so speed comes from the positions.
        peak = max((math.dist(a["loc"][:2], b["loc"][:2]) * fps for a, b in pairwise(rows)), default=0)
        reaction = next((r["montage"] for r in rows[1:] if r["montage"] != at[attacker]["montage"] and r["montage"]), None)
        free = first(frames[contact:], lambda f, n=name: not f[n]["melee"].get("Committed") and not f[n]["montage"]
                     and f[n]["melee"].get("GuardPhase") != GUARD_HIT)
        lines.append(
            f"  {name:<8} frozen {ms(frozen)}" + (f", slowed {ms(len(slowed))} at {min(slowed):.2f}" if slowed else "")
            + f", first moves {ms(span(contact, moved))} after contact, travels {travel:.0f} cm (peak {peak:.0f} cm/s)"
            + (f", plays {reaction}" if name == defender or reaction else "")
            + f", reaction over {ms(span(contact, free))} after contact"
        )
    fovs = [f["camera"]["fov"] for f in frames[contact:]]
    base = frames[max(contact - 1, 0)]["camera"]
    swing_deg = max(max(abs(a - b) for a, b in zip(f["camera"]["rot"], base["rot"], strict=True)) for f in frames[contact:contact + 12])
    lines.append(f"  camera: field of view {base['fov']:.1f} to {min(fovs):.1f} degrees, turns up to {swing_deg:.2f} degrees in 200 ms"
                 " (lock-on framing and shake together)")
    return lines


def sheets(folder, setup, frames, offsets, columns=4, cell=(480, 270)):
    from PIL import Image, ImageDraw

    fps = setup["fps"]
    anchor = setup["contact_frame"]
    if anchor is None:
        swing = first(frames, lambda f: f[setup["attacker"]]["montage"])
        anchor = (swing or 0) + 20
    picks = [anchor + o for o in offsets if 0 <= anchor + o < len(frames)]
    for view in ("side", "view"):
        rows = math.ceil(len(picks) / columns)
        sheet = Image.new("RGB", (columns * cell[0], rows * cell[1]))
        draw = ImageDraw.Draw(sheet)
        for slot, index in enumerate(picks):
            picture = Image.open(folder / f"{view}_{index:04d}.png").convert("RGB").resize(cell)
            x, y = slot % columns * cell[0], slot // columns * cell[1]
            sheet.paste(picture, (x, y))
            draw.rectangle((x, y, x + 150, y + 16), fill=(0, 0, 0))
            draw.text((x + 4, y + 2), f"{1000 * (index - anchor) / fps:+.0f} ms  frame {index}", fill=(255, 255, 0))
        sheet.save(folder / f"sheet_{view}.png")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("take", type=Path, nargs="+", help="A take folder, or a session folder for all of its takes")
    parser.add_argument("--sheets", action="store_true", help="Write sheet_side.png and sheet_view.png in each take")
    parser.add_argument("--offsets", type=int, nargs="+", default=OFFSETS, help="Frames from the contact to show")
    args = parser.parse_args()
    for path in args.take:
        for file in sorted(path.glob("*/frames.json")) or [path / "frames.json"]:
            take = json.loads(file.read_text())
            print("\n".join(timeline(take["setup"], take["frames"])))
            if args.sheets:
                sheets(file.parent, take["setup"], take["frames"], args.offsets)
