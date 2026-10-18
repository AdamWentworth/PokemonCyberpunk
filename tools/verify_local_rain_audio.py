"""Validate R4 authored sources, shared clocks, listener motion and native cost."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
import math
from itertools import product
from pathlib import Path
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize
from verify_weather_audio import check_audio_voices

HOSTS=('runtime','editor')


def check_local(row):
    a=row['weather_audio']
    check_audio_voices(a, allow_stopped=True)
    assert a['local_enabled'] and 0 <= a['peak'] < .4
    if not a['sample_frames']:
        return
    sources=a['local_sources']
    assert len(sources)==4 and sources[3]['id']==0
    ids=[s['id'] for s in sources[:3]]
    assert ids in ([1,2,3],[5,6,7]), ('missing/duplicated authored source',ids)
    assert [s['kind'] for s in sources]==['roof','roof','drip','drip']
    assert all(s['position'][1]>2 for s in sources[:2]) and abs(sources[2]['position'][1]-.1)<.001
    assert 0<=a['local_exposure']<=1
    assert all(math.isfinite(x) for x in a['listener_position']+a['listener_right'])
    assert abs(sum(x*x for x in a['listener_right'])-1)<1e-5
    for s in sources:
        expected=row['rain_intensity']*a['local_exposure']*row['rain_resolved']['audio'][s['kind']+'_gain'] if s['id'] else 0
        assert abs(s['gain']-expected)<1e-6, 'local gain disconnected from shared profile/weather'


def verify(root):
    report={}
    for case,api,host in product(('transitions','clock','interior/entry','interior/returned'),APIS,HOSTS):
        time='cycle' if case=='clock' else 'resolving' if case.startswith('interior') else 'noon'
        path=root/case/f'16x9-{time}-{api}-{host}'
        trace=[r for r in rows(path.with_suffix('.log')) if r['phase']!='released']
        assert trace
        for row in trace: check_local(row)
        paused=0
        for previous,current in zip(trace,trace[1:]):
            a,b=previous['weather_audio'],current['weather_audio']
            assert b['sample_frames']>=a['sample_frames'], 'scene transition reset audio'
            if previous['phase']==current['phase'] and a['sample_frames']:
                dt=(b['sample_frames']-a['sample_frames'])/48000
                target=0 if current['phase']=='interior' else 1
                expected=target+(a['local_exposure']-target)*math.exp(-dt/.15)
                assert abs(b['local_exposure']-expected)<1e-6, 'local shelter fade jumped or changed rate'
            if not current['active']:
                paused+=1
                for key in ('sample_frames','local_sources','local_exposure','listener_position','listener_right'):
                    assert a[key]==b[key], ('paused local audio advanced',key)
                assert b['peak']==0 and b['queued_frames']==0
        if case=='clock':
            assert paused>=60 and {1,5}<={r['weather_audio']['local_sources'][0]['id'] for r in trace}
            assert len({tuple(r['weather_audio']['listener_position']) for r in trace})>20, 'listener never followed active camera'
        state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
        audio=state['weather_audio']
        if case=='interior/entry': assert audio['local_exposure']<.01
        elif case=='interior/returned':
            sheltered=[r for r in trace if r['phase']=='interior']
            before_return=(sheltered[-1] if sheltered else trace[0])['weather_audio']['local_exposure']
            assert audio['local_exposure']>before_return, 'returned local audio did not recover'
        if case=='transitions':
            camera=state['exploration']['camera']['position']
            assert math.dist(audio['listener_position'],camera)<.01, 'listener does not match settled field camera'
        report[f'{case}/{api}/{host}']={'frames':len(trace),'paused':paused,'source_ids':[s['id'] for s in audio['local_sources']]}
    (root/'local-native-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS 24 native cases: authored sources, eleven-voice ownership, listener motion, local gains, shelter and pause')


def cost(root):
    report={'captures':0,'cases':{},'failures':[]}
    for api,time in product(APIS,('noon','night')):
        values={};states=[]
        for variant in ('off','on'):
            path=root/variant/f'16x9-{time}-{api}-runtime'
            state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'));states.append(state)
            assert state['api']==api and state['host']=='runtime' and (state['width'],state['height'])==(1920,1080)
            assert state['weather_audio']['voices']==(11 if variant=='on' else 7)
            assert state['weather_audio']['local_enabled']==(variant=='on')
            gpu=[r['gpu_ms'] for r in rows(path.with_suffix('.log')) if r['gpu_valid'] and 30<=r['frame']<230]
            cpu=[r['ms'] for r in rows(path.with_suffix('.log'),'[BattlePerformance] ') if r['stage']=='host-frame' and 30<=r['tick']<230]
            assert len(gpu)==len(cpu)==200
            values[variant]={'gpu':summarize(gpu),'cpu':summarize(cpu)};report['captures']+=1
        for key in ('exploration','environment','precipitation','surfaces','imports'): assert states[0][key]==states[1][key], ('cost changed scene',key)
        values['deltas']={kind:values['on'][kind]['median_ms']-values['off'][kind]['median_ms'] for kind in ('gpu','cpu')}
        for kind,limit in [('gpu',1.5),('cpu',2)]:
            if values['deltas'][kind]>limit:report['failures'].append(f'{api}/{time} {kind} delta')
            for variant in ('on','off'):
                if values[variant][kind]['max_ms']>50:report['failures'].append(f'{api}/{time}/{variant} {kind} hitch')
        report['cases'][f'{api}/{time}']=values
    report['passed']=not report['failures']
    (root/'local-cost-report.json').write_text(json.dumps(report,indent=2)+'\n')
    assert report['passed'],report['failures']
    print('PASS 12 sequential 1080p local-audio on/off captures within original CPU/GPU/hitch gates')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('root',type=Path);parser.add_argument('--performance',action='store_true')
    args=parser.parse_args();(cost if args.performance else verify)(args.root)
