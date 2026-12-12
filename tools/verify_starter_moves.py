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
        missed = case['name'].endswith('-miss')
        stat_move = case['move'] in ('growl','tail-whip')
        if stat_move:
            attack = case['move'] == 'growl'
            resolve_tick = 134 if attack else 154
            stage = 'attack_stage' if attack else 'defense_stage'
            first = 2 if case['actor'] < 2 else 0
            assert action['targets'] == [first,first+1], (path,'status targets')
            resolved = rules['action_delay'] >= resolve_tick
            for i,p in enumerate(rules['party']):
                expected = -1 if resolved and not missed and i in action['targets'] else 0
                assert p[stage] == expected and p['hp'] == 400, (path,'incorrect stat change or damage',i,p)
            assert not any(a['damage_reaction'] for a in battle['actors']), (path,'status recoil')
            assert battle['move_effects'][case['move']][1] == 0, (path,'invented target VFX')
            assert battle['camera_subject'] == case['actor'], (path,'caster-only camera')
            assert rules['last_move_succeeded'] == (resolved and not missed), (path,'status success')
            assert rules['party'][case['actor']]['moves'][0]['pp'] == (40 if attack else 30)-int(resolved), (path,'status PP')
            assert (battle['encounter']['audio_voices'] > 0) == (case['count'] > 0), (path,'status audio lifetime')
            if not resolved:
                assert battle['encounter']['audio_peak'] > 0, (path,'silent status effect')
            else:
                assert rules['result_message'], (path,'missing status result')
        if case['move'] == 'swift':
            sequence = action['sequence']
            assert (sequence['attack'], sequence['damage'], sequence['recoil']) == (154, 244, 259), path
            assert action['targets'] == [2, 3], path
            for target in action['targets']:
                assert (rules['party'][target]['hp'] < 400) == (case['phase'] == 1), path
        if case['move'] == 'tackle':
            if not missed:
                impact = {2: 205, 3: 171}[case['actor']]
                assert action['sequence']['attack'] == 72 and action['sequence']['damage'] == impact, path
                assert (rules['action_delay'] >= impact) == (case['phase'] == 1), path
            assert battle['move_effects']['tackle'][0] == 0, (path,'invented Tackle attack effect')
            target = action['target']
            assert target == 1 and action['targets'] == [1], (path,'Tackle hit wrong recipient')
            assert (rules['party'][target]['hp'] < 400) == (case['phase'] == 1 and not missed), path
            if case['phase'] == 1 and not missed:
                assert battle['encounter']['audio_voices'] > 0 and battle['encounter']['audio_peak'] > 0, (path,'silent Tackle')
                assert battle['actors'][target]['damage_reaction'], (path,'missing Tackle recoil')
            else:
                assert not battle['actors'][target]['damage_reaction'], (path,'premature Tackle recoil')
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
        if missed and not stat_move:
            # Failed hits keep the existing fallback shot on the unharmed target.
            assert battle['camera_subject'] == action['target'], (path,'miss camera lost target')
            assert not any(p['phase'] == 1 for p in battle['move_camera_phases']), (path,'miss initialized hit camera')
        elif not group_camera and rules['action_delay'] >= 64:
            recipient = case['move'] in ('helping-hand', 'quick-attack', 'tackle') and rules['action_delay'] >= (
                205 if case['move'] == 'helping-hand' else action['sequence']['damage'] if case['move'] == 'tackle' else quick_cut)
            template = (0 if case['move'] in ('moonlight', 'morning-sun') else
                        (0 if recipient else 1) if case['move'] == 'helping-hand' else
                        (8 if recipient else 2) if case['move'] in ('quick-attack','tackle') else 1)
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
                assert rules['last_move_succeeded'] == (not missed), path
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
            elif stat_move:
                # Zigzagoon's special clip backs away from its standing root.
                # The recovered camera follow records the posed chest offset.
                follow = battle['move_camera_phases'][0]['follow']['current']
                center = [actor['position'][k]+follow[k] for k in range(3)]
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
            if stat_move and rules['action_delay'] >= resolve_tick:
                visible = sum(max(rgb)<180 for rgb in region.get_flattened_data())
                assert visible > 40, (path,'missing status caster',visible)
            elif case['move'] == 'growl':
                # Additive pink waves blend with the bright Outskirt ground;
                # require both the pink and warm lobes of the native burst.
                visible = sum(r > 200 and b > 160 and r > g+10 and b > g+8 for r,g,b in region.get_flattened_data())
                warm = sum(r > 225 and g > 180 and b < g-25 for r,g,b in region.get_flattened_data())
                assert visible > 40 and warm > 40, (path,'missing Growl wave colors',visible,warm)
            elif case['move'] == 'tail-whip':
                visible = sum(b > 150 and b > r+35 and b > g+15 for r,g,b in region.get_flattened_data())
                assert visible > 40, (path,'missing blue Tail Whip ribbons',visible)
            elif case['move'] == 'tackle' and case['count'] == 0:
                visible = sum(max(rgb)<180 for rgb in region.get_flattened_data())
                assert visible > 40, (path,'missing Tackle subject',visible)
            elif case['name'] in ('swift-recoil-start', 'swift-recovery'):
                # Inspect the reaction pose independently from the target flash.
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
            elif case['move'] in ('swift','quick-attack','helping-hand','tackle'):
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
