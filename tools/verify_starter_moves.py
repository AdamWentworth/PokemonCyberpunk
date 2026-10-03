"""Native expected-content and API/host parity for shipped starter definitions."""
import argparse
import json
from itertools import product
from pathlib import Path
from PIL import Image
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, pixels, compare, projected_point
from verify_umbreon_battle import native_chest

parser = argparse.ArgumentParser()
parser.add_argument('root', type=Path)
parser.add_argument('--case')
parser.add_argument('--api')
parser.add_argument('--aspect')
parser.add_argument('--runtime-only', action='store_true')
args = parser.parse_args()
cases = json.loads((args.root / 'cases.json').read_text())
apis = (args.api,) if args.api else APIS
aspects = (args.aspect,) if args.aspect else ASPECTS
hosts = ('runtime',) if args.runtime_only else HOSTS
report = []
for case in cases:
    if args.case and args.case != case['name']:
        continue
    captured = {}
    states = {}
    for aspect, api, host in product(aspects, apis, hosts):
        label = f'{aspect}-resolving-{api}-{host}'
        path = args.root / case['name'] / (label + '.json')
        state = json.loads(path.read_text())
        battle = state['battle']
        rules = battle['rules']
        action = rules['current_action']
        assert state['api'].lower() == api and state['mode'] == 'battle', (path, state['api'])
        assert action['vfx_cue'] == case['move'] and action['actor'] == case['actor'], (path, action)
        assert rules['action_delay'] == case['delay'] + 1, (path, rules['action_delay'])
        if case['move'] in ('moonlight', 'morning-sun'):
            heal_tick = 178 if case['move'] == 'moonlight' else 264
            expected_hp = 899 if rules['action_delay'] >= heal_tick else 400
            assert rules['party'][case['actor']]['hp'] == expected_hp, (path, 'early/late heal')
            elapsed = max(0, rules['action_delay'] - heal_tick) / 60
            display_hp = 400 + 499 * min(1, elapsed)
            assert abs(battle['displayed_hp'][case['actor']] - display_hp) < .01, (path, 'healing count timing')
            assert not any(a.get('damage_reaction') for a in battle['actors']), (path, 'support recoil')
        if case['move'] in ('reflect', 'swift') and case['phase'] == 1:
            group = battle['camera_group']
            assert [a['slot'] for a in group] == action['targets'], (path, 'group camera recipients')
            center = [sum(a['center'][k] for a in group)/len(group) for k in range(3)]
            assert max(abs(a-b) for a,b in zip(center,battle['camera_group_mean'])) < 1e-5, (path, 'unequal camera weighting')
            focus = battle['camera_group_focus']
            assert max(abs(a-b) for a,b in zip(focus,battle['camera']['target'])) < 1e-5, (path, 'camera lost filtered focus')
            if case['move'] == 'reflect':
                assert max(abs(a-b) for a,b in zip(center,focus)) < 1e-5, (path, 'barrier camera unexpectedly filtered')
            # Fit the conservative actor spheres, not just their midpoints.
            width,height = ASPECTS[aspect]
            for actor in group:
                for axis in range(3):
                    for sign in (-1,1):
                        edge = actor['center'][:]
                        edge[axis] += actor['radius'] * sign
                        x,y = projected_point(width,height,battle['camera'],edge)
                        assert 0 < x < width and 0 < y < height, (path, 'clipped paired bounds', actor['slot'])
        quick_cut = 168 if case['actor'] == 0 else 176
        # Rendering must use the recovered per-sequence template, not the
        # actor's previous single descriptor or the authored fallback camera.
        group_camera = case['move'] in ('reflect', 'swift') and case['phase'] == 1
        if not group_camera and rules['action_delay'] >= 64:
            recipient = case['move'] in ('helping-hand', 'quick-attack') and rules['action_delay'] >= (
                205 if case['move'] == 'helping-hand' else quick_cut)
            template = (0 if case['move'] in ('moonlight', 'morning-sun') else
                        (0 if recipient else 1) if case['move'] == 'helping-hand' else
                        (8 if recipient else 2) if case['move'] == 'quick-attack' else 1)
            phases = battle['move_camera_phases']
            active = next((p for p in phases if p['phase'] == int(recipient)), None)
            assert active and active['cue'] == case['move'] and active['template_index'] == template, (
                path, 'missing recovered sequence camera', phases)
            assert active['subject'] == (action['target'] if recipient else case['actor']), (path, 'wrong camera owner')
        if case['phase'] < 0:
            expected_subject = action['targets'][0] if rules['action_delay'] >= quick_cut else case['actor']
            assert battle['camera_subject'] == expected_subject, (path, 'lunge return still on attacker camera')
            assert battle['actor_afterimages'] == case['count'], path
            assert all(rules['party'][target]['hp'] == 400 for target in action['targets']), (path, 'early damage')
            assert battle['move_effects']['quick-attack'][0] == 1, (path, 'attack audio package missing')
            assert battle['encounter']['audio_voices'] > 0 and battle['encounter']['audio_peak'] > 0, (path, 'silent Quick Attack')
            if case['actor'] == 0:
                expected = 'GC_Umbreon_Physical' if rules['action_delay'] < 246 else 'GC_Umbreon_Idle'
                assert battle['actors'][0]['animation'] == expected, path
        else:
            assert battle['move_effects'][case['move']][case['phase']] == case['count'], path
            if case['phase'] == 1:
                assert rules['last_move_succeeded'], path
        width, height = ASPECTS[aspect]
        viewport = state['exploration']['viewport'] if host == 'editor' else [0,0,width,height]
        data = pixels(path.with_suffix('.png'), viewport)
        image = Image.frombytes('RGB', (width,height), data)
        subjects = [case['actor']] if case['phase'] != 1 else action['targets']
        if case['move'] == 'quick-attack' and rules['action_delay'] >= quick_cut:
            subjects = action['targets']
        counts = []
        for subject in subjects:
            actor = battle['actors'][subject]
            center = actor['position'][:]
            center[1] += .8
            # Close source shots aim at the animated chest. A fixed +0.8 point
            # can lie above an otherwise fully visible SV model (Swift caster).
            if actor['animation'].startswith(('GC_Umbreon_', 'GC_Espeon_')):
                center = native_chest(actor['animation'],actor['animation_time'],actor)
            x,y = projected_point(width,height,battle['camera'],center)
            assert 20 < x < width-20 and 20 < y < height-70, (path,subject,x,y)
            radius = round(height * .30)
            region = image.crop((max(0,x-radius),max(155*height/468,y-radius),
                                 min(width,x+radius),min(height*.80,y+radius)))
            if case['move'] == 'swift' and case['phase'] == 0:
                # Expanding caster stars leave the body-centered crop in the
                # recovered close lens. Keep the independent actor projection
                # check above and inspect the world band, excluding the HUD.
                region = image.crop((0, 155*height/468, width, height*.80))
            if case['name'] in ('swift-recoil-start', 'swift-recovery'):
                # The recovered damage stream's first card span starts at
                # 200 ms. This 83 ms pose probe deliberately precedes the flash.
                if case['name'] == 'swift-recoil-start' or actor['damage_duration_seconds'] > 1:
                    assert actor['damage_reaction'], (path,'missing recoil',subject)
                visible = sum(max(rgb) < 110 for rgb in region.get_flattened_data())
                assert visible > 80, (path,'missing recoiling actor',subject,visible)
            elif case['phase'] < 0:
                # Actor and translucent copies must occupy a visible world region.
                visible = sum(max(rgb)-min(rgb) < 70 and max(rgb) < 130 for rgb in region.get_flattened_data())
                assert visible > 80, (path, 'missing actor/trail', visible)
            elif case['move'] == 'reflect':
                visible = sum(g > 180 and b > 180 and g > r+25 for r,g,b in region.get_flattened_data())
                # Each barrier is half the old linear size and the pair is
                # framed together, so its saturated pixel area is smaller.
                assert visible > 20, (path,'missing cyan barrier',visible)
            elif case['move'] in ('swift','quick-attack','helping-hand'):
                visible = sum(r > 225 and g > 180 and b < g-25 for r,g,b in region.get_flattened_data())
                assert visible > 40, (path,'missing golden effect',visible)
            else:
                visible = sum(min(rgb) > 225 for rgb in region.get_flattened_data())
                assert visible > 40, (path,'missing bright effect',visible)
            counts.append(visible)
        captured[aspect,api,host] = data
        states[aspect,api,host] = (rules, battle['camera'], battle['move_effects'], battle['actor_afterimages'])
        report.append(dict(case=case['name'],capture=label,visible_pixels=counts))
    # Existing image limits: never relax them for the new shaders/effects.
    for aspect in aspects:
        base = (aspect,apis[0],hosts[0])
        for api,host in product(apis,hosts):
            key = (aspect,api,host)
            assert states[key] == states[base], (case['name'],key,'state/camera mismatch')
            difference = compare(captured[base],captured[key])
            assert difference['mae_8bit'] <= 1.0 and difference['changed_over_8_ratio'] <= .05, (case['name'],key,difference)
    print('PASS',case['name'],len(captured),'native captures',flush=True)
suffix = '-'.join(filter(None,[args.case,args.api,args.aspect,'runtime' if args.runtime_only else None])) or 'complete'
(args.root / f'report-{suffix}.json').write_text(json.dumps(report,indent=2))
print('PASS',len(report),'starter captures: content, targeting, clocks, camera, APIs and hosts')
