"""Independent perspective-light ray/box checks and native backend parity."""
import json
import statistics
import sys
from itertools import product
from pathlib import Path

from verify_directional_shadows import ray_box
from verify_outskirt_encounter import compare
from verify_sky_weather_geometry import APIS, HOSTS, capture, project


def probes(state, on, off, shift=0, expected=True):
    camera = state['state']['camera']
    eye = camera['position']
    player = state['state']['player'][:]
    player[0] += shift
    box = ((player[0]-.9, 0, player[2]-.9), (player[0]+.9, 2.5, player[2]+.9))
    # Independently derive the representative virtual apex from the 150-degree
    # projection and the public light's 0.6 m half extent.
    source = (4, 6 + .6 / 3.7320508, 4)
    shaded, clear = [], []
    for ix, iz in product(range(61), repeat=2):
        point = (player[0]-4.5+ix*.15, .003, player[2]-4.5+iz*.15)
        if abs(point[0]-player[0]) < 1.1 and abs(point[2]-player[2]) < 1.1:
            continue
        if ray_box(point, tuple(e-p for e,p in zip(eye,point)), box, padding=.1):
            continue
        try:
            x,y = (round(v) for v in project(tuple(p-e for p,e in zip(point,eye)), camera, on.size))
        except AssertionError:
            continue
        if not (3 <= x < on.width-3 and 3 <= y < on.height-3):
            continue
        a = list(on.crop((x-1,y-1,x+2,y+2)).get_flattened_data())
        b = list(off.crop((x-1,y-1,x+2,y+2)).get_flattened_data())
        change = statistics.median(sum(q)-sum(p) for p,q in zip(a,b))/3
        direction = tuple(l-p for l,p in zip(source,point))
        if ray_box(point,direction,box,padding=-.12):
            shaded.append(change)
        elif not ray_box(point,direction,box,padding=.18):
            clear.append(abs(change))
    assert len(shaded) >= 20 and len(clear) >= 20, (len(shaded),len(clear))
    result = dict(shadow_samples=len(shaded), clear_samples=len(clear),
        median_shadow_reduction=statistics.median(shaded), mean_shadow_reduction=statistics.mean(shaded),
        clear_median_change=statistics.median(clear))
    if expected is True:
        assert result['median_shadow_reduction'] > 10, ('missing blocker shadow',result)
    elif expected is False:
        assert abs(result['median_shadow_reduction']) < 1, ('disabled caster/receiver still shadows',result)
    assert result['clear_median_change'] < 1, ('unoccluded ground changed',result)
    return result


def verify(root):
    report = dict(probes={},parity={},policies={})
    reference = None
    for api,host in product(APIS,HOSTS):
        label = f'16x9-noon-{api}-{host}'
        state,on = capture(root,'probe-on',label)
        off_state,off = capture(root,'probe-off',label)
        assert state['state'] == off_state['state'], 'gameplay changed'
        report['probes'][f'{api}/{host}'] = probes(state,on,off)
        if reference is None:
            reference = on
        parity = compare(reference.tobytes(),on.tobytes())
        assert parity['mae_8bit'] < 1.5 and parity['changed_over_8_ratio'] < .07, (label,parity)
        report['parity'][f'{api}/{host}'] = parity
        if (root/'policy-masked'/f'{label}.json').exists():
            policies = {}
            for mode in ('caster-off','receiver-off','blend','unlit','skinned','masked'):
                current,image = capture(root,f'policy-{mode}',label)
                control = capture(root,'policy-skinned-off',label)[1] if mode=='skinned' else off
                # Skin translation is in mesh space, then scaled by the 0.9 m model half extent.
                policies[mode] = probes(current,image,control, shift=1.5*.9 if mode=='skinned' else 0,
                    expected=True if mode=='skinned' else None if mode=='masked' else False)
            masked=policies['masked']['mean_shadow_reduction']
            assert 2 < masked < report['probes'][f'{api}/{host}']['mean_shadow_reduction']-2, policies
            report['policies'][f'{api}/{host}'] = policies
    report['status'] = 'pass'
    (root/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS local light ray/box occlusion and API/host parity; policy cases:',len(report['policies']))


if __name__=='__main__':
    verify(Path(sys.argv[1]))
