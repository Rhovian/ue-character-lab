# editor-py: deferred
"""Record a fresh CMC draw/stow take through scripts/editor-py. See docs/a10/animation-handoffs.md."""

import argparse
import json
import math
import time
import traceback
from datetime import UTC, datetime
from pathlib import Path

import unreal as ue

parser = argparse.ArgumentParser()
parser.add_argument("mode", choices=("idle", "jog"))
parser.add_argument("--yaw", type=float, default=0, help="Camera yaw offset from spawn, in degrees")
parser.add_argument("--lead", type=float, default=0.9, help="Seconds to settle into the starting gait")
parser.add_argument("--start-xy", type=float, nargs=2, metavar=("X", "Y"))
parser.add_argument("--bone", action="append", help="Source bone or source=visual bone. Repeat to select the chains.")
args = parser.parse_args()
if not math.isfinite(args.lead) or args.lead < 0:
    raise ValueError("--lead must be finite and nonnegative")
pairs = {}
for pair in args.bone or (
    "pelvis",
    "spine_05",
    "clavicle_l",
    "clavicle_r",
    "lowerarm_l",
    "lowerarm_r",
    "hand_l",
    "hand_r",
    "foot_l",
    "foot_r",
):
    source, sep, target = pair.partition("=")
    pairs[source] = target if sep else source

level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
if level.is_in_play_in_editor():
    raise RuntimeError("This capture starts its own PIE session. Stop the current take first.")
folder = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir())) / "runs/stance-transitions"
folder.mkdir(parents=True, exist_ok=True)
output = folder / f"{datetime.now(UTC):%Y%m%dT%H%M%S%fZ}-{args.mode}.json"
performance = ue.get_default_object(ue.load_class(None, "/Script/UnrealEd.EditorPerformanceSettings"))
throttle = performance.get_editor_property("bThrottleCPUWhenNotForeground")
deadline = time.monotonic() + 60 + args.lead


def transform(value):
    v, q = value.translation, value.rotation
    return [v.x, v.y, v.z, q.x, q.y, q.z, q.w]


def pose(mesh, names):
    return {bone: transform(mesh.get_socket_transform(bone, ue.RelativeTransformSpace.RTS_COMPONENT)) for bone in names}


