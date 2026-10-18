"""Measure scene replacement cost; retain the established review thresholds."""
from project_renderers import APIS, REFERENCE_API
import json
from pathlib import Path
import argparse
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('root',type=Path)
parser.add_argument('--baseline',choices=('original','blockout'),default='original')
parser.add_argument('--candidate',choices=('blockout','station'),default='blockout')
args=parser.parse_args()
root=args.root
report={'surface':[1920,1080],'warm_frames':[30,229],
        'scope':f'{args.baseline} versus {args.candidate}, heavy rain, same binary and weather. Geometry, framing and light placement intentionally differ; this is whole-scene cost, not an isolated lighting or rain benchmark.',
        'review_thresholds_ms':{'gpu_delta':1.5,'cpu_delta':2,'hitch':50},'renderers':{}}
for api in APIS:
    result={}
    for variant in (args.baseline,args.candidate):
        path=root/variant/f'16x9-noon-{api}-runtime.log'
        state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
        assert (state['width'],state['height'])==(1920,1080)
        gpu=[r['gpu_ms'] for r in rows(path) if r['gpu_valid'] and 30<=r['frame']<230]
        cpu=[r['ms'] for r in rows(path,'[BattlePerformance] ') if r['stage']=='host-frame' and 30<=r['tick']<230]
        result[variant]={'gpu':summarize(gpu),'cpu':summarize(cpu),'geometry':state['imports'][0]['identity']}
    result['gpu_delta_ms']=result[args.candidate]['gpu']['median_ms']-result[args.baseline]['gpu']['median_ms']
    result['cpu_delta_ms']=result[args.candidate]['cpu']['median_ms']-result[args.baseline]['cpu']['median_ms']
    result['requires_review']=(result['gpu_delta_ms']>1.5 or result['cpu_delta_ms']>2 or result[args.candidate]['cpu']['max_ms']>50)
    report['renderers'][api]=result
    print(api, args.candidate, 'GPU/CPU median ms', round(result[args.candidate]['gpu']['median_ms'],3), round(result[args.candidate]['cpu']['median_ms'],3), 'review', result['requires_review'])
(root/'performance-report.json').write_text(json.dumps(report,indent=2)+'\n')
