# editor-py: fresh-siblings
"""Lead: option1, fit the complete cleaned head (hair retained) with UE5.8 APIs."""
import json
import traceback

import unreal
from capture_quality import validate_frame
from common import CONFIG, PACKAGE, SAVED, asset, editing, one_output, write


def main():
    captures = json.loads((SAVED / 'sources.json').read_text())
    if captures['status'] != 'passed' or captures['config'] != CONFIG:
        raise RuntimeError('Run capture_fit.py --sources-only for these exact imported inputs first')
    view = captures['views']['proxy-front']
    image_size, pixels = unreal.PromotedFrameUtils.get_promoted_frame_as_pixel_array_from_disk(view['png'])
    if image_size.x != view['width'] or image_size.y != view['height']:
        raise RuntimeError('Tracking portrait dimensions do not match capture camera')
    # Also reject an old sources.json/PNG that predates capture-quality validation.
    validate_frame(pixels, image_size.x, image_size.y)
    mesh = asset('proxy')  # option1: no cropping, masking, hair deletion or body mesh
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    _, name = tools.create_unique_asset_name(PACKAGE + '/MHC_AME_Head_Option1', '')
    character = tools.create_asset(name, PACKAGE, unreal.MetaHumanCharacter,
                                   unreal.new_object(type=unreal.MetaHumanCharacterFactoryNew))
    if not character:
        raise RuntimeError('Character creation failed; inspect Core Data and editor log')
    report = {'status': 'running', 'character': character.get_path_name(), 'config': CONFIG, 'camera': view}
    write('fit.json', report)
    try:
        with editing(character) as api:
            # Same out-param handling as Epic's installed example_conform_from_custom_mesh.py.
            curves = one_output(api.track_face_landmarks_from_image(pixels, image_size.x, image_size.y))
            if not curves or not hasattr(curves, 'items'):
                raise RuntimeError('No facial curves detected. Use GUI Trace Facial Features/manual curve editing')
            vertices, indices = api.get_mesh_data_for_conforming(mesh)
            if not vertices or not indices:
                raise RuntimeError('Cleaned head has no conformable MeshDescription')
            target = unreal.ConformTargetMesh()
            target.target_parts_type = unreal.TargetPartsType.HEAD_ONLY
            target.head_vertices, target.head_vertex_indices = vertices, indices
            params = unreal.ConformTargetParams()
            params.conform_target_mesh = target
            params.auto_solve = True
            params.estimate_body_joints_from_mesh = False
            settings = unreal.BodyConformSolveSettings()
            settings.pipeline_name = 'head_only'  # MeshImportTool.cpp: HeadOnly default pipeline
            params.body_conform_solve_settings = settings
            camera = unreal.MinimalViewInfo()
            camera.location = unreal.Vector(*view['location'])
            camera.rotation = unreal.Rotator(pitch=view['rotation'][0], yaw=view['rotation'][1], roll=view['rotation'][2])
            camera.fov, camera.aspect_ratio = view['fov'], image_size.x / image_size.y
            camera.projection_mode = unreal.CameraProjectionMode.PERSPECTIVE
            params.camera_view_info, params.image_size = camera, image_size
            params.curve_tracking_points = curves
            key = unreal.MetaHumanCharacterTargetMeshKey()
            key.head_mesh = mesh
            report.update(curves=len(curves), vertices=len(vertices), triangles=len(indices) // 3)
            write('fit.json', report)
            if not api.conform_to_target_meshes(character, key, params):
                raise RuntimeError('Head-only conform returned false; inspect native solve diagnostics')
            # Matches the shipped example: canonicalize only after successful native solve.
            api.commit_posed_state_as_a_pose(character, key)
            if not unreal.EditorAssetLibrary.save_loaded_asset(character):
                raise RuntimeError('Solved character could not be saved')
            report['status'] = 'solved'
            write('fit.json', report)
            print(f'Head-only conform succeeded: {character.get_path_name()}')
    except Exception:
        report.update(status='failed', error=traceback.format_exc())
        write('fit.json', report)
        raise


if __name__ == '__main__':
    main()
