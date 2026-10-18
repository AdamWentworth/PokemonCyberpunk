"""Compare identical station captures before/after code-only optimizations."""
from project_renderers import APIS, REFERENCE_API
import json
import statistics
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageStat
from verify_sky_weather_clock import rows, log_text
from verify_sky_weather_performance import summarize


def measure(path):
    state = json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
    trace = rows(path)
    assert state['width'] == 1920 and state['height'] == 1080
    assert all(r['allocation_failures'] == 0 for r in trace)
    assert not any(s in log_text(path) for s in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
    stages = {}
    for r in rows(path, '[BattlePerformance] '):
        if r['tick'] < 0 or 30 <= r['tick'] < 230:
            stages.setdefault(r['stage'], []).append(r['ms'])
    return state, dict(
        gpu=summarize([r['gpu_ms'] for r in trace if r['gpu_valid'] and 30 <= r['frame'] < 230]),
        cpu=summarize(stages['host-frame']),
        stages={k: dict(samples=len(v), median_ms=statistics.median(v), total_ms=sum(v))
                for k, v in stages.items()})


def compare(root, before='before', after='after', apis=APIS):
    report = dict(surface=[1920, 1080], warm_frames=[30, 229], before=before, after=after, renderers={})
    for api in apis:
        paths = [root / label / f'16x9-noon-{api}-runtime.log' for label in (before, after)]
        (old_state, old), (new_state, new) = [measure(p) for p in paths]
        # Unselected device discovery is host metadata, not simulation state.
        # Record it, but still reject a change to the selected controller or any
        # other input/gameplay field (for example movement, focus or input mode).
        inventories = [s['exploration']['input'].pop('devices') for s in (old_state, new_state)]
        assert [d for d in inventories[0] if d['selected']] == [d for d in inventories[1] if d['selected']]
        for key in ('api', 'host', 'imports', 'exploration', 'environment', 'surfaces', 'precipitation'):
            assert old_state[key] == new_state[key], (api, key, 'content/state changed')
        pictures = [Image.open(p.with_suffix('.png')).convert('RGB') for p in paths]
        delta = ImageChops.difference(*pictures)
        mae = sum(ImageStat.Stat(delta).mean) / 3
        assert mae < .1, (api, 'rendering changed', mae)
        result = dict(before=old, after=new, input_device_inventories=inventories, image_mae_8bit=mae,
                      image_identical=delta.getbbox() is None,
                      gpu_delta_ms=new['gpu']['median_ms'] - old['gpu']['median_ms'],
                      cpu_delta_ms=new['cpu']['median_ms'] - old['cpu']['median_ms'])
        report['renderers'][api] = result
        print(api, 'GPU', round(old['gpu']['median_ms'], 3), '->', round(new['gpu']['median_ms'], 3),
              'CPU', round(old['cpu']['median_ms'], 3), '->', round(new['cpu']['median_ms'], 3),
              'image MAE', round(mae, 5))
    output = root / f'{before}-vs-{after}.json'
    output.write_text(json.dumps(report, indent=2) + '\n')
    print('PASS identical content and frame comparison:', output)


if __name__ == '__main__':
    compare(Path(sys.argv[1]), *sys.argv[2:4], apis=tuple(sys.argv[4:]) or APIS)
