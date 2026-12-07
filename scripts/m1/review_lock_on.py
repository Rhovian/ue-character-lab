# editor-py: deferred
"""Stage a passive lock-on target on the floor ahead of the player in greybox PIE."""

import json
import time
import traceback
from pathlib import Path

import unreal as ue

level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
target_class = ue.load_class(None, "/Game/AME/Combat/Fixtures/BP_TrainingTarget_M1.BP_TrainingTarget_M1_C")
world = editor.get_game_world() if level.is_in_play_in_editor() else editor.get_editor_world()
if not world or ue.GameplayStatics.get_current_level_name(world) != "L_Greybox" or not target_class:
    raise RuntimeError("Open L_Greybox with the A10 training target available.")
deadline = time.monotonic() + 30


def tick(_):
    try:
        if time.monotonic() > deadline:
            raise TimeoutError("Timed out waiting for the gameplay pawn.")
        world = editor.get_game_world()
        pc = ue.GameplayStatics.get_player_controller(world, 0) if world else None
        pawn = pc.get_controlled_pawn() if pc else None
        if not pawn or ue.GameplayStatics.get_time_seconds(world) < 1:
            return
        if not pc.has_authority():
            raise RuntimeError("Use standalone or listen-server PIE to stage the target.")
        targets = ue.GameplayStatics.get_all_actors_of_class(world, target_class)
        if not targets:
            ahead = ue.Rotator(yaw=pc.get_control_rotation().yaw).get_forward_vector()
            spot = pawn.get_actor_location() + ahead * 300
            up = ue.Vector(0, 0, 1)
            hit = ue.SystemLibrary.line_trace_single(
                world,
                spot + up * 100,
                spot - up * 400,
                ue.TraceTypeQuery.TRACE_TYPE_QUERY1,
                False,
                [pawn],
                ue.DrawDebugTrace.NONE,
                True,
            )
            if not hit or hit.to_tuple()[7].z < 0.7:
                raise RuntimeError("Face an open, level patch of ground and rerun the command.")
            ue.SystemLibrary.execute_console_command(world, "summon " + target_class.get_path_name(), pc)
            (target,) = ue.GameplayStatics.get_all_actors_of_class(world, target_class)
            half_height = target.get_component_by_class(ue.CapsuleComponent).get_scaled_capsule_half_height()
            target.set_actor_location(hit.to_tuple()[5] + up * (half_height + 1), False, True)
        ok, message = True, "Training target ready in PIE."
    except Exception:  # noqa: BLE001 - return editor callback failures to the waiting command
        ok, message = False, traceback.format_exc()
    ue.unregister_slate_post_tick_callback(handle)
    Path(globals()["EDITOR_PY_DEFERRED_RESULT"]).write_text(json.dumps({"ok": ok, "output": message + "\n"}))


handle = ue.register_slate_post_tick_callback(tick)
if not level.is_in_play_in_editor():
    level.editor_request_begin_play()
print("__EDITOR_PY_DEFERRED__")
