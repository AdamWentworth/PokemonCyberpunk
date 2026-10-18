"""Wetness, authored puddles, shared audio/clock and original renderer/cost gates."""
from project_renderers import APIS, REFERENCE_API
from verify_weather_audio import check_audio_voices
import argparse
import json
import math
import wave
from array import array
from itertools import product
from pathlib import Path
from statistics import mean
from verify_rain_weather import load
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare
from verify_sky_weather import PRESETS
from verify_sky_weather_clock import rows, log_text
from verify_sky_weather_performance import summarize
from verify_sky_weather_battle import actor_region, check_actor_response, check_native_response
from verify_outskirt_encounter import BATTLE_IMPORTS


def check_surfaces(state, variant='on', dry=False):
    e, surface, audio = [state[k] for k in ('environment','surfaces','weather_audio')]
    assert len(e['uniforms']) == 19 and e['uniforms'][12:] == [[0]*4]*7, 'owner opted actors into water'
    for key in ('surface_wetness','puddle_amount'):
        assert math.isfinite(e[key]) and 0 <= e[key] <= 1, 'invalid retained wetness'
        assert e[key] == 0 if dry else e[key] > (.95 if key == 'surface_wetness' else .2), 'wetness missing'
    assert surface['enabled'] == (variant != 'off')
    assert surface['puddles_enabled'] == (variant != 'no-puddles')
    assert 0 < surface['puddles'] <= 8 and surface['puddles']+surface['rejected_puddles'] == 8, 'invalid authored pockets'
    assert surface['shelters'] == 2, 'missing validated field/battle stand shelter'
    expected = e['puddle_amount'] if variant == 'on' and not dry else 0
    assert abs(surface['visible_amount']-expected) < 1e-6, 'puddle control mismatch'
    assert audio['active'], 'audio was reset at transition'
    check_audio_voices(audio)
    assert audio['sample_frames'] > 0 and 0 < audio['peak'] < 1, 'invalid audio timeline/range'


def visibility(on, off, puddles=False):
    result = compare(off, on)
    assert result['mae_8bit'] > (.003 if puddles else .02), ('missing wet pixels',result)
    assert result['changed_over_8_ratio'] > (.00002 if puddles else .0002), ('missing wet pixels',result)
    return result


def matrix(root, baseline=None):
    report={'captures':288,'wet_response':{},'puddle_response':{},'parity':{},'dry_compatibility':{},'native_night_response':{}}
    states, images = {}, {}
    for view,variant,aspect,preset,api,host in product(('field','battle'),('on','off','no-puddles','dry'),ASPECTS,PRESETS,APIS,HOSTS):
        label=f'{aspect}-{preset}-{api}-{host}'
        path=root/view/variant/label
        state,image=load(path)
        assert (state['api'],state['host']) == (api,host)
        assert (state['width'],state['height']) == ASPECTS[aspect]
        assert not any(t in log_text(path.with_suffix('.log')) for t in ('VUID-','Validation Error','DEVICE_REMOVED','FAILED'))
        check_surfaces(state,'on' if variant=='dry' else variant,variant=='dry')
        if view=='battle':
            assert state['mode']=='battle' and state['battle']['rules']['screen']=='command'
            assert tuple(asset['identity'] for asset in state['imports'])==BATTLE_IMPORTS
            assert [a['display_name'] for a in state['battle']['actors']]==[
                'Umbreon','Espeon','Zigzagoon','Poochyena','Wes','Rider Willie']
        states[view,variant,aspect,preset,api,host]=state
        images[view,variant,aspect,preset,api,host]=image
        if variant=='dry' and baseline:
            old,reference=load(baseline/view/'clear'/label)
            for key in ('exploration','imports','battle','animation'):
                assert state.get(key)==old.get(key),(view,label,key,'dry gameplay changed')
            for key,value in old['environment'].items():
                assert (state['environment'][key][:12] if key=='uniforms' else state['environment'][key])==value,(label,key)
            error=compare(reference,image)
            assert error['mae_8bit']<.05 and error['changed_over_8_ratio']==0,('dry appearance changed',label,error)
            report['dry_compatibility'][f'{view}/{label}']=error
    for view,aspect,preset,api,host in product(('field','battle'),ASPECTS,PRESETS,APIS,HOSTS):
        key=view,'on',aspect,preset,api,host
        on=states[key]
        for variant in ('off','no-puddles'):
            control=states[view,variant,aspect,preset,api,host]
            for k in ('environment','exploration','imports','battle','animation','precipitation','weather_audio'):
                assert on.get(k)==control.get(k),(view,variant,k,'surface control changed player state')
        report['wet_response'][f'{view}/{aspect}/{preset}/{api}/{host}']=visibility(images[view,'no-puddles',aspect,preset,api,host],images[view,'off',aspect,preset,api,host])
        report['puddle_response'][f'{view}/{aspect}/{preset}/{api}/{host}']=visibility(images[key],images[view,'no-puddles',aspect,preset,api,host],True)
        if view=='battle':
            assert on['environment']==states['field','on',aspect,preset,api,host]['environment'], 'battle reset wetness'
            assert on['weather_audio']['sample_frames']==states['field','on',aspect,preset,api,host]['weather_audio']['sample_frames'], 'battle reset audio phase'
    for variant,aspect,api,host in product(('on','dry'),ASPECTS,APIS,HOSTS):
        state=states['battle',variant,aspect,'noon',api,host]
        width,height=ASPECTS[aspect]
        for actor in state['battle']['actors']:
            day,night=[actor_region(images['battle',variant,aspect,p,api,host],width,height,
                state['battle']['camera'],actor) for p in ('noon','night')]
            check_actor_response(day,night)
            if actor['display_name'] in ('Espeon','Umbreon','Poochyena'):
                report['native_night_response'][f'{variant}/{aspect}/{api}/{host}/{actor["display_name"]}']=check_native_response(day,night,actor['display_name'])
    for view,variant,aspect,preset in product(('field','battle'),('on','off','no-puddles','dry'),ASPECTS,PRESETS):
        reference=images[view,variant,aspect,preset,REFERENCE_API,'runtime']
        for api,host in product(APIS,HOSTS):
            error=compare(reference,images[view,variant,aspect,preset,api,host])
            assert error['mae_8bit']<3.5 and error['changed_over_8_ratio']<.07,(view,variant,aspect,preset,api,host,error)
            report['parity'][f'{view}/{variant}/{aspect}/{preset}/{api}/{host}']=error
    (root/'wet-surface-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS 288 wet/coating/puddle/dry captures, unchanged player state and original API/host parity')


