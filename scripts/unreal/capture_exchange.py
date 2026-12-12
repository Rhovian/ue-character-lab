# editor-py: deferred
"""Play melee exchanges in greybox PIE at a fixed frame rate and record every frame. See docs/a10/game-feel.md.

    scripts/editor-py scripts/unreal/capture_exchange.py hit block miss taken guard deflect

The engineer's takes press the real keys: hit, block (the opponent guards) and miss (out of reach). The
opponent's takes switch its practice attacks on: taken (the engineer stands), guard (holds guard) and deflect
(presses guard half a deflect window before the contact, which needs guard or taken earlier in the same command
to learn when that is). Each take saves frames.json and two pictures per frame, a fixed side view and the
player's own view, under runs/exchanges. Summarize them with summarize_exchange.py.
"""

import argparse
import json
import time
import traceback
from datetime import UTC, datetime
from pathlib import Path

import unreal as ue

ENGINEER_TAKES = ("hit", "block", "miss")
OPPONENT_TAKES = ("taken", "guard", "deflect")
parser = argparse.ArgumentParser()
parser.add_argument("takes", nargs="+", choices=ENGINEER_TAKES + OPPONENT_TAKES)
parser.add_argument("--fps", type=int, default=60, help="Fixed game frames per second")
parser.add_argument("--range", type=float, default=150, help="Distance between the two at the start, in cm")
parser.add_argument("--miss-range", type=float, default=420, help="Starting distance for the miss take")
parser.add_argument("--seconds", type=float, default=2.6, help="Recorded length of each take")
parser.add_argument("--size", type=int, nargs=2, default=(960, 540), metavar=("W", "H"))
parser.add_argument("--side", type=float, default=1, help="1 or -1: which flank the side view stands on")
parser.add_argument("--console", action="append", default=[], help="Console command to run first. Repeatable.")
parser.add_argument("--sound", action="store_true",
                    help="Record what the game plays into sound.wav. Runs in real time and takes no pictures.")
parser.add_argument("--viewport-shot", type=int, metavar="FRAMES",
                    help="Also save the real viewport this many frames after each contact, to check the pictures against")
args = parser.parse_args()

level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
if level.is_in_play_in_editor():
    raise RuntimeError("This capture starts its own PIE session. Stop the current one first.")
session = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir())) / "runs/exchanges"
session = session / f"{datetime.now(UTC):%Y%m%dT%H%M%SZ}"
performance = ue.get_default_object(ue.load_class(None, "/Script/UnrealEd.EditorPerformanceSettings"))
throttle = performance.get_editor_property("bThrottleCPUWhenNotForeground")
misc = ue.get_default_object(ue.load_class(None, "/Script/UnrealEd.LevelEditorMiscSettings"))
background_audio = misc.get_editor_property("bAllowBackgroundAudio")
deadline = time.monotonic() + 120 + 90 * len(args.takes)
UP = ue.Vector(0, 0, 1)
GUARD_HIT = 3  # EAMEGuardPhase::Hit
held = set()
state = {}


def vec(v):
    return [round(v.x, 2), round(v.y, 2), round(v.z, 2)]


