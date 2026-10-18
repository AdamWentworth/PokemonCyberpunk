"""V4 uses the existing v3 visual/performance gates with retail binding checks."""
from project_renderers import APIS, REFERENCE_API
import argparse
import copy
from itertools import product
import json
from pathlib import Path
import verify_cp2077_rain_v3 as v3
from verify_outskirt_encounter import APIS, HOSTS, compare
from verify_rain_weather import load


def check(state, dry=False):
    rain = state['precipitation']
    assert rain['style'] == 'cp2077-v4' and rain['vertex_shader'] == '24280be8fba9521e'
    assert rain['near_channel'] == 'group-hash RGB'
    assert rain['anchor_adapter'] == 'authored t77 float3 indexed by captured DESTRGROUPS.y'
    assert rain['mask_sampler']['filter'] == 'MIN_MAG_MIP_LINEAR'
    assert rain['mask_sampler']['anisotropy'] == 1 and rain['mask_sampler']['lod_bias'] == -2.0625
    # Both recorded v4 transport descriptions have independent GPU coverage.
    # Keep earlier timing snapshots readable after the metadata correction.
    assert rain['q_interpolation_adapter'] in (
        'rounded integer group transport; per-primitive constant binary32 q in pixel shader',
        'rounded integer halves of vertex q; per-primitive binary32 value in pixel shader')
    # Delegate unchanged clocks/counts/splash contracts to the established v3 checks.
    previous = copy.deepcopy(state)
    previous['precipitation'].update(style='cp2077-v3', vertex_shader='8167ca6015874cb3', near_channel='red')
    v3.check(previous, dry)


v3.v2.check = check


def core(root):
    report = v3.core(root)
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        state, image = load(root / 'core/v3' / label)
        before, baseline = load(root.parent / 'cp2077-v3/comparison' / label)
        assert image == baseline, (label, 'v3 pixels changed', compare(baseline, image))
        assert state['precipitation'] == before['precipitation'], (label, 'v3 state changed')
        report['regression']['v3/' + label] = 'exact v3 pixels and state'
    return report


def comparison(root):
    report = v3.v2.parity(root / 'comparison')
    for api, host in product(APIS, HOSTS):
        label = f'16x9-noon-{api}-{host}'
        state, image = load(root / 'comparison' / label)
        for style in ('current', 'v1', 'v2', 'v3'):
            previous, baseline = load(root / 'core' / style / label)
            for key in ('environment', 'exploration', 'animation', 'imports', 'weather_audio'):
                assert state.get(key) == previous.get(key), (label, style, key)
            report[label][style] = compare(baseline, image)
        assert image != load(root / 'core/v3' / label)[1], (label, 'v4 correction invisible')
    performance_note = ''
    performance_path = root / 'performance-verification.json'
    if performance_path.exists():
        performance = json.loads(performance_path.read_text())
        costs = '; '.join(f'{api}: {data["delta"]["gpu"]:+.2f} ms GPU'
                          for api, data in performance['apis'].items())
        status = 'met' if performance['passed'] else 'not met; keep this version experimental'
        performance_note = f'<p>Performance budget {status}. Measured change from current rain: {costs}. <a href="performance-verification.json">Timing report</a>.</p>'
    (root / 'comparison.html').write_text('''<!doctype html><html lang="en"><meta charset="utf-8">
<title>Rain: current, v3 and v4</title>
<style>body{background:#121821;color:#e5edf8;font:16px system-ui;margin:24px}main{display:grid;grid-template-columns:repeat(3,1fr);gap:16px}img{width:100%}figure{margin:0}select{font:inherit;margin:16px}p{max-width:1100px}</style>
<h1>Rain comparison</h1><p>Matched camera, heavy overcast, noon, frame 120 and 45 seconds of wetness.
V4 uses the captured mesh, authored anchors, group variation and mask sampling. Retail visual parity remains unmeasured.
Lighting, wind integration, shelter, instance count, dynamic mip bias and splash placement still use Phlosion adapters.</p>
__PERFORMANCE_NOTE__
<label>API<select id="api"><option>vulkan</option><option>d3d12</option></select></label>
<label>Host<select id="host"><option>runtime</option><option>editor</option></select></label>
<main><figure><figcaption>Current / R7</figcaption><a id="a0"><img id="i0" alt="Current rain"></a></figure>
<figure><figcaption>V3 — centroid anchors</figcaption><a id="a1"><img id="i1" alt="V3 rain"></a></figure>
<figure><figcaption>V4 — authored anchors and group variation</figcaption><a id="a2"><img id="i2" alt="V4 rain"></a></figure></main>
<script>function update(){const f=`16x9-noon-${document.querySelector('#api').value}-${document.querySelector('#host').value}.png`;['core/current','core/v3','comparison'].forEach((p,i)=>{const u=`${p}/${f}`;document.querySelector(`#i${i}`).src=u;document.querySelector(`#a${i}`).href=u;});}document.querySelectorAll('select').forEach(e=>e.addEventListener('change',update));update();</script></html>'''.replace('__PERFORMANCE_NOTE__', performance_note), encoding='utf-8')
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--stage', choices=('core', 'motion', 'interior', 'performance', 'comparison'), required=True)
    args = parser.parse_args()
    checks = {'core': core, 'motion': v3.v2.motion, 'interior': v3.v2.interior,
              'performance': lambda root: v3.v2.performance(root, 'cp2077-v4'), 'comparison': comparison}
    result = checks[args.stage](args.root)
    (args.root / (args.stage + '-verification.json')).write_text(json.dumps(result, indent=2) + '\n')
    if args.stage == 'performance' and result['failures']:
        raise SystemExit('FAIL performance gates: ' + '; '.join(result['failures']))
    print('PASS v4 ' + args.stage)