def capture():
    while True:
        world = editor.get_game_world()
        pc = ue.GameplayStatics.get_player_controller(world, 0) if world else None
        pawn = pc.get_controlled_pawn() if pc else None
        if pawn and ue.GameplayStatics.get_time_seconds(world) >= 1:
            break
        yield
    weapon = pawn.get_component_by_class(ue.AMEWeaponStanceComponent)
    if not weapon or not weapon.stance or weapon.state.armed:
        raise RuntimeError("The capture needs a pawn starting unarmed with an assigned weapon stance.")
    source = pawn.mesh
    slot = next(
        (c for c in pawn.get_components_by_class(ue.ChildActorComponent) if c.get_name() == "VisualOverride"), None
    )
    visual = slot.child_actor.get_component_by_class(ue.SkeletalMeshComponent) if slot and slot.child_actor else source
    for mesh, names in ((source, pairs.keys()), (visual, pairs.values())):
        missing = [n for n in names if mesh.get_bone_index(n) < 0]
        if missing:
            raise ValueError(f"{mesh.get_name()} is missing {missing}. Supply the chain with --bone source=visual.")
    props = [
        c
        for c in pawn.get_components_by_class(ue.StaticMeshComponent)
        if c.get_name() in ("StanceWeaponLeft", "StanceWeaponRight")
    ]
    pp = source.get_post_process_instance()
    stance = weapon.stance
    mounts = {}
    for side in ("left", "right"):
        mount = stance.get_editor_property(side)
        hand, stow = (mount.get_editor_property(name) for name in ("hand_socket", "stow_socket"))
        if not all(visual.does_socket_exist(socket) for socket in (hand, stow)):
            raise ValueError(f"The visible mesh is missing a {side} weapon socket ({hand}, {stow}).")
        mounts[side] = (hand, mount.grip_transform.translation, stow, mount.stow_transform.translation)

    def mount_gap(hand, grip_offset, stow, stow_offset):
        space = ue.RelativeTransformSpace.RTS_COMPONENT
        held = visual.get_socket_transform(hand, space).transform_location(grip_offset)
        sheathed = visual.get_socket_transform(stow, space).transform_location(stow_offset)
        return (held - sheathed).length()

    def clock():
        return ue.GameplayStatics.get_time_seconds(world)

    rot = pc.get_control_rotation()
    rot.yaw += args.yaw
    pc.set_control_rotation(rot)
    if args.start_xy:
        pawn.set_actor_location(ue.Vector(*args.start_xy, pawn.get_actor_location().z), False, True)
    if args.mode == "jog":
        ue.SystemLibrary.execute_console_command(world, "Input.+key W 1", pc)
    start = clock()
    while clock() - start < args.lead or not pawn.get_movement_component().is_moving_on_ground():
        yield
    gait_speed = pawn.get_velocity().length()
    if args.mode == "jog" and gait_speed < 10:
        raise RuntimeError("The pawn did not move under forward input. Choose open ground for the take.")

    retarget = visual.get_anim_instance()
    info = {
        "map": world.get_name(),
        "stance": stance.get_path_name(),
        "source_mesh": source.get_skeletal_mesh_asset().get_path_name(),
        "visible_mesh": visual.get_skeletal_mesh_asset().get_path_name(),
        "mode": args.mode,
        "yaw": args.yaw,
        "lead": args.lead,
        "bones": pairs,
        "start_speed_cm_s": gait_speed,
        "follow_through_s": stance.get_editor_property("moving_draw_follow_through_seconds"),
        "contacts_s": {
            k: [
                stance.get_editor_property(side).get_editor_property(f"{k}_transfer_time") for side in ("left", "right")
            ]
            for k in ("draw", "stow")
        },
    }
    frames = []
    asc = pawn.get_component_by_class(ue.AbilitySystemComponent)
    for take in ("draw", "stow"):
        montage = stance.get_editor_property(f"{take}_montage")
        info[take] = montage.get_path_name()
        rate = montage.get_editor_property("rate_scale")
        if rate <= 0:
            raise ValueError(f"{take} has a nonpositive rate")
        duration = montage.get_play_length() / rate
        tail = max(0.5, montage.get_editor_property("blend_out").get_editor_property("blend_time") + 0.25)
        # Follow the per-arm blend beyond clip removal, even with a long follow-through or fade.
        tail = (
            max(tail, min(duration, stance.get_editor_property("moving_draw_follow_through_seconds")) + 0.25)
            if take == "draw"
            else tail
        )
        t0 = clock()
        if not asc or not asc.try_activate_ability_by_class(
            ue.load_class(None, "/Script/AME.AMEToggleWeaponStance"), False
        ):
            raise RuntimeError(f"The gameplay ability declined {take}.")
        yield
        count = 0
        while True:
            elapsed = clock() - t0
            cached = ue.AMEPoseCaptureLibrary.get_post_process_input_bones(source, list(pairs))
            if cached:
                if len(cached) != len(pairs):
                    raise ValueError("Requested input bones are absent at the active LOD.")
                frame = {
                    "take": take,
                    "t": elapsed,
                    "world_s": clock(),
                    "speed_cm_s": pawn.get_velocity().length(),
                    "facing_yaw": pawn.get_actor_rotation().yaw,
                    "armed": weapon.state.armed,
                    "transferring": weapon.state.transition_start >= 0,
                    "slot_s": pp.montage_get_position(montage),
                    "sockets": {c.get_name(): str(c.get_attach_socket_name()) for c in props},
                    "mount_gap_cm": {side: mount_gap(*mount) for side, mount in mounts.items()},
                    "at_destination": [
                        pp.get_editor_property(f"{side}_arm_at_destination") for side in ("left", "right")
                    ],
                    "input": {str(k): transform(v) for k, v in cached.items()},
                    "source": pose(source, pairs),
                    "visible": pose(visual, pairs.values()),
                }
                if isinstance(retarget, ue.AMEMechanicGirlRetargetAnimInstance):
                    active = retarget.get_editor_property("equipped_retargeter")
                    frame["equipped_retargeter"] = active.get_path_name() if active else None
                frames.append(frame)
                count += 1
            if elapsed >= duration + tail:
                break
            yield
        if count < 3 or weapon.state.transition_start >= 0 or weapon.state.armed != (take == "draw"):
            raise RuntimeError(f"{take} failed to finish with an evaluated pose and the expected stance.")
    if args.mode == "jog":
        ue.SystemLibrary.execute_console_command(world, "Input.-key W", pc)
    output.write_text(json.dumps({"version": 1, "setup": info, "frames": frames}), encoding="utf-8")
    return f"{len(frames)} evaluated frames saved to {output}"


def tick(_):
    try:
        if time.monotonic() > deadline:
            raise TimeoutError("Timed out waiting for the PIE pawn, gait or transfer.")
        next(take_generator)
        return
    except StopIteration as end:
        ok, message = True, str(end.value)
    except Exception:  # noqa: BLE001 - return editor callback failures to the waiting command
        ok, message = False, traceback.format_exc()
    ue.unregister_slate_post_tick_callback(handle)
    performance.set_editor_property("bThrottleCPUWhenNotForeground", throttle, ue.PropertyAccessChangeNotifyMode.NEVER)
    level.editor_request_end_play()
    Path(globals()["EDITOR_PY_DEFERRED_RESULT"]).write_text(json.dumps({"ok": ok, "output": message + "\n"}))


take_generator = capture()
performance.set_editor_property("bThrottleCPUWhenNotForeground", False, ue.PropertyAccessChangeNotifyMode.NEVER)
handle = ue.register_slate_post_tick_callback(tick)
level.editor_request_begin_play()
print("__EDITOR_PY_DEFERRED__")