def clock(root):
    report={}
    for api,host in product(APIS,HOSTS):
        path=root/f'16x9-cycle-{api}-{host}.log'
        trace=[r for r in rows(path) if r['phase'] in ('field','battle')]
        assert {r['phase'] for r in trace}=={'field','battle'}
        assert sum(not r['active'] for r in trace)>=120
        assert max(r['surface_wetness'] for r in trace)>.1 and max(r['puddle_amount'] for r in trace)>0
        drying=0
        for previous,current in zip(trace,trace[1:]):
            a,b=previous['weather_audio'],current['weather_audio']
            check_audio_voices(b)
            assert 0<=b['peak']<1
            assert b['source']=='colosseum-rain-dance/v1' and b['queue_mode']=='buffered'
            assert 0<=b['queued_frames']<=8000, 'unbounded playback latency'
            delta=current['precipitation_seconds']-previous['precipitation_seconds']
            assert abs((b['sample_frames']-a['sample_frames'])-delta*48000)<.01,'audio reset/drift'
            if not current['active']:
                assert all(current[k]==previous[k] for k in ('surface_wetness','puddle_amount','precipitation_seconds')),'paused wetness advanced'
                assert not b['active'] and b['peak']==0 and b['queued_frames']==0,'paused audio leaked'
            if current['surface_wetness']<previous['surface_wetness']: drying+=1
        assert drying>30, 'drying was not exercised'
        report[f'{api}/{host}']={'frames':len(trace),'sample_frames':trace[-1]['weather_audio']['sample_frames'],'drying_frames':drying}
    (root/'surface-audio-clock-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS wetness/drying/audio clocks, field/battle return and pause/focus on all APIs/hosts')


def performance(root,apis=APIS):
    report={'gpu_delta_budget_ms':1.5,'cpu_delta_budget_ms':2,'surface':[1920,1080],'apis':list(apis),'captures':{}}
    for preset,api in product(('noon','night'),apis):
        result={};states=[]
        for variant in ('off','on'):
            path=root/f'perf-{variant}'/f'16x9-{preset}-{api}-runtime.log'
            state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'));states.append(state)
            check_surfaces(state,variant)
            assert (state['width'],state['height'])==(1920,1080)
            gpu=[r['gpu_ms'] for r in rows(path) if r['gpu_valid'] and 30<=r['frame']<230]
            timing=rows(path,'[BattlePerformance] ')
            assert not any(r['stage']=='trace-overflow' for r in timing)
            cpu=[r['ms'] for r in timing if r['stage']=='host-frame' and 30<=r['tick']<230]
            result[variant]={'gpu':summarize(gpu),'cpu':summarize(cpu)}
        for key in ('environment','exploration','weather_audio'): assert states[0][key]==states[1][key]
        for kind in ('gpu','cpu'):
            delta=result['on'][kind]['median_ms']-result['off'][kind]['median_ms']
            result[f'{kind}_median_delta_ms']=delta
            assert delta<=report[f'{kind}_delta_budget_ms'],(preset,api,kind,delta)
        report['captures'][f'{preset}/{api}']=result
    (root/'wet-performance-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS matched 1080p wet-surface cost on',','.join(apis))


