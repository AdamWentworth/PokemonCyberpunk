"""Check matched station reflections and report their full-frame native cost."""
import argparse
import json
from pathlib import Path

import numpy as np

from verify_canopy_neon import basis, capture
from verify_sky_weather_clock import log_text, rows
from verify_sky_weather_performance import summarize


def visual(root):
    report = {}
    for on_name, off_name in (
        ('station-area', 'reflection-off'),
        ('oblique', 'reflection-oblique-off'),
        ('reflection-visible', 'reflection-visible-off'),
        ('dry', 'reflection-dry-off'),
        ('reflection-legacy', 'reflection-legacy-off'),
    ):
        state, scene, on = capture(root, on_name)
        off_state, off_scene, off = capture(root, off_name)
        for key in ('exploration', 'environment', 'imports', 'surfaces'):
            assert state[key] == off_state[key], (on_name, 'unmatched state', key)
        for group in (on_name, off_name):
            log = root / group / '16x9-night-d3d12-runtime.log'
            timing = rows(log)
            assert timing and all(r['allocation_failures'] == 0 for r in timing)
            assert not any(s in log_text(log) for s in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
        delta = np.abs(on - off)
        changed = delta.max(axis=2) > 3
        if on_name in ('dry', 'reflection-legacy'):
            assert delta.max() == 0, (on_name, 'disabled control must remain pixel-identical')
        else:
            assert changed.sum() > 500, (on_name, 'missing scene reflection')
            # Derive the receiver's projected horizon from the recorded camera.
            # A reflection change above it would contaminate sky/scene rendering.
            eye, forward, right, up = basis(scene)
            h, w = on.shape[:2]
            y, x = np.mgrid[:h, :w]
            scale = 2 * np.tan(np.pi / 8) / h
            rays = forward + (x[..., None] + .5 - w / 2) * scale * right - (y[..., None] + .5 - h / 2) * scale * up
            assert not changed[rays[..., 1] >= 0].any(), (on_name, 'reflection above receiver horizon')
            if on_name == 'reflection-visible':
                # Check the reflected player's projected position independently
                # of the broad light footprint, with precipitation disabled.
                plane = state['surfaces']['reflection_plane_y']
                point = np.array(scene['player'], dtype=float)
                point[1] = 2 * plane - point[1]
                offset = point - eye
                focal = h / (2 * np.tan(np.pi / 8))
                px = int(w / 2 + focal * (offset @ right) / (offset @ forward))
                py = int(h / 2 - focal * (offset @ up) / (offset @ forward))
                region = changed[max(0, py - 30):min(h, py + 30), max(0, px - 20):min(w, px + 20)]
                assert region.sum() > 100, 'missing reflected actor at mirror projection'
        report[on_name] = {'changed_over_3': int(changed.sum()), 'mae_255': float(delta.mean()), 'max_255': float(delta.max())}
    (root / 'reflection-verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS wet/front/oblique/actor reflections, unaffected sky and exact dry/legacy controls')


def performance(root):
    report = {'surface': [1920, 1080], 'warm_frames': [30, 229], 'renderers': {}}
    for api in ('opengl', 'vulkan', 'd3d12'):
        result, states = {}, []
        for mode in ('off', 'on'):
            path = root / f'performance-{mode}' / f'16x9-night-{api}-runtime.log'
            state = json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
            assert (state['width'], state['height'], state['api'], state['host']) == (1920, 1080, api, 'runtime')
            states.append(state)
            timing = rows(path)
            assert all(r['allocation_failures'] == 0 for r in timing)
            gpu = [r['gpu_ms'] for r in timing if r['gpu_valid'] and 30 <= r['frame'] < 230]
            cpu = [r['ms'] for r in rows(path, '[BattlePerformance] ') if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230]
            result[mode] = {'gpu': summarize(gpu), 'cpu': summarize(cpu)}
        for key in ('exploration', 'environment', 'imports', 'surfaces'):
            assert states[0][key] == states[1][key], (api, 'unmatched performance state', key)
        for clock in ('gpu', 'cpu'):
            result[f'{clock}_median_delta_ms'] = result['on'][clock]['median_ms'] - result['off'][clock]['median_ms']
        result['within_existing_environment_review_guides'] = result['gpu_median_delta_ms'] <= 1.5 and result['cpu_median_delta_ms'] <= 2
        report['renderers'][api] = result
        print(api, 'off/on GPU ms', *(round(result[m]['gpu']['median_ms'], 3) for m in ('off', 'on')),
              'CPU ms', *(round(result[m]['cpu']['median_ms'], 3) for m in ('off', 'on')))
        if not result['within_existing_environment_review_guides']:
            print('REVIEW:', api, 'exceeds existing +1.5ms GPU / +2ms host guides')
    (root / 'reflection-performance.json').write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--performance', action='store_true')
    args = parser.parse_args()
    (performance if args.performance else visual)(args.root)
