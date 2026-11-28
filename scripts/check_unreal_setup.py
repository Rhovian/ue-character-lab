"""Validate UE setup without importing unreal, launching an editor or opening sockets."""
import ast
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = Path('/Users/Shared/Epic Games/UE_5.8/Engine')


def main():
    project = json.loads((ROOT / 'CharacterLab.uproject').read_text())
    version = json.loads((ENGINE / 'Build/Build.version').read_text())
    assert project['EngineAssociation'] == '5.8' and version['MinorVersion'] == 8
    assert not project.get('Modules') and not (ROOT / 'Source').exists()
    plugins = {p.stem: p for p in (ENGINE / 'Plugins').rglob('*.uplugin')}
    enabled = []
    for entry in project['Plugins']:
        assert entry['Name'] in plugins, f'missing plugin: {entry["Name"]}'
        json.loads(plugins[entry['Name']].read_text())
        if entry['Enabled']:
            enabled.append(entry['Name'])
    assert {'MetaHumanCharacter', 'MetaHuman', 'ModelContextProtocol', 'PythonScriptPlugin'} <= set(enabled)
    assert all(not p['Enabled'] for p in project['Plugins'] if p['Name'] in ['AllToolsets', 'MCPClientToolset'])
    connection = json.loads((ROOT / '.mcp.json').read_text())
    assert connection['mcpServers']['unreal']['url'] == 'http://127.0.0.1:8000/mcp'
    mh = ENGINE / 'Plugins/MetaHuman/MetaHumanCharacter'
    tech = ENGINE / 'Plugins/MetaHuman/MetaHumanCoreTechLib'
    evidence = {
        mh / 'Source/MetaHumanCharacterEditor/Public/MetaHumanCharacterEditorSubsystem.h':
            ['TryAddObjectToEdit', 'ConformToTargetMeshes', 'GetMeshDataForConforming',
             'TrackFaceLandmarksFromImage', 'CommitPosedStateAsAPose', 'SpawnMetaHumanActor'],
        tech / 'Source/MetaHumanCoreTechLib/Public/MetaHumanConformTargetParams.h':
            ['HeadOnly', 'HeadVertices', 'HeadVertexIndices', 'CameraViewInfo', 'ImageSize', 'bAutoSolve'],
        mh / 'Source/MetaHumanCharacterEditor/Private/Tools/MetaHumanCharacterEditorMeshImportTool.cpp':
            ['"head_only"'],
        mh / 'Content/Python/examples/example_conform_from_custom_mesh.py':
            ['get_mesh_data_for_conforming', 'track_face_landmarks_from_image', 'try_add_object_to_edit'],
    }
    hashes = {}
    for path, tokens in evidence.items():
        content = path.read_text()
        assert all(token in content for token in tokens), f'API evidence changed: {path}'
        hashes[str(path.relative_to(ENGINE))] = hashlib.sha256(path.read_bytes()).hexdigest()
    for plugin, module in [('MetaHumanCharacter', 'MetaHumanCharacterEditor'),
                           ('MetaHuman', 'MetaHumanIdentity'), ('ModelContextProtocol', 'ModelContextProtocolEditor')]:
        binary = plugins[plugin].parent / f'Binaries/Mac/libUnrealEditor-{module}.dylib'
        assert binary.exists(), f'missing Mac module: {binary}'
    config = json.loads((ROOT / 'unreal-fitting.json').read_text())
    for entry in config['inputs'].values():
        assert hashlib.sha256((ROOT / entry['file']).read_bytes()).hexdigest() == entry['sha256']
        lo, hi = entry['ue_bounds_cm']
        assert 28 < hi[2] - lo[2] < 32, 'provisional 30cm Z-up height changed'
    for path in list((ROOT / 'scripts/unreal').glob('*.py')) + list((ROOT / 'Content/Python').glob('*.py')):
        ast.parse(path.read_text(), filename=str(path))
    for filename in ['editor.sh', 'editor-py', 'editor-mcp', 'editor_port.py', 'editor_process.py']:
        assert (ROOT / 'scripts' / filename).stat().st_mode & 0o111
    assert 'view_ready.py' not in (ROOT / 'scripts/editor.sh').read_text()
    report = {'status': 'offline_passed', 'engine': version, 'plugins': enabled, 'header_hashes': hashes,
              'runtime': 'not tested; no editor or MCP connection made'}
    (ROOT / 'reports/unreal-setup-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(f'UE {version["MajorVersion"]}.{version["MinorVersion"]}.{version["PatchVersion"]}: content-only project parses')
    print(f'{len(enabled)} enabled plugins exist; Mac Creator/Identity/MCP modules exist')
    print('5.8 headers/example, OBJ hashes/Z-up bounds, script syntax, executable tools and localhost MCP config: OK')
    print('Runtime checks intentionally not run; wrote reports/unreal-setup-validation.json')


if __name__ == '__main__':
    main()
