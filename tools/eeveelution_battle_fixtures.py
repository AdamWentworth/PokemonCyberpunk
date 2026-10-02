"""Exercise the shipped retargets, including long incoming recoil/faint clips."""
import copy
import json
import sys
from pathlib import Path

root, output = map(Path,sys.argv[1:])
output.mkdir(parents=True,exist_ok=True)
shipped = json.loads((root/'config/scenes/outskirt_willie_battle_rules.json').read_text())
moves = {m['name']:m for p in shipped['pokemon'][:2] for m in p['moves']}
entry = json.loads((root/'tests/outskirt_battle_rules_replay.json').read_text())['events'][:6]
cases = []
for name, move, actor, target, delay, expected, faint in [
    ('umbreon-moonlight-motion','Moonlight',0,0,92,'GC_Umbreon_Special_B',False),
    ('umbreon-helping-motion','Helping Hand',0,0,124,'GC_Umbreon_Special_A',False),
    ('espeon-confusion-motion','Confusion',1,1,154,'GC_Espeon_Attack',False),
    ('espeon-morning-motion','Morning Sun',1,1,194,'GC_Espeon_Attack',False),
    ('espeon-gem-pulse','Morning Sun',1,1,186,'GC_Espeon_Attack',False),
    ('espeon-attack-plant','Morning Sun',1,1,236,'GC_Espeon_Attack',False),
    ('espeon-reflect-motion','Reflect',1,1,154,'GC_Espeon_Attack',False),
    ('espeon-swift-motion','Swift',1,1,124,'GC_Espeon_Attack',False),
    ('espeon-damage','Bite',3,1,211,'GC_Espeon_Damage',False),
    ('espeon-damage-knee','Bite',3,1,194,'GC_Espeon_Damage',False),
    ('espeon-damage-recovery','Bite',3,1,323,'GC_Espeon_Damage',False),
    ('espeon-damage-last','Bite',3,1,356,'GC_Espeon_Damage',False),
    ('espeon-faint','Bite',3,1,381,'GC_Espeon_Faint',True),
    ('espeon-faint-last','Bite',3,1,428,'GC_Espeon_Faint',True),
    ('umbreon-faint','Bite',3,0,421,'GC_Umbreon_Faint',True),
    ('umbreon-faint-last','Bite',3,0,460,'GC_Umbreon_Faint',True),
]:
    config = copy.deepcopy(shipped)
    for p in config['pokemon']:
        p.update(max_hp=999,hp=400,speed=1)
        p['moves'] = [dict(name='Wait',type='normal',category='physical',power=1,accuracy=100,pp=99,priority=-6)]
    config['pokemon'][actor]['moves'] = [moves[move]]
    config['pokemon'][actor]['speed'] = 999
    if actor == 3:
        config['pokemon'][1-target]['hp'] = 0
        if faint: config['pokemon'][target]['hp'] = 1
    rules = output/f'{name}-rules.json'
    rules.write_text(json.dumps(config,indent=2))
    keys = ['Return']*3 if actor==3 else []
    if actor != 3:
        for player in range(2):
            keys += ['Return','Return']
            if player != actor or move == 'Confusion': keys += ['Return']
    events = copy.deepcopy(entry)
    for key in keys:
        events += [dict(frame=55,type='key',key=key,down=True),dict(frame=55,type='key',key=key,down=False)]
    replay = output/f'{name}-replay.json'
    replay.write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1',events=events)))
    cases.append(dict(name=name,move=move.lower().replace(' ','-'),actor=actor,target=target,
        delay=delay,frame=54+delay,animation=expected,faint=faint,rules=str(rules),replay=str(replay)))
(output/'cases.json').write_text(json.dumps(cases,indent=2))
