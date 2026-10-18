"""Check low-rock contact/step-off and taller-rock blocking on all native hosts/APIs."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path

from verify_sky_weather_clock import log_text, rows

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('root', type=Path)
parser.add_argument('export', type=Path)
args = parser.parse_args()
manifest = json.loads((args.export/'manifest.json').read_text())
scene = json.loads((args.export/'encounter.json').read_text())
captures = []
for group in ('rock-on', 'rock-probe', 'rock-block'):
    name = 'Desert rock | cluster 02 piece 01' if group == 'rock-block' else 'Desert rock | cluster 01 piece 01'
    box = next(b for b in scene['collision']['boxes'] if b['name'] == name)
    front = box['center'][2]+box['half_extents'][2]
    back = box['center'][2]-box['half_extents'][2]
    top = box['center'][1]+box['half_extents'][1]
    for api, host in ((a, h) for a in APIS for h in ('runtime', 'editor')):
        path = args.root/group/f'16x9-noon-{api}-{host}.json'
        state = json.loads(path.read_text(encoding='utf-8-sig'))
        assert state['api'] == api and state['host'] == host
        assert state['imports'][0]['identity'] == manifest['geometry_identity']
        x, y, z = state['exploration']['player']
        assert abs(x-box['center'][0]) < .1, (path, [x, y, z])
        assert state['exploration']['tick'] == (80 if group == 'rock-on' else 180), path
        if group == 'rock-on':
            # At tick 80 the capsule is supported on the low rock. Its geometric
            # center sits .9 m above the surface, plus the solver contact margin.
            assert back < z < front and abs(y-(top+.905)) < .03, (path, top, [x, y, z])
            assert state['exploration']['ground'] == 0, path
            assert state['exploration']['support'] == 100+scene['collision']['boxes'].index(box), path
        elif group == 'rock-probe':
            assert back-3 < z < back-.5 and abs(y-.905) < .03, (path, [x, y, z])
        else:
            # The taller rock must stop the same sustained forward input.
            assert front < z < front+.7 and abs(y-.905) < .03, (path, front, [x, y, z])
        assert state['mode'] == 'overworld'
        trace = rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures'] == 0 for r in trace)
        assert not any(marker in log_text(path.with_suffix('.log')) for marker in
                       ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
        captures.append(dict(group=group, api=api, host=host, player=[x, y, z], collider_front=front))
(args.root/'collision-verification.json').write_text(json.dumps(dict(status='pass', captures=captures), indent=2)+'\n')
print(f'PASS rock collision: {len(captures)} native walk probes')
