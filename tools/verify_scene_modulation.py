"""Paired opt-in/off arena pixels, actor/HUD preservation and lifecycle gates."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from PIL import Image
from verify_outskirt_encounter import APIS, HOSTS, pixels, compare

parser=argparse.ArgumentParser()
parser.add_argument('root',type=Path)
parser.add_argument('--case')
args=parser.parse_args()
cases=json.loads((args.root/'cases.json').read_text())
report=[]
images={}
for case in cases:
    if args.case and case['label'] != args.case: continue
    apis=APIS if case['label']=='peak' else (REFERENCE_API,)
    for api in apis:
        for host in HOSTS:
            path=args.root/case['name']/f'16x9-resolving-{api}-{host}.json'
            state=json.loads(path.read_text())
            assert state['api'].lower()==api and state['host']==host and state['mode']=='battle',path
            battle=state['battle']; rules=battle['rules']; env=battle['move_environment']
            assert env['enabled']==case['enabled'],(path,env)
            active=case['enabled'] and case['label'] not in ('release','miss','reset')
            coefficient={'peak':58,'ramp':93,'handoff':58,'recovery':99}.get(case['label'],128)
            expected=coefficient/128 if active else 1
            assert env['active']==active and env['multiplier']==[expected]*3,(path,env)
            if case['label']=='reset':
                assert rules['screen']=='command' and not rules['current_action'],(path,rules)
            else:
                assert rules['action_delay']==case['tick'],(path,rules['action_delay'])
                assert rules['current_action']['vfx_cue']=='bite' and rules['current_action']['actor']==0,path
                if case['label']=='miss': assert not rules['last_move_succeeded'],path
                if case['label'] in ('peak','ramp','recovery','release'):
                    assert battle['move_effects']['bite']==[0,0],(path,'particle coupling')
            crop=state['exploration']['viewport'] if host=='editor' else [0,0,832,468]
            data=pixels(path.with_suffix('.png'),crop)
            images[(case['label'],case['enabled'],api,host)]=(data,battle)
            report.append(dict(case=case['name'],api=api,host=host,environment=env))

for label in dict.fromkeys(c['label'] for c in cases):
    if args.case and label != args.case: continue
    for api in (APIS if label=='peak' else (REFERENCE_API,)):
        for host in HOSTS:
            on,onstate=images[(label,True,api,host)]
            off,offstate=images[(label,False,api,host)]
            assert onstate['camera']==offstate['camera'],(label,api,host,'pair camera mismatch')
            a,b=(Image.frombytes('RGB',(832,468),data) for data in (on,off))
            # Opaque status plate, text and portrait are outside the arena draw.
            for hud in ((50,58,190,97),(206,62,236,92)):
                assert a.crop(hud).tobytes()==b.crop(hud).tobytes(),(label,api,host,'HUD tinted')
            if label in ('release','miss','reset'):
                assert compare(on,off)['mae_8bit'] < .1,(label,api,host,'override not released')
            elif label=='peak':
                # This source shot frames Umbreon's head/body here. Require an
                # unchanged dense foreground population, not just equal black sky.
                actor=(398,213,448,288)
                pairs=list(zip(a.crop(actor).get_flattened_data(),b.crop(actor).get_flattened_data()))
                stable=sum(x==y and max(y)<110 and max(y)>10 for x,y in pairs)
                assert stable>800,(label,api,host,'actor tinted/missing',stable)
                # Empty arena floor below the actors must visibly darken.
                floor=(500,310,800,345)
                first=list(a.crop(floor).get_flattened_data()); second=list(b.crop(floor).get_flattened_data())
                ratio=sum(sum(p) for p in first)/sum(sum(p) for p in second)
                assert .4<ratio<.8,(label,api,host,'arena not darkened',ratio)
        reference=images[(label,True,api,'runtime')][0]
        parity=compare(reference,images[(label,True,api,'editor')][0])
        assert parity['mae_8bit']<1 and parity['changed_over_8_ratio']<.01,(label,api,parity)
    if label=='peak':
        for api in APIS[1:]:
            parity=compare(images[(label,True,REFERENCE_API,'runtime')][0],images[(label,True,api,'runtime')][0])
            assert parity['mae_8bit']<1 and parity['changed_over_8_ratio']<.01,(api,parity)

(args.root/f'report-{args.case or "all"}.json').write_text(json.dumps(report,indent=2))
print(f'PASS {len(report)} environment captures: exact phase/state, opt-in, arena scope and parity')
