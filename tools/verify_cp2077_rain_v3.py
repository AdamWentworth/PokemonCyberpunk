"""V3 expected-content and regression checks, reusing the established v2 gates."""
from project_renderers import APIS, REFERENCE_API
import argparse
from itertools import product
import json
from pathlib import Path
import verify_cp2077_rain_v2 as v2
from verify_rain_weather import load
from verify_outskirt_encounter import APIS, HOSTS, compare


def check(state, dry=False):
    rain = state['precipitation']
    assert rain['style'] == 'cp2077-v3' and rain['motion'] == 'recovered-gpu-port'
    assert rain['vertex_shader'] == '8167ca6015874cb3' and rain['pixel_shader'] == 'eb6058c3833bee1f'
    assert rain['wind_lod'] == 3 and rain['near_channel'] == 'red'
    assert rain['splash_pixel_candidate'] == '076d412e7f77cf9b'
    assert rain['splash_birth_rate'] == 600 and rain['splash_cap'] == 120 and rain['splash_animation_speed'] == 0
    assert rain['covered_vertices'] is None and rain['queries'] <= 2168
    assert rain['mist_quads'] == rain['spray_quads'] == rain['glow_quads'] == 0
    if 'environment' in state:
        assert abs(rain['clock'] - state['environment']['precipitation_seconds']) < 1e-8
    else:
        assert dry and rain['intensity'] == rain['clock'] == 0
    if dry:
        assert rain['drops'] == rain['far_triangles'] == rain['impacts'] == 0
    else:
        assert rain['drops'] == 21845 and rain['far_triangles'] == 15000
        assert 0 < rain['impacts'] <= 120


v2.check = check


def core(root):
    report = v2.core(root)
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        state, image = load(root / 'core/v2' / label)
        previous, baseline = load(root.parent / 'cp2077-v2/comparison' / label)
        assert state['precipitation'] == previous['precipitation'], (label, 'CPU reference state changed')
        assert image == baseline, (label, 'CPU reference pixels changed', compare(baseline, image))
        report['regression']['v2/' + label] = 'exact CPU reference pixels and state'
    return report


def performance(root):
    return v2.performance(root, 'cp2077-v3')


def comparison(root):
    report = v2.parity(root / 'comparison')
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        state, image = load(root / 'comparison' / label)
        for mode in ('current', 'v1', 'v2'):
            previous, baseline = load(root / 'core' / mode / label)
            for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
                assert state.get(key) == previous.get(key), (label, mode, 'comparison context mismatch', key)
            report[label][mode] = compare(baseline, image)
    (root / 'comparison.html').write_text('''<!doctype html><html lang="en"><meta charset="utf-8">
<title>Rain comparison: R7 / CP2077 v1 / v2 / v3</title>
<style>body{margin:24px;background:#121821;color:#e5edf8;font:16px system-ui}h1{font-size:24px}select{font:inherit;padding:6px;background:#263344;color:inherit;border:1px solid #6b8299;border-radius:4px}main{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px}img{width:100%;border-radius:6px}figcaption{margin:12px 0}figure{margin:20px 0}p{max-width:1000px;line-height:1.5}.note{color:#a8bacf}@media(max-width:900px){main{grid-template-columns:1fr}}</style>
<h1>Rain comparison</h1><p>Same camera, noon, heavy overcast, frame 120 and 45 seconds of wetness.
V3 moves the recovered rain equations to the GPU and adds the source splash material subset.
Retail visual parity remains unmeasured.</p>
<label>Renderer <select id="api"><option>vulkan</option><option>d3d12</option></select></label>
<label>Host <select id="host"><option>runtime</option><option>editor</option></select></label>
<main><figure><figcaption>Current / R7</figcaption><a id="a0"><img id="i0" alt="R7 rain"></a></figure>
<figure><figcaption>CP2077 v1 reconstruction</figcaption><a id="a1"><img id="i1" alt="V1 rain"></a></figure>
<figure><figcaption>CP2077 v2 CPU reference</figcaption><a id="a2"><img id="i2" alt="V2 rain"></a></figure>
<figure><figcaption>CP2077 v3 GPU motion and source splashes</figcaption><a id="a3"><img id="i3" alt="V3 rain"></a></figure></main>
<p class="note">Input binding, emitter placement, lighting and final composition still use documented Phlosion adapters.
Splashes retain the recovered small size and short lifetime. Click an image for full resolution.</p>
<script>function update(){const file=`16x9-noon-${document.querySelector('#api').value}-${document.querySelector('#host').value}.png`;['core/current','core/v1','core/v2','comparison'].forEach((path,i)=>{const url=`${path}/${file}`;document.querySelector(`#i${i}`).src=url;document.querySelector(`#a${i}`).href=url;});}document.querySelectorAll('select').forEach(e=>e.addEventListener('change',update));update();</script></html>''', encoding='utf-8')
    return report


def splash(root):
    report = {}
    for api in APIS:
        label = f'16x9-noon-{api}-runtime'
        state, image = load(root / 'splash/enabled' / label)
        disabled, baseline = load(root / 'splash/disabled' / label)
        check(state)
        assert disabled['precipitation']['impacts'] == 0
        for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
            assert state.get(key) == disabled.get(key), (label, key)
        difference = compare(baseline, image)
        assert image != baseline, (label, 'source splashes have no visible pixels')
        report[label] = difference
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--stage', choices=('core', 'motion', 'interior', 'performance', 'comparison', 'splash'), required=True)
    args = parser.parse_args()
    function = {'core': core, 'motion': v2.motion, 'interior': v2.interior, 'performance': performance,
                'comparison': comparison, 'splash': splash}[args.stage]
    result = function(args.root)
    (args.root / (args.stage + '-verification.json')).write_text(json.dumps(result, indent=2) + '\n')
    if args.stage == 'performance' and result['failures']:
        raise SystemExit('FAIL performance gates: ' + '; '.join(result['failures']))
    print('PASS v3 ' + args.stage)
