"""Matched shadow-culling timings and unchanged rendered pixels/state."""
import argparse
import json
from pathlib import Path
import numpy as np
from PIL import Image
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize
from verify_outskirt_encounter import compare, pixels


def image_delta(before, after):
    a = np.asarray(Image.open(before).convert('RGB'), dtype=np.int16)
    b = np.asarray(Image.open(after).convert('RGB'), dtype=np.int16)
    assert a.shape == b.shape, (before, after)
    delta = np.abs(a - b)
    result = {'mae_255': float(delta.mean()), 'max_255': int(delta.max()),
              'pixels_over_3': int(np.count_nonzero(np.max(delta, axis=-1) > 3))}
    # Rejection only removes raster-invisible geometry. Allow solely last-bit
    # numerical changes, never a disappearing shadow or relaxed API threshold.
    assert result['max_255'] <= 3 and result['mae_255'] < .01, (before, after, result)
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('root', type=Path)
    parser.add_argument('--apis', nargs='+', choices=('opengl', 'vulkan', 'd3d12'),
                        default=('opengl', 'vulkan', 'd3d12'))
    parser.add_argument('--baseline', type=Path, help='Previously accepted HDR native capture root')
    args = parser.parse_args()
    report = {'conditions': '1920x1080, clear night, HDR+bloom+all shadows on, warm frames [30,230)',
              'performance': {}, 'native': {}}
    for api in args.apis:
        states, images, results = [], [], {}
        for mode in ('off', 'on'):
            log = args.root / f'performance-{mode}' / f'16x9-night-{api}-runtime.log'
            state = json.loads(log.with_suffix('.json').read_text(encoding='utf-8-sig'))
            assert (state['width'], state['height']) == (1920, 1080)
            assert state['api'] == api and state['host'] == 'runtime'
            states.append(state)
            images.append(log.with_suffix('.png'))
            metrics = rows(log)
            assert metrics and all(r['allocation_failures'] == 0 for r in metrics)
            gpu = [r['gpu_ms'] for r in metrics if r['gpu_valid'] and 30 <= r['frame'] < 230]
            cpu = rows(log, '[BattlePerformance] ')
            host = [r['ms'] for r in cpu if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230]
            local = [r['ms'] for r in cpu if r['stage'] == 'field-local-shadows' and 30 <= r['tick'] < 230]
            assert len(gpu) == len(host) == len(local) == 200, (api, mode)
            results[mode] = {'gpu': summarize(gpu), 'cpu': summarize(host), 'local_submission': summarize(local)}
        for key in ('exploration', 'imports', 'environment', 'animation'):
            assert states[0][key] == states[1][key], (api, key)
        results['pixels'] = image_delta(*images)
        report['performance'][api] = results
        print(api, 'GPU off/on', *(round(results[m]['gpu']['median_ms'], 3) for m in ('off', 'on')),
              'CPU off/on', *(round(results[m]['cpu']['median_ms'], 3) for m in ('off', 'on')),
              'pixel delta', results['pixels'])
    if args.baseline:
        for before in sorted(args.baseline.glob('*/*.png')):
            after = args.root / 'native' / before.relative_to(args.baseline)
            assert after.is_file(), after
            report['native'][str(before.relative_to(args.baseline))] = image_delta(before, after)
        assert len(report['native']) >= 19, 'incomplete native matrix'
        control = args.root / 'low-sun-control/16x9-sunset-d3d12-runtime.png'
        report['low_sun'] = image_delta(control, args.root / 'low-sun' / control.name)
        reference = None
        seen = set()
        report['low_sun_parity'] = {}
        for path in sorted((args.root / 'low-sun').glob('16x9-*.json')):
            state = json.loads(path.read_text(encoding='utf-8-sig'))
            seen.add((state['api'], state['host']))
            assert state['mode'] == 'overworld' and state['imports'] == states[0]['imports'], path
            trace = rows(path.with_suffix('.log'))
            assert trace and all(r['allocation_failures'] == 0 for r in trace), path
            assert any(abs(r['hour'] - 16.5) < .001 for r in trace), path
            picture = pixels(path.with_suffix('.png'), state['exploration']['viewport'])
            if reference is None:
                reference = picture
            difference = compare(reference, picture)
            assert difference['mae_8bit'] < 1.5 and difference['changed_over_8_ratio'] < .07, (path, difference)
            report['low_sun_parity'][path.stem] = difference
        assert seen == {(api, host) for api in ('opengl', 'vulkan', 'd3d12') for host in ('runtime', 'editor')}
    (args.root / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: matched state, allocation health, warm sample counts and unchanged images')


if __name__ == '__main__':
    main()
