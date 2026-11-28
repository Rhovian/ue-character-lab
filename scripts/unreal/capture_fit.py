# editor-py: deferred
# editor-py: fresh-siblings
"""Lead: capture front/left/right views on editor ticks, then return a deferred result."""
import argparse
import json
import traceback

import unreal
from common import CONFIG, SAVED, asset, editing, write
from scene import Scene, source_frame


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sources-only', action='store_true')
    args = parser.parse_args()
    result_path = globals().get('EDITOR_PY_DEFERRED_RESULT')
    if not result_path:
        raise RuntimeError('Run this script through scripts/editor-py (deferred result required)')
    # Invalidate any earlier passed record before resource setup or a later capture failure.
    write('sources.json' if args.sources_only else 'review.json',
          {'status': 'running', 'config': CONFIG, 'views': {}})
    imported = json.loads((SAVED / 'import.json').read_text())
    if imported['status'] != 'passed' or any(
            imported['inputs'][key]['sha256'] != item['sha256'] for key, item in CONFIG['inputs'].items()):
        raise RuntimeError('Import/axes gate has not passed')
    scene, scope = Scene(), None
    try:
        center, height = source_frame()
        sources = [('proxy', scene.source(asset('proxy'), neutral=True), center)]
        sources.append(('reference', scene.source(asset('reference')), center))
        if not args.sources_only:
            record = json.loads((SAVED / 'fit.json').read_text())
            if record['status'] != 'solved':
                raise RuntimeError('No successful fit exists to capture')
            character = unreal.load_asset(record['character'])
            scope = editing(character)
            api = scope.__enter__()
            actor = api.spawn_meta_human_actor(character, True)
            if not actor:
                raise RuntimeError('Could not spawn the conformed preview actor')
            scene.actors.append(actor)
            faces = [c for c in actor.get_components_by_class(unreal.SkeletalMeshComponent)
                     if c.get_name().lower() == 'face']
            if len(faces) != 1:
                raise RuntimeError('Preview actor has no unique Face component; inspect its components in GUI')
            # Face bounds include neck and shoulders; centre on the facial root bone instead.
            # The MetaHuman face looks down +Y, the imported sources down +X (measured live).
            sources.append(('result', faces[0], faces[0].get_socket_location('FACIAL_C_FacialRoot'), 90.0))
        jobs = [(name, component, origin, view, facing) for name, component, origin, *rest in sources
                for facing in [rest[0] if rest else 0.0] for view in ['front', 'left', 'right']]
        record = {'config': CONFIG, 'views': {},
                  'framing': 'source-scale cameras; result centred on FACIAL_C_FacialRoot, facing +Y'}
        state = {'warm': 60, 'index': 0, 'framed': False, 'handle': None}

        def finish(error=None):
            if state.get('done'):
                return
            state['done'] = True
            unreal.unregister_slate_post_tick_callback(state['handle'])
            try:
                scene.close()
                if scope:
                    scope.__exit__(None, None, None)
            except Exception:  # noqa: BLE001 -- complete the waiting request even if temporary cleanup failed
                error = (error or '') + traceback.format_exc()
            output = error or f'Captured {len(jobs)} views in {SAVED / "captures"}\n'
            write('sources.json' if args.sources_only else 'review.json', dict(record, status='failed' if error else 'passed'))
            # Same atomic deferred protocol used by ue-forest's editor-py wrapper.
            from pathlib import Path
            destination = Path(result_path)
            temporary = destination.with_suffix('.tmp')
            temporary.write_text(json.dumps({'ok': not error, 'output': output}))
            temporary.replace(destination)

        def tick(_delta):
            try:
                if state['warm']:
                    state['warm'] -= 1
                    return
                name, component, origin, view, facing = jobs[state['index']]
                key = f'{name}-{view}'
                if not state['framed']:
                    record['views'][key] = scene.frame(component, origin, height, view, facing)
                    state.update(framed=True, warm=12)
                    return
                record['views'][key]['png'] = scene.save(key)
                state.update(index=state['index'] + 1, framed=False)
                if state['index'] == len(jobs):
                    finish()
            except Exception:  # noqa: BLE001 -- a tick failure must release resources and complete the waiting request
                finish(traceback.format_exc())

        # UE5.8 SceneCapture exposes capture_scene but no Python render-completion
        # delegate (Engine/Classes/Components/SceneCaptureComponent2D.h). Warm up
        # on native Slate ticks; never sleep/block the editor's game thread.
        state['handle'] = unreal.register_slate_post_tick_callback(tick)
    except Exception:
        scene.close()
        if scope:
            scope.__exit__(None, None, None)
        raise
    print('__EDITOR_PY_DEFERRED__')


if __name__ == '__main__':
    main()
