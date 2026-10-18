"""Check isolated canopy air lighting, disabled preservation and native parity."""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image


def capture(folder, api='d3d12', host='runtime'):
    path = folder / f'16x9-night-{api}-{host}.json'
    state = json.loads(path.read_text(encoding='utf-8-sig'))
    x, y, w, h = state['exploration']['viewport']
    pixels = np.asarray(Image.open(path.with_suffix('.png')).convert('RGB').crop((x, y, x+w, y+h)), dtype=float)
    return state, pixels


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--baseline', type=Path, required=True)
    parser.add_argument('--reference-root', type=Path, help='Retained full-resolution air captures')
    parser.add_argument('--cost-root', type=Path, help='Matched 1080p off/on timing directories')
    args = parser.parse_args()
    before, old = capture(args.baseline)
    off, disabled = capture(args.root/'air-off')
    assert before['exploration']['camera'] == off['exploration']['camera']
    assert before['imports'] == off['imports']
    preservation = float(np.abs(old-disabled).mean())
    assert preservation < .1, ('disabled appearance changed', preservation)
    images, report = {}, {'disabled_baseline_mae_255': preservation, 'parity': []}
    for api in ('opengl', 'vulkan', 'd3d12'):
        for host in ('runtime', 'editor'):
            state, pixels = capture(args.root/'air', api, host)
            assert state['exploration']['camera'] == off['exploration']['camera']
            assert state['imports'] == off['imports']
            for key in ('rect_lights', 'point_lights', 'fixtures', 'haze_density'):
                assert state['environment'][key] == off['environment'][key], (api, host, key)
            assert abs(state['environment']['local_haze_albedo']-.55) < 1e-6
            assert state['environment']['local_haze_deferred'] and state['environment']['uniforms'][18][2] == 0
            images[api, host] = pixels
        difference = np.abs(images[api, 'runtime']-images[api, 'editor'])
        assert difference.mean() < .05, (api, 'host mismatch', difference.mean())
    for api in ('opengl', 'vulkan'):
        difference = np.abs(images[api, 'runtime']-images['d3d12', 'runtime'])
        assert difference.mean() < 1.5, (api, 'API mismatch', difference.mean())
        report['parity'].append({'api': api, 'mae_255': float(difference.mean())})
    # Fixed saved front camera: these patches are open air between the rear
    # pillars, outside the pink fascia, and near the foreground camera.
    # They exclude the luminous geometry and are captured with bloom disabled.
    delta = images['d3d12', 'runtime']-disabled
    air = delta[145:175, 380:450].mean(axis=(0, 1))
    edge = delta[95:135, 180:240].mean(axis=(0, 1))
    foreground = np.abs(delta[400:455, 20:130]).mean()
    assert air[2] > 20 and air[2] > air[0]*1.3, ('missing blue air', air)
    assert edge[0] > 6 and edge[0] > edge[1]*1.3, ('missing pink air', edge)
    assert foreground < air[2]*.2, ('global color veil', foreground, air)
    report.update(blue_air_delta_255=air.tolist(), pink_air_delta_255=edge.tolist(),
                  near_ground_delta_255=float(foreground))
    a, oblique = capture(args.root/'air-oblique')
    b, oblique_off = capture(args.root/'air-oblique-off')
    assert a['exploration']['camera'] == b['exploration']['camera']
    assert a['exploration']['camera'] != off['exploration']['camera']
    report['oblique_changed_pixels'] = int(np.any(abs(oblique-oblique_off)>3, axis=2).sum())
    assert report['oblique_changed_pixels'] > 5000
    if args.reference_root:
        report['full_resolution_comparison'] = []
        for api in ('opengl', 'vulkan', 'd3d12'):
            _, reference = capture(args.reference_root/'air', api)
            error = abs(reference-images[api, 'runtime'])
            assert error.mean() < 1, (api, 'reduced-resolution image changed', error.mean())
            report['full_resolution_comparison'].append({'api': api, 'mae_255': float(error.mean()),
                                                        'p99_255': float(np.percentile(error, 99))})
    if args.cost_root:
        from verify_lighting_frame_cost import measurements
        report['frame_cost'] = []
        for api in ('opengl', 'vulkan', 'd3d12'):
            states, timing = {}, {}
            for mode in ('off', 'on'):
                states[mode], _ = capture(args.cost_root/mode, api)
                timing[mode] = measurements(args.cost_root/mode/f'16x9-night-{api}-runtime.log')
                assert states[mode]['api'] == api and states[mode]['host'] == 'runtime'
                assert (states[mode]['width'], states[mode]['height']) == (1920, 1080)
            assert states['off']['gpu'] == states['on']['gpu'], (api, 'changed GPU')
            assert states['off']['environment']['local_haze_albedo'] == 0
            assert abs(states['on']['environment']['local_haze_albedo']-.55) < 1e-6
            assert states['off']['exploration']['camera'] == states['on']['exploration']['camera']
            assert states['off']['imports'] == states['on']['imports']
            for key in ('rect_lights', 'point_lights', 'fixtures', 'haze_density', 'rain_intensity',
                        'surface_wetness', 'puddle_amount', 'precipitation_seconds', 'uniforms'):
                assert states['off']['environment'][key] == states['on']['environment'][key], (api, key)
            report['frame_cost'].append({'api': api, **timing,
                'added_gpu_median_ms': timing['on']['gpu']['median_ms']-timing['off']['gpu']['median_ms']})
    (args.root/'local-haze-verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print(json.dumps(report, indent=2))
    print('PASS isolated colored air, local response, unchanged sources, disabled preservation and API/host parity')


if __name__ == '__main__':
    main()
