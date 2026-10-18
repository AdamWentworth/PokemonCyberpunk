"""Expected-content oracle for the native Outskirt narrative matrix."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
import math
from pathlib import Path
from PIL import Image, ImageStat


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--phase', required=True)
    parser.add_argument('--aspect', default='16x9')
    parser.add_argument('--apis', nargs='+', default=APIS)
    parser.add_argument('--hosts', nargs='+', default=['runtime', 'editor'])
    args = parser.parse_args()
    expected = {'spawn':'awaiting-approach', 'approach':'awaiting-approach', 'rearmed':'awaiting-approach', 'exit-stride':'leave-stand', 'exit': 'leave-stand', 'exit-trudly': 'leave-stand', 'replay': 'leave-stand', 'skip': 'complete', 'dialogue': 'folly-dialogue', 'trudly': 'trudly-dialogue',
                'boarding': 'board-truck', 'seated': 'board-truck', 'departure': 'drive-away',
                'pivot':'return-to-wes','pivot-end':'return-to-wes',
                'complete': 'complete', 'menu': 'complete', 'battle': 'complete'}
    records = []
    for api in args.apis:
        for host in args.hosts:
            base = args.directory / f'{args.aspect}-resolving-{api}-{host}'
            state = json.loads(base.with_suffix('.json').read_text(encoding='utf-8-sig'))
            story = state['exploration']['story']
            assert state['api'] == api and state['host'] == host, (api, host, state['api'])
            assert story['step'] == expected[args.phase], (base, story)
            assert story['play_count'] == (0 if args.phase in ('spawn','approach') else 2 if args.phase == 'replay' else 1), (base, story)
            assert story['skipped'] == (args.phase == 'skip'), (base, story)
            assert story['active'] == (args.phase not in ('complete', 'menu', 'battle', 'skip', 'spawn', 'approach', 'rearmed'))
            assert state['mode'] == ('battle' if args.phase == 'battle' else 'overworld'), base
            if args.phase in ('spawn','approach','rearmed'):
                assert story['pending'] and not story['completed'] and not story['text'], base
                assert story['actors'][0]['visible'] and not any(a['visible'] for a in story['actors'][1:]), base
                assert state['exploration']['input']['enabled'], base
                assert state['exploration']['field_menu']['screen'] == '', base
                if args.phase == 'approach':
                    assert state['exploration']['player'][2] < 7, base
                assert state['exploration']['player'][2] > 5, base
            if story['active']:
                assert len(story['actors']) == 3 and not state['exploration']['can_interact'], base
                assert all(abs(a-b)<1e-5 for a,b in zip(state['exploration']['player'], story['start_position'])), base
                imports = {a['actor']: a for a in state['imports'] if 'actor' in a}
                assert set(imports) == {'truck', 'folly', 'trudly'}, base
                assert imports['truck']['clips'] == 15 and imports['folly']['clips'] == 22 and imports['trudly']['clips'] == 20
                if story['camera_return']:
                    assert not any(a['visible'] for a in story['actors']) and not story['text'], base
                    assert state['exploration']['field_menu']['screen']=='', base
                    assert state['exploration']['input']['applied_move']==[0,0], base
                    camera=state['exploration']['camera']; eye=camera['position']
                    player=state['exploration']['player']; pivot=[player[0],player[1]+.45,player[2]]
                    end=[pivot[0],pivot[1]+7*math.sin(.48),pivot[2]+7*math.cos(.48)]
                    t=story['step_tick']/60
                    start_yaw=math.atan2(-11.8-pivot[0],10.002-pivot[2])
                    actual_yaw=math.atan2(eye[0]-pivot[0],eye[2]-pivot[2])
                    assert 0<t<1 and abs(actual_yaw/start_yaw-(1-t))<.0001, (base,eye,t)
                    assert eye[1]>1.389 and eye[1]<end[1], (base,eye)
                    if args.phase=='pivot':
                        assert math.dist(eye,end)>3 and math.dist(eye,[-11.8,1.389,10.002])>3, base
                    else:
                        assert math.dist(eye,end)<.5, (base,eye,end)
                else:
                    camera = [-8.049,.584,1.566] if story['step'] == 'leave-stand' else (
                        [-1.263,3.647,-5.409] if 'dialogue' in story['step'] else [-11.8,1.389,10.002])
                    assert all(abs(a-b)<1e-4 for a,b in zip(state['exploration']['camera']['position'], camera)), base
            if args.phase=='complete':
                field=state['exploration']; pivot=[field['player'][0],field['player'][1]+.45,field['player'][2]]
                end=[pivot[0],pivot[1]+7*math.sin(.48),pivot[2]+7*math.cos(.48)]
                assert not story['camera_return'] and not story['actors'] and not story['pending'], base
                assert math.dist(field['camera']['position'],end)<.0001, (base,field['camera'])
                assert field['input']['enabled'] and field['field_menu']['screen']=='', base
            if args.phase in ('dialogue', 'trudly'):
                assert story['waiting'] and len(story['text']) > 50, (base, story)
                assert story['page'] == (1 if args.phase == 'trudly' else 0), base
            if args.phase in ('seated', 'departure'):
                assert all(a['attached'] for a in story['actors'] if a['id'] != 'truck'), base
            if args.phase == 'departure':
                rendered = {a['id']: a for a in state['animation']['story_actors']}
                assert rendered['truck']['anchor'][0] < -4, (base, rendered)
                assert all(abs(rendered[a]['anchor'][0] - rendered['truck']['anchor'][0]) < 2
                           for a in ('folly', 'trudly')), (base, rendered)
            if args.phase == 'menu':
                assert state['exploration']['field_menu']['screen'] == 'root', base
            if args.phase == 'battle':
                assert state['encounter_count'] == 1 and state['battle']['rules']['screen'] == 'command', base
            image = Image.open(base.with_suffix('.png')).convert('RGB')
            assert min(image.size) >= 288 and max(ImageStat.Stat(image).stddev) > 20, base
            records.append({'api': api, 'host': host, 'step': story['step'], 'tick': story['step_tick'],
                            'size': image.size, 'path': str(base)})
    (args.directory / f'report-{args.aspect}-{"-".join(args.apis)}-{"-".join(args.hosts)}.json').write_text(
        json.dumps({'phase': args.phase, 'captures': records}, indent=2)+'\n')
    print(f'PASS {args.phase}: {len(records)} expected-content captures')


if __name__ == '__main__':
    main()
