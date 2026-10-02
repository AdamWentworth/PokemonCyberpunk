"""Exercise shipped Umbreon bindings, including a complete incoming Bite reaction."""
import copy
import json
import sys
from pathlib import Path

root, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
shipped = json.loads((root/'config/scenes/outskirt_willie_battle_rules.json').read_text())
bite = next(m for m in shipped['pokemon'][0]['moves'] if m['name'] == 'Bite')
entry = json.loads((root/'tests/outskirt_battle_rules_replay.json').read_text())['events'][:6]
cases = []
for name, incoming, delay in [
    ('bite-entry', False, 56), ('bite-lunge', False, 150), ('bite-before-cut', False, 157), ('bite-early-cut', False, 158), ('bite-reset', False, 161),
    ('damage-hit', True, 211), ('damage-return', True, 421),
    ('damage-last', True, 478), ('damage-end', True, 479), ('damage-handoff', True, 548),
]:
    config = copy.deepcopy(shipped)
    for pokemon in config['pokemon']:
        pokemon.update(max_hp=999, hp=400, speed=1)
        pokemon['moves'] = [dict(name='Wait', type='normal', category='physical',
                                 power=1, accuracy=100, pp=99, priority=-6)]
    caster = 3 if incoming else 0
    config['pokemon'][caster]['moves'] = [bite]
    config['pokemon'][caster]['speed'] = 999
    if incoming:
        config['pokemon'][1]['hp'] = 0  # AI targets the surviving Umbreon.
    rules = output/f'{name}-rules.json'
    rules.write_text(json.dumps(config, indent=2))
    events = copy.deepcopy(entry)
    for key in ['Return']*(3 if incoming else 6):
        events += [dict(frame=55, type='key', key=key, down=True),
                   dict(frame=55, type='key', key=key, down=False)]
    replay = output/f'{name}-replay.json'
    replay.write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1', events=events)))
    cases.append(dict(name=name, incoming=incoming, delay=delay, frame=54+delay,
                      rules=str(rules), replay=str(replay)))
(output/'cases.json').write_text(json.dumps(cases, indent=2))
