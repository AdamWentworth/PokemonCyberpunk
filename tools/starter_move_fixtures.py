"""Native cases copy shipped definitions; no test behavior switch in the game."""
import copy
import json
from pathlib import Path
import sys

root, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
shipped = json.loads((root / 'config/scenes/outskirt_willie_battle_rules.json').read_text())
moves = {m['name']: m for p in shipped['pokemon'][:2] for m in p['moves']}
entry = json.loads((root / 'tests/outskirt_battle_rules_replay.json').read_text())['events'][:6]
cases = []
# (case, definition, caster, action tick, expected phase, recipients)
for name, move, actor, delay, phase, count in [
    ('moonlight-before','Moonlight',0,176,1,1),
    ('moonlight','Moonlight',0,177,1,1),
    ('moonlight-after','Moonlight',0,197,1,1),
    ('moonlight-counted','Moonlight',0,237,1,1),
    ('morning-sun-before','Morning Sun',1,262,1,1),
    ('morning-sun','Morning Sun',1,263,1,1),
    ('morning-sun-after','Morning Sun',1,283,1,1),
    ('morning-sun-counted','Morning Sun',1,323,1,1),
    ('reflect','Reflect',1,154,1,2),
    ('helping-hand-caster','Helping Hand',0,94,0,1),
    ('helping-hand-ally','Helping Hand',0,235,1,1),
    ('swift-caster','Swift',1,124,0,1),
    ('swift-targets','Swift',1,253,1,2),
    ('swift-recoil-start','Swift',1,227,1,2),
    ('swift-recoil-late','Swift',1,303,1,2),
    ('swift-recovery','Swift',1,480,1,0),
    ('quick-attack-trail','Quick Attack',0,80,-1,4),
    ('quick-attack-before-cut','Quick Attack',0,166,-1,4),
    ('quick-attack-after-cut','Quick Attack',0,168,-1,4),
    ('quick-attack-return','Quick Attack',0,190,-1,4),
    ('quick-attack-hit','Quick Attack',0,214,1,1),
    ('opponent-quick-trail','Quick Attack',2,80,-1,4),
    ('opponent-quick-return','Quick Attack',2,190,-1,4),
    ('opponent-moonlight','Moonlight',3,179,1,1),
]:
    config = copy.deepcopy(shipped)
    for p in config['pokemon']:
        p.update(max_hp=999, hp=400, speed=1)
        p['moves'] = [dict(name='Wait', type='normal', category='physical',
                          power=1, accuracy=100, pp=99, priority=-6)]
    config['pokemon'][actor]['moves'] = [moves[move]]
    config['pokemon'][actor]['speed'] = 999
    rules = output / f'{name}-rules.json'
    rules.write_text(json.dumps(config, indent=2))
    # Both commands occur in one input burst; exact-time native captures follow.
    keys = []
    for player in range(2):
        keys += ['Return', 'Return']
        if player != actor or move in ['Quick Attack','Bite','Confusion']:
            keys += ['Return']
    events = copy.deepcopy(entry)
    for key in keys:
        events += [dict(frame=55,type='key',key=key,down=True),
                   dict(frame=55,type='key',key=key,down=False)]
    replay = output / f'{name}-replay.json'
    replay.write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1',events=events)))
    cases.append(dict(name=name, move=move.lower().replace(' ','-'), actor=actor,
                      delay=delay, phase=phase, count=count, frame=55+delay,
                      rules=str(rules), replay=str(replay)))
(output / 'cases.json').write_text(json.dumps(cases, indent=2))
