"""Native cases copy shipped definitions; no test behavior switch in the game."""
import copy
import json
from pathlib import Path
import sys

root, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
shipped = json.loads((root / 'config/scenes/outskirt_willie_battle_rules.json').read_text())
moves = {m['name']: m for p in shipped['pokemon'] for m in p['moves']}
entry = json.loads((root / 'tests/outskirt_battle_rules_replay.json').read_text())['events'][:6]
cases = []
# (case, definition, caster, action tick, expected phase, recipients)
for name, move, actor, delay, phase, count in [
    ('zigzagoon-growl','Growl',2,94,0,1),
    ('zigzagoon-growl-resolve','Growl',2,133,0,1),
    ('zigzagoon-growl-expired','Growl',2,180,0,0),
    ('zigzagoon-growl-miss','Growl',2,133,0,1),
    ('zigzagoon-tail-whip','Tail Whip',2,104,0,1),
    ('zigzagoon-tail-whip-resolve','Tail Whip',2,153,0,1),
    ('zigzagoon-tail-whip-expired','Tail Whip',2,239,0,0),
    ('player-growl','Growl',0,94,0,1),
    ('player-tail-whip','Tail Whip',1,104,0,1),
    # Replay indices are one less than action_delay. The shared sequence
    # reaches contact at 205 for Zigzagoon and 171 for Poochyena.
    ('zigzagoon-tackle-windup','Tackle',2,103,0,0),
    ('zigzagoon-tackle-hit','Tackle',2,205+9-1,1,1),
    ('poochyena-tackle-hit','Tackle',3,171+9-1,1,1),
    ('poochyena-tackle-miss','Tackle',3,104,1,0),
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
    ('swift-caster','Swift',1,154+45-1,0,1),
    # Sample the visible stars after Espeon's damage tick and the first
    # 200 ms of the recipient stream.
    ('swift-targets','Swift',1,244+30-1,1,2),
    ('swift-recoil-start','Swift',1,259,1,2),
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
    config['pokemon'][actor]['moves'] = [copy.deepcopy(moves[move])]
    if name.endswith('-miss'):
        config['pokemon'][actor]['moves'][0]['accuracy'] = 1
    config['pokemon'][actor]['speed'] = 999
    rules = output / f'{name}-rules.json'
    rules.write_text(json.dumps(config, indent=2))
    # Confirm edges occupy separate frames for the battle action-map controller.
    keys = []
    for player in range(2):
        keys += ['Return', 'Return']
        if player != actor or move in ['Quick Attack','Bite','Confusion','Tackle']:
            keys += ['Return']
    events = copy.deepcopy(entry)
    for i,key in enumerate(keys):
        # Hidden native windows can receive late OS focus events during setup.
        # Declare the intended replay focus before each command edge.
        events += [dict(frame=55+3*i,type='state',focus=True),
                   dict(frame=55+3*i,type='key',key=key,down=True),
                   dict(frame=56+3*i,type='key',key=key,down=False)]
    confirmation_frame = 55+3*(len(keys)-1)
    replay = output / f'{name}-replay.json'
    replay.write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1',events=events)))
    cases.append(dict(name=name, move=move.lower().replace(' ','-'), actor=actor,
                      delay=delay, phase=phase, count=count, frame=confirmation_frame+delay,
                      rules=str(rules), replay=str(replay)))
(output / 'cases.json').write_text(json.dumps(cases, indent=2))
