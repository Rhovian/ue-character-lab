# editor-py: fresh-siblings
"""Lead: import the original OBJ pair, baking the checked source-to-UE rotation."""
import hashlib
import json

import unreal
from common import CONFIG, PACKAGE, ROOT, SAVED, asset, write, xyz


def main():
    previous = json.loads((SAVED / 'import.json').read_text()) if (SAVED / 'import.json').exists() else {}
    report = {'status': 'running', 'inputs': {}}
    write('import.json', report)
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    level = PACKAGE + '/L_FittingReview'
    if not unreal.EditorAssetLibrary.does_asset_exist(level):
        if not levels.new_level(level):
            raise RuntimeError('Could not create fitting review level')
    elif not levels.load_level(level):
        raise RuntimeError('Could not load fitting review level')
    for kind, entry in CONFIG['inputs'].items():
        source = ROOT / entry['file']
        if hashlib.sha256(source.read_bytes()).hexdigest() != entry['sha256']:
            raise RuntimeError(f'{kind} OBJ changed; regenerate reviewed import manifest')
        exists = unreal.EditorAssetLibrary.does_asset_exist(entry['asset'])
        if exists and previous.get('inputs', {}).get(kind, {}).get('sha256') != entry['sha256']:
            raise RuntimeError(f'{kind}: existing asset has no matching import provenance; inspect/reimport it explicitly')
        if not exists:
            options = unreal.FbxImportUI()
            options.automated_import_should_detect_type = False
            options.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
            options.import_mesh = True
            options.import_materials = kind == 'reference'
            options.import_textures = kind == 'reference'
            data = options.static_mesh_import_data
            data.combine_meshes = True
            data.auto_generate_collision = False
            data.generate_lightmap_u_vs = False
            data.build_nanite = False
            data.convert_scene = False
            data.convert_scene_unit = False
            data.import_uniform_scale = 1.0
            # UE5.8 FbxMainImport.cpp skips ConvertScene for OBJ; FbxUtilsImport.cpp
            # flips Y. This rotation maps (x,-y,z) to (z,-x,y): +X front, +Z up.
            data.import_rotation = unreal.Rotator(pitch=0, yaw=-90, roll=90)
            task = unreal.AssetImportTask()
            task.filename = str(source)
            task.destination_path, task.destination_name = entry['asset'].rsplit('/', 1)
            task.factory = unreal.FbxFactory()
            task.options, task.automated, task.save = options, True, True
            task.replace_existing = False
            unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        mesh = asset(kind)
        box = mesh.get_bounding_box()
        bounds = [xyz(box.min), xyz(box.max)]
        error = max(abs(a - b) for side, expected in zip(bounds, entry['ue_bounds_cm'], strict=True)
                    for a, b in zip(side, expected, strict=True))
        if error > .1:
            raise RuntimeError(f'{kind}: axes/scale gate failed ({error:.3f} cm). Inspect OBJ rotation/import settings')
        if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError(f'Could not save {entry["asset"]}')
        report['inputs'][kind] = {'asset': entry['asset'], 'sha256': entry['sha256'], 'bounds_cm': bounds}
        write('import.json', report)
        print(f'{kind}: imported/reused; checked +X front/+Z up bounds {bounds}')
    report['status'] = 'passed'
    write('import.json', report)


if __name__ == '__main__':
    main()
