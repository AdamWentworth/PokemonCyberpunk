"""Native expected-content checks for the recovered-equation comparison mode."""
from project_renderers import APIS, REFERENCE_API
import argparse
from itertools import product
import json
from pathlib import Path
from verify_rain_weather import load
from verify_outskirt_encounter import APIS, HOSTS, compare
from verify_sky_weather_clock import rows, log_text, verify as resources
from verify_sky_weather_performance import summarize


def check(state, dry=False):
    rain = state['precipitation']
    assert rain['style'] == 'cp2077-v2'
    assert rain['vertex_shader'] == '8167ca6015874cb3' and rain['pixel_shader'] == 'eb6058c3833bee1f'
    assert rain['near_channel'] == 'red' and rain['far_scroll_rates'] == [1.5, 2.1, 2.7]
    assert rain['scene_depth'] == 'opaque-scene-gpu-snapshot' and rain['wind_lod'] == 3
    assert rain['impacts'] == rain['mist_quads'] == rain['spray_quads'] == rain['glow_quads'] == 0
    assert rain['queries'] <= 2048
    if 'environment' in state:
        assert abs(rain['clock'] - state['environment']['precipitation_seconds']) < 1.e-8
    else:
        assert dry and rain['intensity'] == 0 and rain['clock'] == 0
    if dry:
        assert rain['drops'] == rain['far_triangles'] == 0
    else:
        assert rain['drops'] == 21845 and rain['far_triangles'] == 15000
        assert rain['covered_vertices'] > 0


def parity(directory, hour='noon', dry=False):
    resources(directory)
    reference = load(directory / f'16x9-{hour}-{REFERENCE_API}-runtime')[1]
    result = {}
    for api, host in product(APIS, HOSTS):
        label = f'16x9-{hour}-{api}-{host}'
        state, image = load(directory / label)
        check(state, dry)
        metric = compare(reference, image)
        assert metric['mae_8bit'] < 3.5 and metric['changed_over_8_ratio'] < .07, (label, metric)
        if host == 'editor':
            runtime = load(directory / f'16x9-{hour}-{api}-runtime')[1]
            assert runtime == image, (directory, api, 'host pixels differ')
        result[label] = metric
    return result


def core(root):
    report = {}
    for view in ('wet', 'norain', 'dry', 'battle', 'night'):
        report[view] = parity(root / 'core' / view, 'night' if view == 'night' else 'noon', view in ('dry', 'norain'))
    old = Path(__file__).resolve().parents[1] / 'artifacts/agent-work/cp2077-rain/comparison'
    report['visible_effect'] = {}
    report['regression'] = {}
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        wet, wet_image = load(root / 'core/wet' / label)
        no, no_image = load(root / 'core/norain' / label)
        for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
            assert wet.get(key) == no.get(key), (label, key)
        effect = compare(wet_image, no_image)
        assert effect['mae_8bit'] > .01 and effect['changed_over_8_ratio'] > .0001, (label, 'invisible rain', effect)
        report['visible_effect'][label] = effect
        assert load(root / 'core/dry' / label)[1] == load(old / 'current/dry' / label)[1], (label, 'dry pixels changed')
        for style, previous in (('current', 'current'), ('v1', 'cp2077')):
            current, image = load(root / 'core' / style / label)
            baseline, before = load(old / previous / 'field' / label)
            assert image == before, (style, label, 'preserved-mode pixels changed', compare(before, image))
            assert current['precipitation'] == baseline['precipitation'], (style, label, 'preserved-mode state changed')
            report['regression'][f'{style}/{label}'] = 'exact pixels and precipitation state'
    return report


def motion(root):
    report = {}
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        captures = [load(root / f'motion/frame-{frame}' / label) for frame in (126, 140, 180)]
        for state, _ in captures:
            check(state)
        (first, a), (second, b), (third, c) = captures
        assert first['precipitation'] == second['precipitation'] and a == b, (label, 'paused rain moved')
        assert third['precipitation']['clock'] > second['precipitation']['clock'] and b != c, (label, 'rain did not resume')
        report[label] = {'pause': 'exact pixels and state', 'resumed': compare(b, c)}
    return report


def interior(root):
    report = {}
    previous = Path(__file__).resolve().parents[1] / 'artifacts/agent-work/cp2077-rain/comparison/interior/entry'
    for api, host in product(APIS, HOSTS):
        label = f'16x9-resolving-{api}-{host}'
        inside, image = load(root / 'interior/entry' / label)
        outside, _ = load(root / 'interior/returned' / label)
        assert inside['exploration']['interior']['inside'] and not outside['exploration']['interior']['inside']
        check(inside, True)
        check(outside)
        before = load(previous / label)[1]
        assert image == before, (label, 'interior pixels regressed', compare(before, image))
        report[label] = 'exact prior interior pixels; disabled indoors; recovered rain resumes on return'
    return report


