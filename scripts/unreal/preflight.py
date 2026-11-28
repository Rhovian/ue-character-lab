# editor-py: fresh-siblings
"""Lead: inspect live Python bindings before importing large assets; no asset writes."""
import unreal
from common import write

REQUIRED = {
    'MetaHumanCharacterEditorSubsystem': ['try_add_object_to_edit', 'is_object_added_for_editing',
        'remove_object_to_edit', 'get_mesh_data_for_conforming', 'track_face_landmarks_from_image',
        'conform_to_target_meshes', 'commit_posed_state_as_a_pose', 'spawn_meta_human_actor'],
    'PromotedFrameUtils': ['get_promoted_frame_as_pixel_array_from_disk'],
    'RenderingLibrary': ['create_render_target2d', 'read_render_target', 'export_render_target'],
    'SceneCaptureComponent2D': ['capture_scene', 'show_only_component', 'clear_show_only_components'],
}
report = {'engine': unreal.SystemLibrary.get_engine_version(), 'functions': {}}
for name, methods in REQUIRED.items():
    cls = getattr(unreal, name)
    for method in methods:
        function = getattr(cls, method)
        report['functions'][name + '.' + method] = function.__doc__
for name, fields in {
    'ConformTargetMesh': ['target_parts_type', 'head_vertices', 'head_vertex_indices'],
    'ConformTargetParams': ['conform_target_mesh', 'curve_tracking_points', 'camera_view_info', 'image_size', 'auto_solve'],
    'BodyConformSolveSettings': ['pipeline_name'],
    'MetaHumanCharacterTargetMeshKey': ['head_mesh'],
}.items():
    obj = getattr(unreal, name)()
    for field in fields:
        obj.get_editor_property(field)
assert unreal.TargetPartsType.HEAD_ONLY is not None
report['status'] = 'passed'
write('runtime-api.json', report)
print(f'Live binding preflight passed ({len(report["functions"])} functions); Saved/Fitting/runtime-api.json')
