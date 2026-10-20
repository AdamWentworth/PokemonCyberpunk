"""Keep cache reuse exact; report the separate raw-distance precision change."""
import argparse
import json
from pathlib import Path
import numpy as np
from PIL import Image
from project_renderers import APIS
from verify_sky_weather_clock import log_text, rows

def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

def measurements(path, reflections):
    trace = rows(path)
    assert trace and all(row['allocation_failures']==0 for row in trace), path
    gpu = [row['gpu_ms'] for row in trace if 30<=row['frame']<230 and row['gpu_valid']]
    assert len(gpu)==200, (path,'incomplete warm GPU samples')
    text = log_text(path)
    assert not any(x in text for x in ('VUID-','Validation Error','DEVICE_REMOVED','Transient frame buffer exhausted')), path
    stages, cpu = {}, {}
    for line in text.splitlines():
        if line.startswith('[BattlePerformance] '):
            sample = json.loads(line.split(' ',1)[1])
            if 30<=sample['tick']<230:
                stages.setdefault(sample['stage'],[]).append(sample['ms'])
                if 'cpu_ms' in sample:
                    cpu.setdefault(sample['stage'],[]).append(sample['cpu_ms'])
    for stage in ('host-frame','field-local-shadows','field-geometry'):
        assert len(stages.get(stage,[]))==200, (path,stage,'incomplete warm samples')
    assert len(stages.get('field-reflections',[]))==(200 if reflections else 0), (path,'unexpected reflection passes')
    assert len(cpu.get('host-frame',[]))==200, (path,'missing CPU diagnostics')
    def summarize(values):
        return {'median_ms':float(np.median(values)),'mean_ms':float(np.mean(values)),
                'p99_ms':float(np.percentile(values,99)),'max_ms':float(np.max(values)),'samples':len(values)}
    return {'gpu':summarize(gpu),'host_scopes':{k:summarize(v) for k,v in stages.items()},
            'thread_cpu_scopes':{k:summarize(v) for k,v in cpu.items()}}

def performance(root, performance_root):
    report = {}
    for api in APIS:
        stem = f'16x9-night-{api}-runtime'
        paths = {mode: performance_root/mode/f'{stem}.json' for mode in ('fresh','cached','refresh')}
        states = {mode: read(path) for mode,path in paths.items()}
        for mode, state in states.items():
            for key in ('gpu','width','height','environment','precipitation','surfaces','imports','exploration','animation'):
                assert state[key]==states['cached'][key], (api,mode,key)
            assert (state['width'],state['height'])==(1920,1080), api
        images = {mode: np.asarray(Image.open(path.with_suffix('.png')).convert('RGB')) for mode,path in paths.items()}
        assert np.array_equal(images['cached'],images['refresh']), (api,'reuse changed timing image')
        delta = np.abs(images['fresh'].astype(float)-images['cached'])
        costs = {mode: measurements(path.with_suffix('.log'),states[mode]['environment']['puddle_amount']>.02)
                 for mode,path in paths.items()}
        report[api] = {'inputs':{mode:str(path) for mode,path in paths.items()}, 'reuse_exact': True, 'raw_cache_vs_all_fresh': {
            'mean_channel_255': float(delta.mean()), 'max_channel_255': float(delta.max()),
            'exact': bool(not delta.any())}, 'costs':costs}
        for stage in ('gpu','host-frame','field-local-shadows'):
            def median(mode):
                return (costs[mode]['gpu'] if stage=='gpu' else costs[mode]['host_scopes'][stage])['median_ms']
            print(f'{api} {stage}: all-fresh={median("fresh"):.3f} cached={median("cached"):.3f} forced-refresh={median("refresh"):.3f} ms')
    (root/'performance-summary.json').write_text(json.dumps(report,indent=2)+'\n')

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--performance', action='store_true')
    parser.add_argument('--performance-root', type=Path)
    args = parser.parse_args()
    report = {}
    for group in ('station-area', 'rain-battle'):
        for api in APIS:
            for host in ('runtime', 'editor'):
                name = f'16x9-night-{api}-{host}'
                paths = {mode: args.root/mode/group/f'{name}.json' for mode in ('fresh', 'cached', 'refresh')}
                states = {mode: read(path) for mode, path in paths.items()}
                state = states['cached']
                for mode, other in states.items():
                    for key in ('api','host','environment','precipitation','surfaces','imports','exploration','animation','mode'):
                        assert other[key] == state[key], (group, name, mode, key)
                    if 'battle' in state:
                        assert other['battle'] == state['battle'], (group, name, mode, 'battle')
                    log = paths[mode].with_suffix('.log')
                    assert not any(x in log_text(log) for x in ('VUID-','Validation Error','DEVICE_REMOVED')), log
                    trace = rows(log)
                    assert trace and all(x['allocation_failures']==0 for x in trace), log
                view = state['battle'] if state['mode']=='battle' else state['exploration']
                x,y,w,h = view['viewport']
                pictures = {mode: np.asarray(Image.open(path.with_suffix('.png')).convert('RGB').crop((x,y,x+w,y+h)))
                            for mode,path in paths.items()}
                assert all(p.shape==(h,w,3) for p in pictures.values()), name
                assert np.array_equal(pictures['cached'],pictures['refresh']), (group,name,'cache reuse changed pixels')
                difference = np.abs(pictures['cached'].astype(float)-pictures['fresh'])
                report[f'{group}/{name}'] = {
                    'reuse_exact': True,
                    'raw_cache_vs_all_fresh': {
                        'exact': bool(not difference.any()),
                        'mean_channel_255': float(difference.mean()),
                        'max_channel_255': float(difference.max()),
                        'changed_pixel_ratio': float(np.any(difference,axis=2).mean()),
                    },
                }
    (args.root/'cache-verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print(f'PASS {len(report)} identical cache reuse/refresh images and scene states; legacy precision deltas reported separately')
    if args.performance:
        performance(args.root,args.performance_root or args.root/'performance')

if __name__ == '__main__':
    main()
