"""Compare matched lighting optimization captures without relaxing image limits."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

from verify_sky_weather_clock import log_text, rows


def measurements(path):
    trace = rows(path)
    assert trace and all(r['allocation_failures'] == 0 for r in trace), path
    gpu = [r['gpu_ms'] for r in trace if 30 <= r['frame'] < 230 and r['gpu_valid']]
    assert len(gpu) == 200, (path, 'incomplete warm GPU samples', len(gpu))
    stages = {}
    cpu_stages = {}
    text = log_text(path)
    assert not any(s in text for s in ('VUID-', 'Validation Error', 'DEVICE_REMOVED', 'Transient frame buffer exhausted')), path
    for line in text.splitlines():
        if line.startswith('[BattlePerformance] '):
            sample = json.loads(line.split(' ', 1)[1])
            if 30 <= sample['tick'] < 230:
                stages.setdefault(sample['stage'], []).append(sample['ms'])
                if 'cpu_ms' in sample:
                    cpu_stages.setdefault(sample['stage'], []).append(sample['cpu_ms'])
    assert len(stages.get('host-frame', [])) == 200, (path, 'incomplete host samples')
    assert len(stages.get('field-reflections', [])) == 200, (path, 'incomplete reflection scope samples')
    if cpu_stages:
        assert len(cpu_stages.get('host-frame', [])) == 200, (path, 'incomplete thread CPU samples')
    def summary(values):
        return {'median_ms': float(np.median(values)), 'mean_ms': float(np.mean(values)), 'p99_ms': float(np.percentile(values, 99)),
                'max_ms': float(np.max(values)), 'samples': len(values)}
    return {'gpu': summary(gpu), 'host_scopes': {name: summary(values) for name, values in stages.items()},
            'thread_cpu_scopes': {name: summary(values) for name, values in cpu_stages.items()}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('control', type=Path)
    parser.add_argument('candidate', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    report = {}
    for api in APIS:
        stem = f'16x9-night-{api}-runtime'
        old_path, new_path = (root/f'{stem}.json' for root in (args.control, args.candidate))
        old, new = (json.loads(p.read_text(encoding='utf-8-sig')) for p in (old_path, new_path))
        assert old['api'] == new['api'] == api and old['host'] == new['host'] == 'runtime'
        assert old['gpu'] == new['gpu'], (api, 'changed GPU')
        assert (old['width'], old['height']) == (new['width'], new['height']) == (1920, 1080)
        for key in ('environment', 'precipitation', 'surfaces', 'imports', 'exploration', 'animation'):
            assert old[key] == new[key], (api, 'changed scene input', key)
        before, after = (np.asarray(Image.open(p.with_suffix('.png')).convert('RGB')) for p in (old_path, new_path))
        assert before.shape == after.shape == (1080, 1920, 3), (api, 'wrong timing surface')
        assert np.array_equal(before, after), (api, 'optimization changed pixels',
                                               float(np.abs(before.astype(float)-after).mean()))
        control, candidate = (measurements(p.with_suffix('.log')) for p in (old_path, new_path))
        assert bool(control['thread_cpu_scopes']) == bool(candidate['thread_cpu_scopes']), (api, 'changed diagnostic settings')
        gpu_saved = control['gpu']['median_ms']-candidate['gpu']['median_ms']
        host_saved = control['host_scopes']['host-frame']['median_ms']-candidate['host_scopes']['host-frame']['median_ms']
        report[api] = {'image_exact': True, 'control': control, 'candidate': candidate,
                       'gpu_median_saved_ms': gpu_saved, 'host_median_saved_ms': host_saved}
        print(f'{api}: identical image/state; GPU saved {gpu_saved:.3f}ms, host saved {host_saved:.3f}ms')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2)+'\n')


if __name__ == '__main__':
    main()
