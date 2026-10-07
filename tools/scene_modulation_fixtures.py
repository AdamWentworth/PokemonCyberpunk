"""Use ordinary scene opt-in and shipped Bite rules to qualify arena-only color."""
import copy
import json
from pathlib import Path
import shutil
import sys

root, output = map(Path, sys.argv[1:])
output.mkdir(parents=True, exist_ok=True)
scene = json.loads((root/'config/scenes/outskirt_battle_preview.json').read_text())
shutil.copyfile(root/'config/scenes'/scene['confusion_camera'], output/scene['confusion_camera'])
for enabled in (True, False):
    scene['move_environment_color'] = enabled
    (output/f'scene-{int(enabled)}.json').write_text(json.dumps(scene, indent=2))
rules = json.loads((root/'config/scenes/outskirt_willie_battle_rules.json').read_text())
bite = copy.deepcopy(next(m for m in rules['pokemon'][0]['moves'] if m['name'] == 'Bite'))
for p in rules['pokemon']:
    p.update(max_hp=999, hp=400, speed=1)
    p['moves'] = [dict(name='Wait',type='normal',category='physical',power=1,accuracy=100,pp=99,priority=-6)]
rules['pokemon'][0].update(speed=999, moves=[bite])
for missed in (False, True):
    rules['pokemon'][0]['moves'][0]['accuracy'] = 1 if missed else 100
    (output/f'rules-{int(missed)}.json').write_text(json.dumps(rules, indent=2))
events = json.loads((root/'tests/outskirt_battle_rules_replay.json').read_text())['events'][:6]
for i in range(6):
    events += [dict(frame=55+3*i,type='state',focus=True),
               dict(frame=55+3*i,type='key',key='Return',down=True),
               dict(frame=56+3*i,type='key',key='Return',down=False)]
(output/'replay.json').write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1',events=events)))
reset = events + [dict(frame=195,type='state',focus=True),
                  dict(frame=195,type='key',key='R',down=True),
                  dict(frame=196,type='key',key='R',down=False)]
(output/'reset-replay.json').write_text(json.dumps(dict(schema='phlosion-sdl-replay-v1',events=reset)))
cases=[]
for label,tick,miss in [('peak',119,False),('ramp',86,False),('handoff',161,False),
                        ('recovery',280,False),('release',321,False),('miss',161,True),('reset',0,False)]:
    for enabled in (True,False):
        cases.append(dict(name=f'{label}-{int(enabled)}',label=label,tick=tick,enabled=enabled,
                          frame=205 if label=='reset' else 70+tick-1,
                          scene=str((output/f'scene-{int(enabled)}.json').resolve()),
                          rules=str((output/f'rules-{int(miss)}.json').resolve()),
                          replay=str((output/('reset-replay.json' if label=='reset' else 'replay.json')).resolve())))
(output/'cases.json').write_text(json.dumps(cases,indent=2))