def audio_capture(path):
    with wave.open(str(path),'rb') as wav:
        assert (wav.getnchannels(),wav.getsampwidth(),wav.getframerate())==(2,2,48000)
        frames=wav.getnframes();samples=array('h',wav.readframes(frames))
    assert frames>=48000*21, 'two loop boundaries not captured'
    rms=math.sqrt(mean((v/32768)**2 for v in samples[4800:]))
    peak=max(abs(v) for v in samples)/32768
    assert .003<rms<.016 and peak<.065,('missing/loud ambience for light rainfall',rms,peak)
    steps=[samples[i]-samples[i-2] for i in range(2,len(samples),2)]
    step_rms=math.sqrt(mean(v*v for v in steps))
    # Adjacent-sample differences emphasize high frequencies independently of volume.
    brightness=step_rms/(32768*rms)
    assert brightness<.30,('excessive broadband rain hiss',brightness)
    left,right=samples[::2],samples[1::2]
    correlation=sum(a*b for a,b in zip(left,right))/math.sqrt(sum(v*v for v in left)*sum(v*v for v in right))
    assert correlation>.2,('incoherent stereo rain',correlation)
    joins=[abs(samples[f*2]-samples[f*2-2]) for f in (480000,960000)]
    assert max(joins)<6*step_rms,'loop splice click'
    result={'frames':frames,'rms':rms,'peak':peak,'loop_join_deltas':joins,'sample_step_rms':step_rms,
            'brightness':brightness,'stereo_correlation':correlation}
    path.with_suffix('.audio-report.json').write_text(json.dumps(result,indent=2)+'\n')
    print('PASS quiet stereo PCM, bounded brightness and two loop joins',path)


def interior(root):
    report={}
    for phase,api,host in product(('entry','returned'),APIS,HOSTS):
        path=root/phase/f'16x9-resolving-{api}-{host}'
        state,_=load(path);a=state['weather_audio'];inside=state['exploration']['interior']['inside']
        check_audio_voices(a)
        assert inside==(phase=='entry') and a['sample_frames']>0
        assert abs(a['rain_gain']-(1-a['shelter'])*.25)<1e-6
        assert abs(a['muffled_gain']-a['shelter']*.09)<1e-6
        assert abs(a['wash_gain']-(1-a['shelter'])*.18)<1e-6
        assert abs(a['muffled_wash_gain']-a['shelter']*.06)<1e-6
        if inside:
            assert a['muffled_gain']>a['rain_gain'],'entry did not muffle rain'
            assert not state.get('environment',{}).get('enabled',False) and state['surfaces']['visible_amount']==state['precipitation']['drops']==0
        else:
            assert a['rain_gain']>a['muffled_gain'],'return did not restore exposure'
            assert state['surfaces']['visible_amount']>0 and state['precipitation']['drops']>0
        trace=[r for r in rows(path.with_suffix('.log')) if r['phase'] in ('field','interior')]
        assert len(trace)>=8
        for previous,current in zip(trace,trace[1:]):
            if previous['phase']!=current['phase']: continue
            dt=(current['weather_audio']['sample_frames']-previous['weather_audio']['sample_frames'])/48000
            target=1 if inside else 0
            expected=target+(previous['weather_audio']['shelter']-target)*math.exp(-dt/.45)
            assert abs(current['weather_audio']['shelter']-expected)<1e-6,'shelter smoothing drift/reset'
            assert current['surface_wetness']>=previous['surface_wetness'] and current['puddle_amount']>=previous['puddle_amount']
        report[f'{phase}/{api}/{host}']={'shelter':a['shelter'],'sample_frames':a['sample_frames'],'visible_water':state['surfaces']['visible_amount']}
    (root/'interior-weather-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS 12 interior/exterior weather suppression, exact shelter blends and retained wetness/audio timelines')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('root',type=Path)
    group=p.add_mutually_exclusive_group(required=True)
    for mode in ('matrix','clock','performance','audio','interior'): group.add_argument('--'+mode,action='store_true')
    p.add_argument('--dry-baseline',type=Path)
    p.add_argument('--apis',nargs='+',choices=APIS,default=APIS);args=p.parse_args()
    if args.matrix: matrix(args.root,args.dry_baseline)
    elif args.clock: clock(args.root)
    elif args.performance: performance(args.root,args.apis)
    elif args.interior: interior(args.root)
    else: audio_capture(args.root)
