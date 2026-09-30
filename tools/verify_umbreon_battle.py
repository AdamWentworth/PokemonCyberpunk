"""Check Umbreon playback, full recoil, native chest following and rendered parity."""
import argparse
import json
import math
import struct
from functools import lru_cache
from itertools import product
from pathlib import Path

from PIL import Image
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels, projected_point
from verify_outskirt_battle_rules import bite_attack_visible_pixels


@lru_cache
def native_model():
    path = Path(__file__).resolve().parent.parent/'assets/models/0197_Umbreon_SV_Colosseum.phmodel'
    model = json.loads(path.read_text())
    return model, (path.parent/model['payload']['file']).read_bytes()


def native_chest(name, seconds, actor):
    model, data = native_model()
    clip = next(c for c in model['animations'] if c['name'] == name)
    seconds = seconds % clip['duration_seconds'] if clip['loop'] else min(seconds, clip['duration_seconds'])
    frame = seconds*clip['frame_rate']
    low, high = int(frame), min(int(frame)+1, clip['frame_count']-1)
    fraction = frame-low
    worlds = []
    for bone, track in zip(model['skeleton']['bones'], clip['tracks']):
        values = {}
        for channel in ('translation', 'rotation', 'scale'):
            view = track[channel]
            count = view['components']
            a = struct.unpack_from('<'+'f'*count, data, view['offset_bytes']+low*count*4)
            b = struct.unpack_from('<'+'f'*count, data, view['offset_bytes']+high*count*4)
            values[channel] = [x*(1-fraction)+y*fraction for x,y in zip(a,b)]
        length = math.sqrt(sum(v*v for v in values['rotation']))
        x,y,z,w = [v/length for v in values['rotation']]
        rotation = [[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],
                    [2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],
                    [2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]]
        local = [[rotation[i][j]*values['scale'][j] for j in range(3)]+
                 [values['translation'][i]] for i in range(3)]+[[0,0,0,1]]
        if bone['parent'] >= 0:
            parent = worlds[bone['parent']]
            worlds.append([[sum(parent[i][k]*local[k][j] for k in range(4))
                            for j in range(4)] for i in range(4)])
        else:
            worlds.append(local)
        if bone['name'] == 'spine_02':
            # The current provider fits the largest bind-bound extent to 0.8
            # and raises this ground-zero model to its 0.0025 support plane.
            extent = max(b-a for a,b in zip(model['model']['bounds_minimum'],
                                            model['model']['bounds_maximum']))
            point = [worlds[-1][i][3]*actor['scale']*.8/extent for i in range(3)]
            point[1] += .0025
            sine, cosine = math.sin(actor['yaw_radians']), math.cos(actor['yaw_radians'])
            rotated = [cosine*point[0]+sine*point[2], point[1], -sine*point[0]+cosine*point[2]]
            return [a+b for a,b in zip(actor['position'],rotated)]
    raise AssertionError('Missing native chest')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    for name in ('case', 'api', 'aspect'):
        parser.add_argument('--'+name)
    parser.add_argument('--runtime-only', action='store_true')
    args = parser.parse_args()
    apis = (args.api,) if args.api else APIS
    aspects = (args.aspect,) if args.aspect else ASPECTS
    hosts = ('runtime',) if args.runtime_only else HOSTS
    report = []
    for case in json.loads((args.root/'cases.json').read_text()):
        if args.case and args.case != case['name']:
            continue
        captures, states = {}, {}
        for aspect, api, host in product(aspects, apis, hosts):
            label = f'{aspect}-resolving-{api}-{host}'
            path = args.root/case['name']/(label+'.json')
            capture = json.loads(path.read_text())
            state = capture['battle']
            rules = state['rules']
            actor = state['actors'][0]
            action = rules['current_action']
            delay = case['delay']
            handoff = case['name'] == 'damage-handoff'
            assert rules['action_delay'] == (1 if handoff else delay), (path, rules['action_delay'])
            assert rules['screen'] == 'resolving' and actor['presentation'] == 'native-phlo', path
            assert '0197_Umbreon_SV_Colosseum' in actor['model'], path
            assert abs(actor['damage_duration_seconds']-149/30) < 1e-5, path
            assert actor['reaction_playback_rate'] == 1, path
            if case['incoming']:
                assert rules['party'][0]['hp'] == 394 and rules['party'][3]['moves'][0]['pp'] == 24, path
                assert action['actor'] == (0 if handoff else 3), path
                reacting = 181 <= delay < 479
                expected = 'GC_Umbreon_Damage' if reacting else 'GC_Umbreon_Idle'
                assert actor['animation'] == expected and actor['damage_reaction'] == reacting, path
                if reacting:
                    assert abs(actor['animation_time']-(delay-181)/60) < 1e-5, path
                if not handoff:
                    assert action['target'] == 0 and rules['minimum_action_completion_tick'] == 480, path
                    assert (state['camera_mode'], state['camera_subject']) == ('impact', 0), path
            else:
                assert action['actor'] == 0 and action['vfx_cue'] == 'bite', path
                assert actor['animation'] == ('GC_Umbreon_Physical' if delay < 161 else 'GC_Umbreon_Idle'), path
                if delay < 161:
                    assert abs(actor['animation_time']-(delay-56)/60) < 1e-5, path
                assert state['camera_subject'] == (0 if delay < 161 else 2), path
            # Independently sample the native tracks at the latest 30-Hz callback.
            if state['camera_subject'] == 0 and not handoff:
                shot = state['move_camera_phases'][-1]
                callback_delay = delay-(delay-shot['start_delay']) % 2
                if case['incoming'] and callback_delay < 479:
                    name, seconds = 'GC_Umbreon_Damage', (callback_delay-181)/60
                elif not case['incoming']:
                    name, seconds = 'GC_Umbreon_Physical', (callback_delay-56)/60
                else:
                    name, seconds = 'GC_Umbreon_Idle', (state['tick']-delay+callback_delay)/60
                expected = [a-b for a,b in zip(native_chest(name, seconds, actor), actor['position'])]
                assert math.dist(expected, shot['follow']['end']) < .0002, (path, expected, shot['follow']['end'])
            width, height = ASPECTS[aspect]
            viewport = capture['exploration']['viewport'] if host == 'editor' else [0,0,width,height]
            data = pixels(path.with_suffix('.png'), viewport)
            if case['name'] == 'bite-lunge':
                assert bite_attack_visible_pixels(data,width,height) > 250, path
                assert bite_attack_visible_pixels(data,width,height,lower=True) > 250, path
            center = native_chest(actor['animation'], actor['animation_time'], actor)
            # The target shot deliberately leaves the attacker out of view.
            dark = None
            if case['name'] != 'bite-reset':
                x,y = projected_point(width, height, state['camera'], center)
                assert 0 <= x < width and 0 <= y < height, (path, 'Umbreon offscreen')
                radius = round(width*.10)
                region = Image.frombytes('RGB',(width,height),data).crop(
                    (max(0,x-radius),max(0,y-radius),min(width,x+radius),min(height,y+radius)))
                dark = sum(max(rgb)<110 for rgb in region.get_flattened_data())
                assert dark > 40, (path, 'missing Umbreon pixels', dark)
                if case['name'] == 'bite-lunge':
                    # This shot looks across the lunge: visible lower jaws must
                    # stay ahead of the chest instead of behind its old origin.
                    jaw_x = []
                    for row in range(int(height*.46),int(height*.72)):
                        for column in range(int(width*.25),int(width*.75)):
                            offset = (row*width+column)*3
                            r,g,b = data[offset:offset+3]
                            if b > r+5 and r > g+10 and b > g+30 and r > 95:
                                jaw_x.append(column)
                    assert jaw_x and x < sum(jaw_x)/len(jaw_x) < x+width*.25, (path, 'jaws behind lunge')
            key = aspect,api,host
            captures[key], states[key] = data,state
            report.append(dict(case=case['name'],capture=label,dark_pixels=dark))
        for aspect in aspects:
            ref = aspect,apis[0],hosts[0]
            for api,host in product(apis,hosts):
                key = aspect,api,host
                for field in ('rules','actors','camera','move_camera_random','move_effects'):
                    assert states[key][field] == states[ref][field], (case['name'],key,field)
                delta = compare(captures[ref],captures[key])
                assert delta['mae_8bit'] <= 1 and delta['changed_over_8_ratio'] <= .05, (case['name'],key,delta)
    (args.root/'report.json').write_text(json.dumps(dict(passed=True,captures=report),indent=2)+'\n')
    print(f'PASS {len(report)} Umbreon battle captures')


if __name__ == '__main__':
    main()
