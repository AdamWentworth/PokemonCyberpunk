"""Expected-content checks for the playable Blender blockout capture matrix."""
from project_renderers import APIS, REFERENCE_API
import json
from pathlib import Path
import sys
from verify_outskirt_encounter import compare, pixels
from verify_sky_weather_clock import log_text, rows

root, manifest_path = map(Path, sys.argv[1:3])
manifest = json.loads(manifest_path.read_text(encoding='utf-8-sig'))
results = []
comparisons = {}
for group in ('day-field', 'night-field', 'rain-field', 'day-battle', 'night-battle', 'rain-battle'):
    captures = sorted((root/group).glob('*-*-*.json'))
    assert captures, f'No captures in {group}'
    reference = None
    for path in sorted(captures, key=lambda p: (f'{REFERENCE_API}-runtime' not in p.stem,p.name)):
        state = json.loads(path.read_text(encoding='utf-8-sig'))
        assert state['schema'] == 'phlosion-outskirt-encounter-v1', path
        assert state['mode'] == ('battle' if group.endswith('battle') else 'overworld'), path
        assert state['imports'][0]['identity'] == manifest['geometry_identity'], path
        assert state['imports'][0]['primitives'] == manifest['mesh_count'], path
        assert state['precipitation']['environment_profile'] == 'outskirt-blockout-v01', path
        assert state['surfaces']['shelters'] == 2 and state['surfaces']['puddles'] == 6, path
        assert state['surfaces']['rejected_puddles'] == 0, path
        lights = state['environment']['point_lights']
        assert len(lights) == 8 and all(len(v)==4 for v in lights), path
        assert sum(abs(channel) for vector in lights for channel in vector) > 30, path
        assert not state['exploration']['camera']['obstructed'], path
        if group.startswith('rain'):
            assert state['environment']['rain_intensity'] > .9, path
            assert state['surfaces']['visible_amount'] > .1, path
        png = path.with_suffix('.png')
        assert png.stat().st_size > 5000, png
        view = state['battle'] if state['mode']=='battle' else state['exploration']
        image = pixels(png,view['viewport'])
        if reference is None: reference=image
        difference=compare(reference,image)
        assert difference['mae_8bit']<3.5 and difference['changed_over_8_ratio']<.07, (path,difference)
        comparisons[str(path.relative_to(root))]=difference
        trace=rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures']==0 for r in trace), path
        assert not any(error in log_text(path.with_suffix('.log')) for error in ('VUID-','Validation Error','DEVICE_REMOVED')), path
        results.append({'capture': str(path.relative_to(root)), 'api': state['api'], 'host': state['host'],
                        'geometry': state['imports'][0]['identity'], 'rain': state['environment']['rain_intensity']})
(root/'content-verification.json').write_text(json.dumps({'status':'pass','captures':results,'parity':comparisons}, indent=2)+'\n')
print(f'PASS blockout content: {len(results)} captures, shared geometry, surfaces, lights, weather, unobstructed field cameras')
