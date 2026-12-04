"""Native expected-content, traversal, resources and image parity for station layout."""
from project_renderers import APIS, REFERENCE_API
import json
import sys
from pathlib import Path
from verify_outskirt_encounter import compare, pixels
from verify_sky_weather_clock import log_text, rows

root = Path(sys.argv[1])
project = Path(__file__).resolve().parents[1]
layout = json.loads((project / 'config/scenes/outskirt_station_layout.json').read_text())
if not layout.get('marker_posts'):
    layout.pop('marker_posts', None)
boundary_ids = ['arena', 'field', *(entry['id'] for entry in layout['boundary'])]
marker_ids = [entry['id'] for entry in layout.get('marker_posts', [])]
prop_ids = [entry['id'] for entry in layout.get('placed_props', [])]
source_links = {
    'outskirt/fuel-canopy': 'station/fuel-canopy',
    **{f'outskirt/fuel-pump-{index}': 'station/fuel-pump' for index in range(1, 5)},
    **{f'outskirt/pump-island-{index}': 'station/pump-island' for index in range(1, 3)},
}
exterior_ids = json.loads((project / 'tests/editor/outskirt_exterior_ids.json').read_text())
source_links.update((f'outskirt/{name}', f'station/{name}') for name in exterior_ids)
expected = {(api, host) for api in APIS for host in ('runtime', 'editor')}
reports = []
plans = []
for api in APIS:
    directory = root / f'plan-{api}'
    metrics = json.loads((directory / 'metrics.json').read_text())
    handles = metrics['project']['editor_contents']['layout_objects']
    assert [handle['id'] for handle in handles] == boundary_ids + marker_ids + prop_ids + list(source_links), api
    if metrics['capture'].get('host') == 'qt':
        assert {handle['id']: handle.get('prefab_asset_id') for handle in handles if handle['id'] in source_links} == source_links, api
    assert all(handle['viewport_mask'] == 1 for handle in handles), api
    assert all(handle['viewport_visible'] for handle in handles[:len(boundary_ids)]), api
    # Check rendered guides, not just handles: depth occlusion can hide the former.
    w, h = metrics['capture']['width'], metrics['capture']['height']
    region = ([0, 0, w, h] if metrics['capture'].get('host') == 'qt'
              else [int(w*.21), int(h*.15), int(w*.58), int(h*.58)])
    picture = pixels(directory / 'editor.png', region)
    rgb = list(zip(picture[0::3], picture[1::3], picture[2::3]))
    pink = sum(r > g*1.18 and b > g*1.18 and min(r,b) > 150 for r,g,b in rgb)
    cyan = sum(g > r*1.3 and b > r*1.3 and min(g,b) > 160 for r,g,b in rgb)
    gold = sum(r > 220 and 170 < g < 240 and b < 160 for r,g,b in rgb)
    assert pink > 100 and cyan > 15 and gold > 200, (api, 'layout guides missing', pink, cyan, gold)
    plans.append(dict(api=api, arena_guide_pixels=pink, field_guide_pixels=cyan, boundary_guide_pixels=gold))

cast = json.loads((project / 'config/scenes/outskirt_battle_preview.json').read_text())['actors']
for group in ('field', 'battle', 'exit', 'east'):
    reference = None
    observed = set()
    for path in sorted((root / group).glob('16x9-noon-*-*.json'), key=lambda p: (f'{REFERENCE_API}-runtime' not in p.stem, p.name)):
        state = json.loads(path.read_text(encoding='utf-8-sig'))
        observed.add((state['api'], state['host']))
        field = state['exploration']
        actual = field['layout']
        assert actual.keys() == layout.keys() and actual['schema'] == layout['schema'], path
        for key in ('arena_center', 'field_center'):
            assert len(actual[key]) == 2 and max(abs(a-b) for a,b in zip(actual[key],layout[key])) < 1e-5, (path,key)
        for key in ('boundary', 'marker_posts'):
            found_points, wanted_points = actual.get(key, []), layout.get(key, [])
            assert len(found_points) == len(wanted_points), (path, key)
            for found, wanted in zip(found_points, wanted_points):
                assert found['id'] == wanted['id'] and len(found['position']) == 2, path
                assert max(abs(a-b) for a,b in zip(found['position'],wanted['position'])) < 1e-5, (path,found['id'])
        assert len(field['world_map']['exit_edges']) == len(layout['boundary'])
        assert state['mode'] == ('battle' if group == 'battle' else 'overworld'), path
        if group == 'battle':
            assert not field['world_map']['active'] and field['world_map']['visits'] == 0, path
            for actor, source in zip(state['battle']['actors'], cast):
                desired = [source['position'][0] + layout['arena_center'][0], source['position'][1],
                           source['position'][2] + layout['arena_center'][1]]
                assert max(abs(a-b) for a,b in zip(actor['position'], desired)) < 1e-5, (path, actor['slot'])
        if group == 'field':
            assert abs(field['player'][0] - (layout['field_center'][0]+1)) < .01, path
            assert abs(field['player'][2] - layout['field_center'][1]) < .01, path
        if group in ('exit', 'east'):
            assert field['world_map']['phase'] == 'map' and field['world_map']['visits'] == 1, (path, field['world_map'])
            assert field['world_map']['crossed_edge'] == (3 if group == 'exit' else 1), path
        if group == 'exit':
            a, b = (layout['boundary'][i]['position'] for i in (3,4))
            x, z = field['world_map']['crossing']
            expected_z = a[1] + (b[1]-a[1]) * (x-a[0]) / (b[0]-a[0])
            assert abs(z-expected_z) < .01, (path, 'south crossing differs from the authored road boundary')
        trace = rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures'] == 0 for r in trace), path
        assert not any(text in log_text(path.with_suffix('.log')) for text in ('VUID-', 'Validation Error', 'DEVICE_REMOVED')), path
        view = state['battle'] if group == 'battle' else field
        picture = pixels(path.with_suffix('.png'), view['viewport'])
        if reference is None:
            reference = picture
        difference = compare(reference, picture)
        assert difference['mae_8bit'] < 3.5 and difference['changed_over_8_ratio'] < .07, (path, difference)
        reports.append(dict(capture=str(path.relative_to(root)), parity=difference))
    assert observed == expected, (group, expected-observed)

(root / 'verification.json').write_text(json.dumps(dict(status='pass', layout=layout, captures=reports,
    editor_plans=plans), indent=2) + '\n')
print(f'PASS {len(reports)} field/battle/traversal captures and {len(plans)} editor plans')
