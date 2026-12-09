"""Apply the saved Mechanic Girl Grip draft. Run through scripts/editor-py with PIE stopped."""

import unreal

REVIEW = "/Game/AME/MechanicGirl/Review/"
DRAFT_GRIP = REVIEW + "AS_MechanicGirl_DaggerGripDraft"
DRAFT_MOUNTS = REVIEW + "DA_MechanicGirl_DaggerMountDraft"
GAME_GRIP = "/Game/AME/Combat/Animation/AS_EngineerGrip"
GAME_GRAPH = "/Game/AME/Combat/Animation/ABP_EngineerGrip"
GAME_STANCE = "/Game/AME/Engineer/Data/DA_EngineerWeaponStance"
FINGERS = {
    f"{finger}_{joint:02d}_{hand}"
    for hand in ("l", "r")
    for finger in ("thumb", "index", "middle", "ring", "pinky")
    for joint in range(1, 4)
}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def main():
    require(
        not unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).is_in_play_in_editor(),
        "Stop PIE before applying the saved grip draft.",
    )
    saver = unreal.EditorLoadingAndSavingUtils
    relevant = {DRAFT_GRIP, DRAFT_MOUNTS, GAME_GRIP, GAME_GRAPH, GAME_STANCE}
    dirty = {package.get_name() for package in saver.get_dirty_content_packages()}
    require(not (dirty & relevant), "Save the Grip draft and resolve pending edits on the gameplay grip assets first.")

    draft = unreal.load_asset(DRAFT_GRIP)
    draft_mounts = unreal.load_asset(DRAFT_MOUNTS)
    pose = unreal.load_asset(GAME_GRIP)
    blueprint = unreal.load_asset(GAME_GRAPH)
    stance = unreal.load_asset(GAME_STANCE)
    require(all((draft, draft_mounts, pose, blueprint, stance)), "A required grip or stance asset is missing.")
    require(pose.get_skeleton() == draft.get_skeleton(), "The grip draft and gameplay sequence must use the same rig.")
    require(
        stance.get_editor_property("grip_post_process_class") == blueprint.generated_class(),
        "The stance no longer uses the expected gameplay grip Anim Blueprint.",
    )
    graph = unreal.BlueprintGraphEditor.get_graph_editor_by_name(blueprint, "AnimGraph")
    evaluators = graph.list_nodes_of_class(unreal.AnimGraphNode_SequenceEvaluator)
    require(
        len(evaluators) == 2
        and all(node.get_editor_property("node").get_editor_property("sequence") == pose for node in evaluators),
        "The gameplay grip graph no longer reads the shared sequence for both hands.",
    )

    lib = unreal.AnimationLibrary
    require(
        set(map(str, lib.get_animation_track_names(draft))) == FINGERS
        and FINGERS <= set(map(str, lib.get_animation_track_names(pose))),
        "Expected all 30 Mechanic Girl finger tracks in both grip sequences.",
    )
    require(lib.get_num_keys(pose) == lib.get_num_keys(draft) == 2, "Expected two keys in each static grip sequence.")
    changed_tracks = {}
    for bone in sorted(FINGERS):
        frames = [lib.get_bone_pose_for_frame(draft, bone, frame, False) for frame in range(2)]
        if any(not key.equals(lib.get_bone_pose_for_frame(pose, bone, frame, False)) for frame, key in enumerate(frames)):
            changed_tracks[bone] = frames

    changed_mounts = {}
    for side in ("left", "right"):
        approved = draft_mounts.get_editor_property(side)
        runtime = stance.get_editor_property(side)
        require(
            runtime.get_editor_property("hand_socket") == approved.get_editor_property("hand_socket"),
            f"The {side} hand socket differs from the saved draft.",
        )
        transform = approved.get_editor_property("grip_transform")
        if not transform.equals(runtime.get_editor_property("grip_transform")):
            runtime.set_editor_property("grip_transform", transform)
            changed_mounts[side] = runtime

    if not (changed_tracks or changed_mounts):
        print("The saved Grip draft already matches gameplay.")
        return

    with unreal.ScopedEditorTransaction("Apply saved Mechanic Girl Grip draft"):
        if changed_tracks:
            controller = pose.controller
            controller.open_bracket("Apply saved equipped fingers", True)
            try:
                for bone, frames in changed_tracks.items():
                    require(
                        controller.set_bone_track_keys(
                            bone,
                            [key.translation for key in frames],
                            [key.rotation for key in frames],
                            [key.scale3d for key in frames],
                        ),
                        f"Unreal declined the grip keys for {bone}.",
                    )
            finally:
                controller.close_bracket()
        if changed_mounts:
            stance.modify()
            for side, mount in changed_mounts.items():
                stance.set_editor_property(side, mount)

    packages = [item.get_package() for item, changes in ((pose, changed_tracks), (stance, changed_mounts)) if changes]
    require(saver.save_packages(packages, True), "Unreal could not save the updated grip or stance package.")
    print(f"Applied {len(changed_tracks)} finger tracks and {len(changed_mounts)} dagger mounts to gameplay.")


if __name__ == "__main__":
    main()
