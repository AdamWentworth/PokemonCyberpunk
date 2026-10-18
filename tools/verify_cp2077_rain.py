"""Verify the experimental source-derived mode independently of R7's geometry."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from itertools import product
from pathlib import Path
from verify_rain_weather import load
from verify_outskirt_encounter import APIS, HOSTS, compare
from verify_sky_weather_clock import rows, log_text, verify as verify_resources
from verify_sky_weather_performance import summarize


def check(state, dry=False):
    rain = state['precipitation']
    assert rain['style'] == 'cp2077'
    assert rain['source_near_triangles'] == 21845 and rain['source_far_triangles'] == 15000
    assert 0 <= rain['drops'] <= 21845 and 0 <= rain['far_triangles'] <= 15000
    assert 0 <= rain['impacts'] <= 120 and rain['queries'] <= 2500
    assert rain['mist_quads'] == rain['spray_quads'] == rain['glow_quads'] == 0, 'R7 layers leaked into candidate'
    assert rain['streak_atlas'] == 'cp2077-source-drop-and-cylinder'
    assert abs(rain['clock']-state['environment']['precipitation_seconds']) < 1e-8
    if dry:
        assert rain['drops'] == rain['far_triangles'] == rain['impacts'] == rain['queries'] == 0
    else:
        assert rain['drops'] > 100 and rain['far_triangles'] > 100


def core(root):
    report = {'captures': 48, 'views': {}, 'baseline': {}}
    for view in ('field', 'battle', 'dry', 'blockout-night'):
        verify_resources(root/'cp2077'/view)
        hour = 'night' if view == 'blockout-night' else 'noon'
        reference = None
        for api, host in product(APIS, HOSTS):
            label = f'16x9-{hour}-{api}-{host}'
            current, before = load(root/'current'/view/label)
            source, after = load(root/'cp2077'/view/label)
            check(source, view == 'dry')
            if view == 'field':
                assert source['precipitation']['impacts'] > 0, (label, 'missing source splash population')
            for key in ('environment', 'exploration', 'battle', 'animation', 'imports', 'weather_audio'):
                assert current.get(key) == source.get(key), (view, label, 'comparison context changed', key)
            difference = compare(before, after)
            if view == 'dry':
                assert difference['mae_8bit'] == 0, (label, 'dry candidate changed scene', difference)
            else:
                assert difference['mae_8bit'] > .005, (label, 'candidate has no visible effect')
            if reference is None:
                reference = after
            parity = compare(reference, after)
            assert parity['mae_8bit'] < 3.5 and parity['changed_over_8_ratio'] < .07, (view, label, parity)
            report['views'][f'{view}/{api}/{host}'] = {'difference': difference, 'api_host_parity': parity,
                'drops': source['precipitation']['drops'], 'impacts': source['precipitation']['impacts']}
            if view == 'field':
                old, old_image = load(root.parent/'baseline'/label)
                assert before == old_image, (label, 'default pixels regressed')
                assert current['precipitation'] == old['precipitation'], (label, 'default rain state regressed')
                report['baseline'][label] = 'exact pixels and precipitation state'
    (root/'verification.json').write_text(json.dumps(report, indent=2)+'\n')
    gallery(root)
    print('PASS 48 native source/current comparisons, all APIs/hosts, exact dry and six pre-change default images')


def motion(root):
    report = {}
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        a, first = load(root/'motion/frame-126'/label)
        b, second = load(root/'motion/frame-140'/label)
        c, resumed = load(root/'motion/frame-180'/label)
        for state in (a, b, c):
            check(state)
        assert a['precipitation'] == b['precipitation'] and a['environment'] == b['environment']
        assert first == second, (label, 'paused pixels changed')
        assert c['precipitation']['clock'] > b['precipitation']['clock'] and second != resumed
        report[label] = {'paused_pixels_identical': True, 'resumed': compare(second, resumed)}
    (root/'motion-verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print('PASS 18 native moving-camera, pause and resume captures')


def performance(root):
    report = {'scope': '1920x1080 field runtime only, sequential matched current/CP2077, whole-frame cost',
              'limits': {'gpu_delta_ms': 1.5, 'cpu_delta_ms': 2, 'hitch_ms': 50}, 'apis': {}, 'failures': []}
    for api in APIS:
        result = {}
        states = []
        for style in ('current', 'cp2077'):
            path = root/'performance'/api/style/f'16x9-noon-{api}-runtime'
            state = json.loads(path.with_suffix('.json').read_text())
            assert (state['width'], state['height']) == (1920, 1080)
            assert state['api'] == api and state['host'] == 'runtime'
            states.append(state)
            if style == 'cp2077':
                check(state)
            text = log_text(path.with_suffix('.log'))
            assert not any(e in text for e in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
            result[style] = {
                'gpu': summarize([r['gpu_ms'] for r in rows(path.with_suffix('.log')) if r['gpu_valid'] and 30 <= r['frame'] < 230]),
                'cpu': summarize([r['ms'] for r in rows(path.with_suffix('.log'), '[BattlePerformance] ')
                                  if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230])}
            assert not any(r['stage'] == 'trace-overflow' for r in rows(path.with_suffix('.log'), '[BattlePerformance] '))
        for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
            assert states[0].get(key) == states[1].get(key), (api, 'performance context changed', key)
        result['delta'] = {kind: result['cp2077'][kind]['median_ms']-result['current'][kind]['median_ms'] for kind in ('gpu', 'cpu')}
        for kind in ('gpu', 'cpu'):
            if result['delta'][kind] > report['limits'][kind+'_delta_ms']:
                report['failures'].append([api, kind, 'increment', result['delta'][kind]])
            if result['cp2077'][kind]['max_ms'] >= 50:
                report['failures'].append([api, kind, 'hitch', result['cp2077'][kind]['max_ms']])
        report['apis'][api] = result
    report['passed'] = not report['failures']
    (root/'performance.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report, indent=2))
    assert report['passed'], 'Experimental candidate has open cost qualification; see performance.json'


def interior(root):
    report = {}
    for api, host in product(APIS, HOSTS):
        label = f'16x9-resolving-{api}-{host}'
        inside, _ = load(root/'interior/entry'/label)
        outside, _ = load(root/'interior/returned'/label)
        assert inside['exploration']['interior']['inside'] and not outside['exploration']['interior']['inside']
        rain = inside['precipitation']
        assert rain['style'] == 'cp2077' and rain['drops'] == rain['far_triangles'] == rain['impacts'] == rain['queries'] == 0
        assert not inside.get('environment', {}).get('enabled', False)
        check(outside)
        report[label] = {'interior_rain_disabled': True, 'outside_rain_resumed': True,
                         'outside_clock': outside['precipitation']['clock']}
    (root/'interior-verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print('PASS 12 native interior entry/return captures with disabled/resumed precipitation')


def gallery(root):
    # Images remain untouched; this local review page selects matched native captures.
    (root/'compare.html').write_text('''<!doctype html><meta charset="utf-8"><title>Rain comparison</title>
<style>body{background:#11151b;color:#e1e6ef;font:16px system-ui;margin:32px}select{padding:8px;margin:8px}main{display:grid;grid-template-columns:1fr 1fr;gap:16px}img{width:100%}p{max-width:1000px;color:#aebace}small{color:#aebace}h2{font-size:18px}</style>
<h1>Rain comparison</h1><p>Current R7 / Rain Dance and the experimental CP2077 reconstruction in matched Phlosion scenes.
Original textures and mesh inputs are recovered; REDengine material math is approximated. Sky, wet surfaces and lighting are shared.
This is not a verified retail-game parity comparison. Audio is not included.</p>
<label>Scene <select id="scene"><option value="blockout-night">Blockout at night</option><option value="field">Outskirt field</option><option value="battle">Battle</option><option value="dry">Dry control</option></select></label>
<label>Renderer <select id="api"><option>vulkan</option><option>d3d12</option></select></label>
<label>Host <select id="host"><option>runtime</option><option>editor</option></select></label>
<main><section><h2>Current / Rain Dance</h2><img id="current"></section><section><h2>CP2077 reconstruction</h2><img id="source"></section></main>
<p>Inspect depth layering, the fine streaks, small splashes, roof masking and behavior near lights. Motion/pause and cost evidence are separate JSON reports beside this page.</p>
<script>const update=()=>{const s=document.querySelector('#scene').value,a=document.querySelector('#api').value,h=document.querySelector('#host').value;
const file=`16x9-${s==='blockout-night'?'night':'noon'}-${a}-${h}.png`;
document.querySelector('#current').src=`current/${s}/${file}`;document.querySelector('#source').src=`cp2077/${s}/${file}`;};
document.querySelectorAll('select').forEach(x=>x.addEventListener('change',update));update();</script>''', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--stage', choices=('core', 'motion', 'performance', 'interior'), default='core')
    args = parser.parse_args()
    {'core': core, 'motion': motion, 'performance': performance, 'interior': interior}[args.stage](args.root)
