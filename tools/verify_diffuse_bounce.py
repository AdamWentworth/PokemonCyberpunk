"""Public irradiance oracle, native parity and bounded station contribution."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
import numpy as np
from PIL import Image
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize

HOSTS = ('runtime', 'editor')


def load(path):
    state = json.loads(path.read_text(encoding='utf-8-sig'))
    assert state['api'] in APIS and state['requested_api'] == state['api'], path
    pixels = np.asarray(Image.open(path.with_suffix('.png')).convert('RGB'), dtype=np.float64)
    view = state.get('exploration', state.get('state', {})).get('viewport')
    if view:
        x, y, w, h = view
        pixels = pixels[y:y+h, x:x+w]
    trace = rows(path.with_suffix('.log'))
    assert trace and all(r['allocation_failures'] == 0 for r in trace), path
    return state, pixels


def delta(a, b):
    assert a.shape == b.shape, (a.shape, b.shape)
    d = np.abs(a-b)
    return {'mae_255': float(d.mean()), 'max_255': float(d.max()),
            'changed_over_8_ratio': float(np.mean(d > 8)),
            'pixels_over_3': int(np.count_nonzero(d.max(axis=-1) > 3))}


def parity(directory):
    pictures = {}
    for path in directory.glob('16x9-*.json'):
        state, picture = load(path)
        pictures[(state['api'], state['host'])] = picture
    assert set(pictures) == {(a, h) for a in APIS for h in HOSTS}, (directory, pictures.keys())
    report = {}
    for key, image in pictures.items():
        d = delta(pictures[(REFERENCE_API, 'runtime')], image)
        assert d['mae_255'] < 1.5 and d['changed_over_8_ratio'] < .07, (directory, key, d)
        report['/'.join(key)] = d
    return pictures, report


def display(color):
    # Public receiver: neutral linear albedo .45, F0=.04, no other radiance.
    color = np.asarray(color)*.45*.96/np.pi*1.15/.6
    color = np.array([[.59719,.35458,.04823],[.076,.90834,.01566],[.0284,.13383,.83777]]) @ color
    color = (color*(color+.0245786)-.000090537)/(color*(.983729*color+.432951)+.238081)
    color = np.clip(np.array([[1.60475,-.53108,-.07367],[-.10208,1.10813,-.00605],[-.00327,-.07276,1.07602]]) @ color, 0, 1)
    return np.where(color<=.0031308,color*12.92,1.055*color**(1/2.4)-.055)*255


def public(root):
    images, report = {}, {}
    for mode in ('both','off','metal','metal-off'):
        images[mode], report[mode] = parity(root/mode)
    expected = display([1.012,.175,1.2])
    report['expected_both_rgb'] = expected.tolist()
    for key in images['both']:
        both, off = images['both'][key], images['off'][key]
        d = delta(both, off)
        assert d['pixels_over_3'] > 50000, (key, 'missing diffuse response', d)
        actual = np.median(both[-60:].reshape(-1,3), axis=0)
        assert np.max(np.abs(actual-expected)) < 2, (key, actual, expected)
        assert delta(images['metal'][key], images['metal-off'][key])['max_255'] <= 1, (key,'metal diffuse leak')
    for mode in ('pink','blue','blocked','outside'):
        _, picture = load(root/mode/'16x9-night-d3d12-runtime.json')
        if mode in ('blocked','outside'):
            assert delta(picture, images['off'][('d3d12','runtime')])['max_255'] <= 1, (mode,'unwanted bounce')
        else:
            expected = display([1,.015,.2] if mode=='pink' else [.012,.16,1])
            actual = np.median(picture[-60:].reshape(-1,3),axis=0)
            assert np.max(np.abs(actual-expected)) < 2, (mode,actual,expected)
            report[mode]={'expected_rgb':expected.tolist(),'actual_rgb':actual.tolist()}
    return report


def station(root):
    pictures, report = parity(root/'station')
    report['bounce_contribution']={}
    for api in APIS:
        state, off = load(root/'station-off'/f'16x9-night-{api}-runtime.json')
        on_state, on = load(root/'station'/f'16x9-night-{api}-runtime.json')
        assert not state['environment']['diffuse_bounce']['enabled']
        assert on_state['environment']['diffuse_bounce']['enabled']
        assert on_state['environment']['diffuse_bounce']['probes']==32
        for k in ('imports','animation','exploration'):
            assert state[k]==on_state[k], (api,k)
        d=delta(on,off)
        assert d['pixels_over_3']>100 and d['mae_255']<15, (api,d)
        report['bounce_contribution'][api]=d
    return report


def controls(root):
    report={}
    for mode in ('off','pink','blue','both'):
        a, on=load(root/mode/'16x9-night-d3d12-runtime.json')
        b, off=load(root/f'{mode}-off'/'16x9-night-d3d12-runtime.json')
        d=delta(on,off)
        assert a['imports']==b['imports'] and a['exploration']==b['exploration']
        if mode=='off':
            assert d['max_255']==0 and not a['environment']['diffuse_bounce']['enabled'],d
        else:
            assert d['pixels_over_3']>50 and a['environment']['diffuse_bounce']['enabled'],(mode,d)
        report[mode]=d
    return report


def performance(root):
    result={}
    for api in APIS:
        result[api]={}; states=[]
        for mode in ('off','on'):
            path=root/f'performance-{mode}'/f'16x9-night-{api}-runtime.json'
            state,_=load(path)
            assert (state['width'],state['height'])==(1920,1080)
            assert state['environment']['diffuse_bounce']['enabled']==(mode=='on'),(api,mode,'wrong bounce control')
            states.append(state)
            gpu=[r['gpu_ms'] for r in rows(path.with_suffix('.log')) if r['gpu_valid'] and 30<=r['frame']<230]
            host=[r['ms'] for r in rows(path.with_suffix('.log'),'[BattlePerformance] ') if r['stage']=='host-frame' and 30<=r['tick']<230]
            assert len(gpu)==len(host)==200,(api,mode,len(gpu),len(host))
            result[api][mode]={'gpu':summarize(gpu),'host':summarize(host)}
        for key in ('imports','exploration'):
            assert states[0][key]==states[1][key],(api,'mismatched timing content',key)
        for key in ('animation_seconds','sun_direction','exposure','rain_intensity','surface_wetness','puddle_amount','point_lights','rect_lights'):
            assert states[0]['environment'][key]==states[1]['environment'][key],(api,'mismatched timing environment',key)
        for timer in ('gpu','host'):
            result[api][f'{timer}_median_delta_ms']=result[api]['on'][timer]['median_ms']-result[api]['off'][timer]['median_ms']
        result[api]['within_existing_environment_review_limits']=result[api]['gpu_median_delta_ms']<=1.5 and result[api]['host_median_delta_ms']<=2
    return result


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('root',type=Path)
    parser.add_argument('--stage',choices=('public','station','controls','battle','performance'),required=True)
    args=parser.parse_args()
    if args.stage=='public': report=public(args.root/'public')
    elif args.stage=='station': report=station(args.root)
    elif args.stage=='controls': report=controls(args.root/'controls')
    elif args.stage=='battle': _,report=parity(args.root/'battle')
    else: report=performance(args.root)
    (args.root/f'{args.stage}-verification.json').write_text(json.dumps(report,indent=2)+'\n')
    if args.stage=='performance':
        over=[api for api,metrics in report.items() if not metrics['within_existing_environment_review_limits']]
        print('PASS performance data; '+('REVIEW incremental cost: '+', '.join(over) if over else 'within review limits'))
    else:
        print('PASS',args.stage)