def performance(root, candidate='cp2077-v2'):
    report = {'method': '1920x1080 matched whole-frame medians; 200 warm frames; sequential captures',
              'limits': {'gpu_delta_ms': 1.5, 'cpu_delta_ms': 2, 'hitch_ms': 50}, 'apis': {}, 'failures': []}
    for api in APIS:
        result = {}
        states = []
        for style in ('current', candidate):
            path = root / 'performance' / api / style / f'16x9-noon-{api}-runtime.log'
            state = json.loads(path.with_suffix('.json').read_text())
            assert (state['width'], state['height']) == (1920, 1080)
            assert state['api'] == api and state['host'] == 'runtime'
            assert state['precipitation'].get('style', 'current') == style
            states.append(state)
            if style == candidate: check(state)
            assert not any(s in log_text(path) for s in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
            result[style] = {
                'gpu': summarize([r['gpu_ms'] for r in rows(path) if r['gpu_valid'] and 30 <= r['frame'] < 230]),
                'cpu': summarize([r['ms'] for r in rows(path, '[BattlePerformance] ') if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230])}
        for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
            assert states[0].get(key) == states[1].get(key), (api, 'performance context mismatch', key)
        result['delta'] = {kind: result[candidate][kind]['median_ms']-result['current'][kind]['median_ms'] for kind in ('gpu', 'cpu')}
        for kind in ('gpu', 'cpu'):
            if result['delta'][kind] > report['limits'][kind+'_delta_ms']:
                report['failures'].append(f'{api} {kind} delta {result["delta"][kind]:.3f}ms')
            if result[candidate][kind]['max_ms'] > 50:
                report['failures'].append(f'{api} {kind} hitch exceeds 50ms')
        report['apis'][api] = result
    report['passed'] = not report['failures']
    return report


def comparison(root):
    report = parity(root / 'comparison')
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        candidate = load(root / 'comparison' / label)[0]
        before = root / 'comparison-before-optimization' / label
        if before.with_suffix('.json').exists():
            old_state, old_image = load(before)
            state, image = load(root / 'comparison' / label)
            assert old_image == image, (label, 'CPU optimization changed pixels', compare(old_image, image))
            assert old_state['precipitation'] == state['precipitation'], (label, 'CPU optimization changed rain state')
            report[label]['cpu_optimization'] = 'exact prior pixels and precipitation state'
        for mode in ('current', 'v1'):
            reference = load(root / 'core' / mode / label)[0]
            for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
                assert candidate.get(key) == reference.get(key), (label, mode, 'comparison context mismatch', key)
    (root / 'comparison.html').write_text('''<!doctype html><html lang="en"><meta charset="utf-8">
<title>Rain comparison: R7 / CP2077 v1 / CP2077 v2</title>
<style>body{margin:24px;background:#121821;color:#e5edf8;font:16px system-ui}h1{font-size:24px}select{font:inherit;padding:6px;background:#263344;color:inherit;border:1px solid #6b8299;border-radius:4px}main{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:16px}img{width:100%;border-radius:6px}figcaption{margin:12px 0}figure{margin:20px 0}p{max-width:1000px;line-height:1.5}.note{color:#a8bacf}@media(max-width:1100px){main{grid-template-columns:1fr}}</style>
<h1>Rain comparison</h1><p>Same camera, noon, heavy overcast, frame 120 and 45 seconds of wetness.
V2 uses recovered shader equations with Phlosion input adapters. Retail visual parity is unmeasured.</p>
<label>Renderer <select id="api"><option>vulkan</option><option>d3d12</option></select></label>
<label>Host <select id="host"><option>runtime</option><option>editor</option></select></label>
<main><figure><figcaption>Current / R7</figcaption><a id="a0"><img id="i0" alt="R7 rain"></a></figure>
<figure><figcaption>CP2077 v1 reconstruction</figcaption><a id="a1"><img id="i1" alt="V1 rain"></a></figure>
<figure><figcaption>CP2077 v2 recovered equations</figcaption><a id="a2"><img id="i2" alt="V2 rain"></a></figure></main>
<p class="note">V2 isolates falling rain. Ground splashes await their own source-material port. Click an image to inspect its full resolution.</p>
<script>function update(){const file=`16x9-noon-${document.querySelector('#api').value}-${document.querySelector('#host').value}.png`;['core/current','core/v1','comparison'].forEach((path,i)=>{const url=`${path}/${file}`;document.querySelector(`#i${i}`).src=url;document.querySelector(`#a${i}`).href=url;});}document.querySelectorAll('select').forEach(e=>e.addEventListener('change',update));update();</script></html>''', encoding='utf-8')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--stage', choices=('core', 'motion', 'interior', 'performance', 'comparison'), default='core')
    args = parser.parse_args()
    report = globals()[args.stage](args.root)
    (args.root / (args.stage+'-verification.json')).write_text(json.dumps(report, indent=2)+'\n')
    if args.stage == 'performance' and not report['passed']:
        raise SystemExit('OPEN performance qualification: ' + '; '.join(report['failures']))
    print('PASS CP2077 v2', args.stage)
