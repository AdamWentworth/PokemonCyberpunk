"""Compare hybrid rain with the preserved art and matched warm native timings."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, compare
from verify_rain_weather import load
from verify_sky_weather_clock import rows, log_text
from verify_sky_weather_performance import summarize


def baseline(root):
    old_config = json.loads((root/'baseline-presets.json').read_text())
    config = json.loads((Path(__file__).resolve().parents[1]/'config/environment/rain_presets.json').read_text())
    for profile in ('light', 'steady', 'heavy'):
        before, after = old_config['presets'][profile], config['presets'][profile]
        for group in ('audio', 'surfaces', 'layers'):
            assert all(after[group].get(k)==v for k,v in before[group].items()), (profile, group, 'unrelated authoring changed')
        assert all(after['visual'][key] == value for key, value in before['visual'].items()
                   if key not in ('impact_radius', 'impact_growth', 'impact_opacity', 'half_width',
                                  'width_variation', 'brightness_min', 'spray_opacity', 'spray_radius', 'spray_height'))
    report = {}
    for view, profile in product(('field', 'battle'), ('light', 'steady', 'heavy', 'dry')):
        label = f'16x9-noon-{REFERENCE_API}-runtime'
        old, old_image = load(root/'baseline-native'/view/profile/label)
        new, new_image = load(root/'matrix'/view/profile/label)
        for field in ('environment', 'exploration', 'battle', 'animation', 'imports'):
            assert old.get(field) == new.get(field), (view, profile, field, 'state changed')
        assert new['weather_audio']['source']=='colosseum-rain-dance/v1'
        assert new['weather_audio']['sample_frames']==old['weather_audio']['sample_frames']
        if profile in ('light','steady','dry'):
            assert new['weather_audio']['profile_gains'][2]==0
        for field in ('drops', 'band_drops'):
            assert old['precipitation'][field] == new['precipitation'][field], (view, profile, field)
        added_queries = new['precipitation']['queries'] - old['precipitation']['queries']
        assert -49 <= added_queries <= 49, (view, profile, 'mist query budget', added_queries)
        assert new['precipitation']['mist_quads'] == 0 if profile in ('light', 'dry') else new['precipitation']['mist_quads'] > 0
        difference = compare(old_image, new_image)
        if profile == 'dry':
            assert difference['mae_8bit'] == 0, (view, profile, difference)
        elif profile == 'light':
            # Small world-space impacts can be occluded or subpixel in the battle view.
            assert new['precipitation']['impact_quads'] > old['precipitation']['impact_quads']
        else:
            assert difference['mae_8bit'] > 0, (view, profile, difference)
        spray = new['precipitation']['spray_quads']
        if profile in ('light', 'dry'):
            assert spray == 0
        else:
            assert spray > 0, (view, profile, 'spray missing')
        report[f'{view}/{profile}'] = {'pixels': difference, 'spray_quads': spray}
    (root/'hybrid-baseline-report.json').write_text(json.dumps(report, indent=2)+'\n')
    print('PASS hybrid art changes with exact dry images and unchanged environment/gameplay/density')


def performance(root):
    report = {'warm_frames': [30, 229], 'surface': [1920, 1080],
              'gpu_budget_ms': 1.5, 'cpu_budget_ms': 2, 'hitch_budget_ms': 50,
              'scope': 'maximum-density heavy rain in field and battle, all three APIs',
              'captures': {}, 'failures': []}
    for view, api in product(('field', 'battle'), APIS):
        label = f'16x9-noon-{api}-runtime'
        states, timing = {}, {}
        for variant, directory in (
                ('before', root/'baseline-native/perf'/view/api),
                ('on', root/'perf/on'/view/api), ('off', root/'perf/off'/view/api)):
            path = directory/label
            state = json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
            assert (state['width'], state['height'], state['api'], state['host']) == (1920, 1080, api, 'runtime')
            assert state['precipitation']['preset'] == 'heavy'
            if variant == 'off':
                assert state['precipitation']['drops'] == state['precipitation']['total_contact_quads'] == 0
            elif variant == 'on':
                assert state['precipitation']['spray_quads'] > 0
            states[variant] = state
            trace = rows(path.with_suffix('.log'))
            stages = rows(path.with_suffix('.log'), '[BattlePerformance] ')
            assert not any(row['stage'] == 'trace-overflow' for row in stages)
            assert not any(s in log_text(path.with_suffix('.log')) for s in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
            timing[variant] = {
                'gpu': summarize([r['gpu_ms'] for r in trace if r['gpu_valid'] and 30 <= r['frame'] < 230]),
                'cpu': summarize([r['ms'] for r in stages if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230])}
        for field in ('environment', 'exploration', 'battle', 'animation', 'imports'):
            assert all(state.get(field) == states['before'].get(field) for state in states.values()), (view, api, field)
        assert states['on']['weather_audio']==states['off']['weather_audio'], (view,api,'audio on/off mismatch')
        assert states['on']['weather_audio']['source']=='colosseum-rain-dance/v1'
        assert states['on']['weather_audio']['profile_gains'][2]>0
        deltas = {}
        for kind in ('gpu', 'cpu'):
            for control in ('before', 'off'):
                delta = timing['on'][kind]['median_ms']-timing[control][kind]['median_ms']
                deltas[f'{kind}_versus_{control}_ms'] = delta
                if delta > report[f'{kind}_budget_ms']:
                    report['failures'].append([view, api, kind, control, delta])
            for variant in timing:
                if timing[variant][kind]['max_ms'] >= report['hitch_budget_ms']:
                    report['failures'].append([view, api, kind, variant, 'hitch', timing[variant][kind]['max_ms']])
        report['captures'][f'{view}/{api}'] = {'timing': timing, 'deltas': deltas}
    report['passed'] = not report['failures']
    (root/'hybrid-performance-report.json').write_text(json.dumps(report, indent=2)+'\n')
    assert report['passed'], report['failures']
    print('PASS heavy hybrid incremental and rain on/off cost, both scenes/all APIs, unchanged timing gates')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--performance', action='store_true')
    args = parser.parse_args()
    (performance if args.performance else baseline)(args.root)
