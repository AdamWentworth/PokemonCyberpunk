"""Measure scene replacement cost; retain the established review thresholds."""
import json
from pathlib import Path
import sys
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize

root=Path(sys.argv[1])
report={'surface':[1920,1080],'warm_frames':[30,229],
        'scope':'Original field versus authored blockout, heavy rain, same binary and weather. Geometry, framing and light placement intentionally differ; this is whole-scene cost, not an isolated lighting or rain benchmark.',
        'review_thresholds_ms':{'gpu_delta':1.5,'cpu_delta':2,'hitch':50},'renderers':{}}
for api in ('opengl','vulkan','d3d12'):
    result={}
    for variant in ('original','blockout'):
        path=root/variant/f'16x9-noon-{api}-runtime.log'
        state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
        assert (state['width'],state['height'])==(1920,1080)
        gpu=[r['gpu_ms'] for r in rows(path) if r['gpu_valid'] and 30<=r['frame']<230]
        cpu=[r['ms'] for r in rows(path,'[BattlePerformance] ') if r['stage']=='host-frame' and 30<=r['tick']<230]
        result[variant]={'gpu':summarize(gpu),'cpu':summarize(cpu),'geometry':state['imports'][0]['identity']}
    result['gpu_delta_ms']=result['blockout']['gpu']['median_ms']-result['original']['gpu']['median_ms']
    result['cpu_delta_ms']=result['blockout']['cpu']['median_ms']-result['original']['cpu']['median_ms']
    result['requires_review']=(result['gpu_delta_ms']>1.5 or result['cpu_delta_ms']>2 or result['blockout']['cpu']['max_ms']>50)
    report['renderers'][api]=result
    print(api, 'blockout GPU/CPU median ms', round(result['blockout']['gpu']['median_ms'],3), round(result['blockout']['cpu']['median_ms'],3), 'review', result['requires_review'])
(root/'performance-report.json').write_text(json.dumps(report,indent=2)+'\n')
