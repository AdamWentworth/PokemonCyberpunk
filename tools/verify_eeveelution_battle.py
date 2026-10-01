"""Native retarget selection/timing, expected model pixels and API/host parity."""
import argparse
import json
from itertools import product
from pathlib import Path
from PIL import Image
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, pixels, compare
from verify_umbreon_battle import native_chest
import math

p = argparse.ArgumentParser()
p.add_argument('root',type=Path)
p.add_argument('--case')
p.add_argument('--api')
p.add_argument('--runtime-only',action='store_true')
args = p.parse_args()
apis = (args.api,) if args.api else APIS
hosts = ('runtime',) if args.runtime_only else HOSTS
report = []
for case in json.loads((args.root/'cases.json').read_text()):
    if args.case and args.case != case['name']: continue
    captures, states = {}, {}
    for aspect,api,host in product(ASPECTS,apis,hosts):
        path = args.root/case['name']/f'{aspect}-resolving-{api}-{host}.json'
        capture = json.loads(path.read_text(encoding='utf-8-sig'))
        state = capture['battle']; rules = state['rules']
        actor = state['actors'][case['target']]
        assert rules['action_delay'] == case['delay'], (path,'action time')
        assert rules['current_action']['actor'] == case['actor'], (path,'caster')
        assert rules['current_action']['vfx_cue'] == case['move'], (path,'move')
        assert actor['animation'] == case['animation'], (path,'wrong motion',actor['animation'])
        assert actor['presentation'] == 'native-phlo' and 'SV_Colosseum' in actor['model'], path
        incoming = case['actor'] == 3
        start = 181 if incoming else 54 if case['move']=='confusion' else 32
        assert abs(actor['animation_time']-(case['delay']-start)/60) < 1e-4, (path,'clip time')
        if state['camera_subject'] == case['target'] and not state['camera_group'] and state['move_camera_phases']:
            phase = state['move_camera_phases'][-1]
            callback = case['delay']-(case['delay']-phase['start_delay']) % 2
            expected = [a-b for a,b in zip(native_chest(case['animation'],
                (callback-start)/60, actor), actor['position'])]
            assert math.dist(expected, phase['follow']['end']) < .0002, (path,'native chest follow',expected,phase['follow']['end'])
        if incoming:
            assert actor['damage_reaction'] and state['camera_subject']==case['target'], (path,'lost reaction')
            hp = rules['party'][case['target']]['hp']
            assert (hp==0) == case['faint'], (path,'faint state')
            duration = actor['faint_duration_seconds'] if case['faint'] else actor['damage_duration_seconds']
            assert rules['minimum_action_completion_tick'] >= start+duration*60, (path,'truncated reaction')
        width,height = ASPECTS[aspect]
        viewport = capture['exploration']['viewport'] if host=='editor' else [0,0,width,height]
        data = pixels(path.with_suffix('.png'),viewport)
        image = Image.frombytes('RGB',(width,height),data)
        region = image.crop((width*.28,height*.28,width*.85,height*.90))
        if case['target']==1:
            visible = sum(r>g+12 and b>g+10 and r>100 for r,g,b in region.get_flattened_data())
        else:
            visible = sum(max(r,g,b)<110 for r,g,b in region.get_flattened_data())
        assert visible>35,(path,'retarget body missing',visible)
        captures[aspect,api,host] = data
        states[aspect,api,host] = state
        report.append(dict(case=case['name'],aspect=aspect,api=api,host=host,visible_pixels=visible,
                           animation=actor['animation'],seconds=actor['animation_time']))
    for aspect in ASPECTS:
        baseline = captures[aspect,apis[0],hosts[0]]
        for api,host in product(apis,hosts):
            difference = compare(baseline,captures[aspect,api,host])
            assert difference['mae_8bit']<1 and difference['changed_over_8_ratio']<.02,(case['name'],api,host,difference)
            reference = states[aspect,apis[0],hosts[0]]
            for key in ('camera','camera_subject','actors','rules','move_camera_random'):
                assert states[aspect,api,host][key]==reference[key],(case['name'],api,host,key)
    print('PASS',case['name'],len(captures),'native captures',flush=True)
assert report, 'No captures checked'
(args.root/('report-'+(args.case or 'all')+'.json')).write_text(json.dumps(report,indent=2)+'\n')
print('PASS',len(report),'Eeveelution captures')
