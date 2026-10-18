"""Expected-content and renderer parity checks for the detailed station."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from verify_outskirt_encounter import compare, pixels
from verify_sky_weather_clock import log_text, rows

parser=argparse.ArgumentParser()
parser.add_argument('root',type=Path)
parser.add_argument('export',type=Path)
parser.add_argument('--only-renderer',choices=APIS)
parser.add_argument('--only-host',choices=('runtime','editor'))
groups=('day-field','sunset-field','night-field','rain-field','day-battle','night-battle','rain-battle')
parser.add_argument('--groups',nargs='+',choices=groups,default=groups)
args=parser.parse_args()
expected_captures={(api,host) for api in ([args.only_renderer] if args.only_renderer else APIS)
                   for host in ([args.only_host] if args.only_host else ('runtime','editor'))}
manifest=json.loads((args.export/'manifest.json').read_text())
profile=json.loads((args.export/'profile.json').read_text())
expected={f['id']:f for f in profile['fixtures']}
reports=[]
for group in args.groups:
    captures=sorted((args.root/group).glob('16x9-*-*-*.json'),key=lambda p:(f'{REFERENCE_API}-runtime' not in p.stem,p.name))
    assert captures, f'Missing group {group}'
    reference=None
    observed=set()
    for path in captures:
        state=json.loads(path.read_text(encoding='utf-8-sig'))
        observed.add((state['api'],state['host']))
        assert state['schema']=='phlosion-outskirt-encounter-v1',path
        assert state['mode']==('battle' if group.endswith('battle') else 'overworld'),path
        assert state['imports'][0]['identity']==manifest['geometry_identity'],path
        assert state['precipitation']['environment_profile']=='outskirt-station-v01',path
        assert state['surfaces']['shelters']==len(profile['shelter_bounds']) and state['surfaces']['puddles']==len(profile['puddles']),path
        assert state['surfaces']['rejected_puddles']==0,path
        fixtures={f['id']:f for f in state['environment']['fixtures']}
        assert fixtures.keys()==expected.keys(),path
        for key,record in fixtures.items():
            source=expected[key]
            assert 0<=record['gain']<=1,path
            if source['condition']=='dead': assert record['emission']==[0,0,0],(path,key)
            for c,actual in zip(source['color'],record['emission']):
                assert abs(actual-c*source['emission']*record['gain'])<1e-5,(path,key)
        assert fixtures['main-sign']['gain']>0 and fixtures['screen-p1']['emission'][2]>0,path
        assert not state['exploration']['camera']['obstructed'],path
        if group.startswith('rain'):
            assert state['environment']['rain_intensity']>.9,path
            assert state['surfaces']['visible_amount']>.1,path
        trace=rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures']==0 for r in trace),path
        assert not any(s in log_text(path.with_suffix('.log')) for s in ('VUID-','Validation Error','DEVICE_REMOVED')),path
        view=state['battle'] if state['mode']=='battle' else state['exploration']
        picture=pixels(path.with_suffix('.png'),view['viewport'])
        if reference is None: reference=picture
        difference=compare(reference,picture)
        assert difference['mae_8bit']<3.5 and difference['changed_over_8_ratio']<.07,(path,difference)
        reports.append(dict(capture=str(path.relative_to(args.root)),api=state['api'],host=state['host'],parity=difference))
    assert expected_captures<=observed, (group,'missing captures',expected_captures-observed)
(args.root/'content-verification.json').write_text(json.dumps(dict(status='pass',captures=reports),indent=2)+'\n')
print(f'PASS detailed station: {len(reports)} captures, geometry, fixtures, weather, shelters, renderer parity')