def capture():
    while True:
        world = editor.get_game_world()
        pc = ue.GameplayStatics.get_player_controller(world, 0) if world else None
        pawn = pc.get_controlled_pawn() if pc else None
        if pawn and ue.GameplayStatics.get_time_seconds(world) >= 1:
            break
        yield
    state.update(world=world, pc=pc)
    opponents = ue.GameplayStatics.get_all_actors_of_class(world, ue.AMEMeleeOpponent)
    weapon = pawn.get_component_by_class(ue.AMEWeaponStanceComponent)
    if not opponents or not weapon:
        raise RuntimeError("The capture needs the engineer and a melee opponent in the level.")
    opponent = opponents[0]

    def console(command):
        ue.SystemLibrary.execute_console_command(world, command, pc)

    def clock():
        return ue.GameplayStatics.get_time_seconds(world)

    def wait(seconds):
        start = clock()
        while clock() - start < seconds:
            yield

    def key(name, down):
        console(f"Input.+key {name} 1" if down else f"Input.-key {name}")
        (held.add if down else held.discard)(name)

    for command in ("Log LogAMECombat Verbose", f"t.OverrideFPS {0 if args.sound else args.fps}", "AME.Opponent.Engage 0",
                    "AME.Opponent.Guard 0", "AME.Opponent.Attacks lights", *args.console):
        console(command)

    cameras = {}
    for name in ("side", "view"):
        before = set(ue.GameplayStatics.get_all_actors_of_class(world, ue.SceneCapture2D))
        console("summon " + ue.SceneCapture2D.static_class().get_path_name())
        (actor,) = set(ue.GameplayStatics.get_all_actors_of_class(world, ue.SceneCapture2D)) - before
        component = actor.capture_component2d
        target = ue.RenderingLibrary.create_render_target2d(
            world, args.size[0], args.size[1], ue.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
        component.set_editor_property("texture_target", target)
        component.set_editor_property("capture_source", ue.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
        component.set_editor_property("capture_every_frame", False)
        component.set_editor_property("capture_on_movement", False)
        component.set_editor_property("always_persist_rendering_state", True)
        cameras[name] = (actor, component, target)

    fighters = {
        "engineer": (pawn, pawn.mesh, [c for c in pawn.get_components_by_class(ue.StaticMeshComponent)
                                       if c.get_name().startswith("StanceWeapon")]),
        "opponent": (opponent, opponent.mesh, list(opponent.get_components_by_class(ue.StaticMeshComponent))),
    }
    home, home_rotation = opponent.get_actor_location(), opponent.get_actor_rotation()
    ahead = home_rotation.get_forward_vector()

    def fighter(actor, mesh, weapons):
        anim = mesh.get_anim_instance()
        montage = anim.get_current_active_montage() if anim else None
        return {
            "loc": vec(actor.get_actor_location()),
            "yaw": round(actor.get_actor_rotation().yaw, 2),
            "speed": round(actor.get_velocity().length(), 1),
            "rate": mesh.get_editor_property("global_anim_rate_scale"),
            "montage": montage.get_name() if montage else None,
            "position": round(anim.montage_get_position(montage), 4) if montage else None,
            "play_rate": anim.montage_get_play_rate(montage) if montage else None,
            "melee": {str(k): v for k, v in ue.AMEPoseCaptureLibrary.get_melee_state(actor).items()},
            "hands": {bone: vec(mesh.get_socket_location(bone)) for bone in ("hand_l", "hand_r")},
            "weapons": {c.get_name(): vec(c.get_world_location()) for c in weapons},
        }

    def place(distance):
        opponent.set_actor_location(home, False, True)
        opponent.set_actor_rotation(home_rotation, True)
        spot = home + ahead * distance
        pawn.set_actor_location(ue.Vector(spot.x, spot.y, pawn.get_actor_location().z), False, True)
        facing = ue.MathLibrary.find_look_at_rotation(pawn.get_actor_location(), home)
        pawn.set_actor_rotation(ue.Rotator(yaw=facing.yaw), True)
        pc.set_control_rotation(ue.Rotator(pitch=-10, yaw=facing.yaw))
        middle = (pawn.get_actor_location() + home) * 0.5
        flank = ue.Vector(-ahead.y, ahead.x, 0) * args.side
        eye = middle + flank * 400 + UP * 30
        actor, component, _ = cameras["side"]
        actor.set_actor_location_and_rotation(eye, ue.MathLibrary.find_look_at_rotation(eye, middle + UP * 20), False, True)
        component.set_editor_property("fov_angle", 42)

    def shoot(folder, index):
        manager = pc.player_camera_manager
        if args.sound:
            return {"loc": vec(manager.get_camera_location()), "fov": round(manager.get_fov_angle(), 3),
                    "rot": [0, 0, 0]}
        actor, component, _ = cameras["view"]
        actor.set_actor_location_and_rotation(manager.get_camera_location(), manager.get_camera_rotation(), False, True)
        component.set_editor_property("fov_angle", manager.get_fov_angle())
        for name, (_, component, target) in cameras.items():
            component.capture_scene()
            ue.RenderingLibrary.export_render_target(world, target, str(folder), f"{name}_{index:04d}.png")
        return {"loc": vec(manager.get_camera_location()), "fov": round(manager.get_fov_angle(), 3),
                "rot": [round(v, 3) for v in (manager.get_camera_rotation().pitch, manager.get_camera_rotation().yaw,
                                               manager.get_camera_rotation().roll)]}

    place(args.range)
    yield from wait(0.5)
    if not weapon.state.armed:
        # Taking the lock draws the weapons. A swing starts and a guard holds only against a locked enemy.
        key("Q", True)
        yield
        yield
        key("Q", False)
        start = clock()
        while not weapon.state.armed or weapon.state.transition_start >= 0:
            if clock() - start > 5:
                raise RuntimeError("The weapons did not draw: the lock was not taken on the opponent.")
            yield
    learned = {}
    report = []
    count = round(args.seconds * args.fps)  # in real time the frame rate is the editor's, so this is a floor
    for number, take in enumerate(args.takes):
        attacker, defender = ("engineer", "opponent") if take in ENGINEER_TAKES else ("opponent", "engineer")
        place(args.miss_range if take == "miss" else args.range)
        yield from wait(1.0)
        folder = session / f"{number:02d}-{take}"
        folder.mkdir(parents=True)
        press_at = None
        if take == "block":
            console("AME.Opponent.Guard 1")
            yield from wait(1.0)
        if take == "guard":
            key("RightMouseButton", True)
            yield from wait(0.8)  # well past the deflect window, so the contact is an ordinary block
        if take in ENGINEER_TAKES:
            key("LeftMouseButton", True)
        else:
            console("AME.Opponent.Engage 1")
            start = clock()
            while not opponent.mesh.get_anim_instance().get_current_active_montage():
                if clock() - start > 8:
                    raise RuntimeError("The opponent did not swing.")
                yield
            console("AME.Opponent.Engage 0")
            swing = fighter(*fighters["opponent"])
            if take == "deflect":
                if swing["montage"] not in learned:
                    raise RuntimeError(f"Run guard or taken before deflect to learn when {swing['montage']} connects.")
                lead = 0.5 * pawn.get_component_by_class(ue.AMEMeleeComponent).guard.deflect_window
                press_at = learned[swing["montage"]] - lead * swing["play_rate"]
        frames, contact, index = [], None, 0
        if args.sound:
            ue.AudioMixerLibrary.start_recording_output(world, args.seconds + 2)
            started = time.monotonic()
        while index < count:
            if frames and round(clock(), 4) == frames[-1]["t"]:
                yield  # the editor ticked without the game, as it does while an asset finishes loading
                continue
            if take in ENGINEER_TAKES and index == 3:
                key("LeftMouseButton", False)
            row = {"i": index, "t": round(clock(), 4)}
            if args.sound:
                row["recorded_s"] = round(time.monotonic() - started, 4)
            row.update({name: fighter(*parts) for name, parts in fighters.items()})
            if press_at is not None and "RightMouseButton" not in held and (row["opponent"]["position"] or 0) >= press_at:
                key("RightMouseButton", True)
            row["keys"] = sorted(held)
            row["camera"] = shoot(folder, index)
            frames.append(row)
            struck = row[defender]["melee"]
            if contact is None and (struck.get("Reacting") or struck.get("GuardPhase") == GUARD_HIT
                                    or min(row["engineer"]["rate"], row["opponent"]["rate"]) < 1):
                contact = index
                if frames[-2][attacker]["montage"]:
                    learned[frames[-2][attacker]["montage"]] = frames[-2][attacker]["position"]
            if args.viewport_shot is not None and contact is not None and index == contact + args.viewport_shot:
                console("HighResShot 1")
            index += 1
            yield
        for name in list(held):
            key(name, False)
        console("AME.Opponent.Guard 0")
        if args.sound:
            yield from wait(1.0)  # let the tails ring out
            ue.AudioMixerLibrary.stop_recording_output(
                world, ue.AudioRecordingExportType.WAV_FILE, "sound", str(folder))
        setup = {"take": take, "fps": None if args.sound else args.fps, "attacker": attacker, "defender": defender, "contact_frame": contact,
                 "range_cm": args.miss_range if take == "miss" else args.range, "console": args.console,
                 "guard_press_position": press_at, "map": world.get_name()}
        (folder / "frames.json").write_text(json.dumps({"version": 1, "setup": setup, "frames": frames}), encoding="utf-8")
        report.append(f"{take}: {len(frames)} frames, contact at frame {contact}, {folder}")
        yield from wait(1.5)
    return "\n".join(report)


def tick(_):
    try:
        if time.monotonic() > deadline:
            raise TimeoutError("Timed out before the takes finished.")
        next(take_generator)
        return
    except StopIteration as end:
        ok, message = True, str(end.value)
    except Exception:  # noqa: BLE001 - return editor callback failures to the waiting command
        ok, message = False, traceback.format_exc()
    ue.unregister_slate_post_tick_callback(handle)
    if state:
        for command in [f"Input.-key {name}" for name in held] + ["t.OverrideFPS 0", "Log LogAMECombat Log"]:
            ue.SystemLibrary.execute_console_command(state["world"], command, state["pc"])
    performance.set_editor_property("bThrottleCPUWhenNotForeground", throttle, ue.PropertyAccessChangeNotifyMode.NEVER)
    misc.set_editor_property("bAllowBackgroundAudio", background_audio, ue.PropertyAccessChangeNotifyMode.NEVER)
    level.editor_request_end_play()
    Path(globals()["EDITOR_PY_DEFERRED_RESULT"]).write_text(json.dumps({"ok": ok, "output": message + "\n"}))


take_generator = capture()
performance.set_editor_property("bThrottleCPUWhenNotForeground", False, ue.PropertyAccessChangeNotifyMode.NEVER)
if args.sound:
    misc.set_editor_property("bAllowBackgroundAudio", True, ue.PropertyAccessChangeNotifyMode.NEVER)
handle = ue.register_slate_post_tick_callback(tick)
level.editor_request_begin_play()
print("__EDITOR_PY_DEFERRED__")
