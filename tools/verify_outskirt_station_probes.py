"""Assert observed traversal, roof audio, local illumination and battle return."""
from project_renderers import APIS, REFERENCE_API
import json
from pathlib import Path
import sys
import wave
import array
import math
import argparse

from PIL import Image
from verify_sky_weather_clock import rows as trace_rows, log_text

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('root',type=Path)
parser.add_argument('--only-renderer',choices=APIS)
parser.add_argument('--only-host',choices=('runtime','editor'))
groups=('pump','door','wall','shelter','lit','unlit','returned','roof-camera')
parser.add_argument('--groups',nargs='+',choices=groups,default=groups)
args=parser.parse_args()
root=args.root
expected_captures={(api,host) for api in ([args.only_renderer] if args.only_renderer else APIS)
                   for host in ([args.only_host] if args.only_host else ('runtime','editor'))}
rows = []
for group in args.groups:
    captures = sorted(path for api,host in expected_captures
                      for path in (root/group).glob(f'*-{api}-{host}.json'))
    assert captures, f'No captures: {group}'
    observed=set()
    for path in captures:
        s = json.loads(path.read_text(encoding='utf-8-sig'))
        observed.add((s['api'],s['host']))
        assert s['mode'] == 'overworld', path
        assert s['precipitation']['environment_profile'] == 'outskirt-station-v01', path
        trace=trace_rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures']==0 for r in trace), path
        assert not any(marker in log_text(path.with_suffix('.log')) for marker in ('VUID-','Validation Error','DEVICE_REMOVED')), path
        x,y,z = s['exploration']['player']
        assert .8 < y < 1.3, (path, [x,y,z])
        if group == 'pump':
            assert 5.8<x<6.1 and abs(z+13.49)<.1, (path,[x,y,z])
        if group == 'door':
            assert abs(z-4.05)<.1 and 10.5<x<11.8, (path,[x,y,z])
            actors = s['exploration']['actor_runtime']
            door = actors['placed']['actor/stand-front-door']
            assert door['enter'] == 1 and door['hinge_degrees'] > 85, (path,door)
            assert actors['follow_zone'] == 'actor/stand-entrance-camera', path
            assert actors['placed']['actor/stand-freezer-compressor-hum']['emitting'], path
            cast = {a['id']: a['animation'] for a in s['animation']['interior_residents']}
            assert cast == {
                'actor/stand-bartender': 'A_Bartender_Idle',
                'actor/stand-booth-visitor-1': 'A_BoothVisitorMan_SeatedIdle',
                'actor/stand-counter-patron': 'A_CounterPatron_SeatedIdle',
                'actor/stand-traveler': 'A_BoothVisitorWoman_SeatedIdle',
            }, (path,cast)
            assert set(s['exploration']['stand_dialogue']['conversations']) == set(cast), path
            assert s['exploration']['interior'] is None, path
        if group == 'wall':
            assert abs(z+2)<.1 and 8.7<x<9, (path,[x,y,z])
        if group == 'roof-camera':
            camera=s['exploration']['camera']
            assert camera['obstructed'] and camera['distance']<camera['desired']-1, (path,camera)
            assert 3<camera['position'][1]<4.6, (path,camera['position'])
        if group == 'shelter':
            audio=s['weather_audio']
            assert audio['shelter']>.95 and audio['muffled_gain']>audio['rain_gain'], (path,audio['shelter'])
            assert [source['id'] for source in audio['local_sources']]==[1,2,3,4], path
            assert audio['captured_frames']>48000 and s['precipitation']['covered']>20, path
            with wave.open(str(path.with_suffix('.wav')),'rb') as pcm:
                assert pcm.getframerate()==48000 and pcm.getsampwidth()==2 and pcm.getnchannels()==2, path
                samples=array.array('h',pcm.readframes(pcm.getnframes()))
                if sys.byteorder!='little': samples.byteswap()
                rms=math.sqrt(sum(x*x for x in samples)/len(samples))/32768
                peak=max(abs(x) for x in samples)/32768
                assert .0001<rms and peak<.99, path
        if group == 'returned':
            assert s['encounter_count']==1 and s['last_outcome']=='victory', (path,s['last_outcome'])
            draws=[r for r in trace if r['phase']!='released']
            assert {'field','battle'}<={r['phase'] for r in draws}, path
            for previous,current in zip(draws,draws[1:]):
                elapsed=(current['precipitation_seconds']-previous['precipitation_seconds'])%8192
                frame_gap=max(1,current['frame']-previous['frame'])
                assert elapsed<=frame_gap/60+.0001, (path,'environment clock jumped across battle',elapsed)
        row={'probe':group,'host':s['host'],'api':s['api'],'player':[x,y,z]}
        if group == 'lit':
            other=root/'unlit'/path.with_suffix('.png').name
            control=json.loads(other.with_suffix('.json').read_text(encoding='utf-8-sig'))
            assert s['exploration']==control['exploration'] and s['imports']==control['imports'], path
            # Disabled point sources still carry the participation mask in intensity.w.
            points = control['environment']['point_lights']
            assert len(points) == 20 and all(len(v) == 4 for v in points), path
            for i, vector in enumerate(points):
                assert not any(vector[:3] if i in (1, 3, 5, 7) else vector), (path, i, vector)
            assert control['environment']['rect_lights'] == [[0]*4 for _ in range(112)], path
            assert all(f['emission']==[0,0,0] for f in control['environment']['fixtures']), path
            assert len(s['environment']['fixtures'])==15, path
            before=Image.open(other).convert('RGB')
            after=Image.open(path.with_suffix('.png')).convert('RGB')
            # Crop only the Game viewport, then inspect the pump/floor below fixtures.
            vx,vy,vw,vh=s['exploration']['viewport']
            roi=(vx+int(vw*.2),vy+int(vh*.4),vx+int(vw*.8),vy+int(vh*.8))
            on,off=after.crop(roi).tobytes(),before.crop(roi).tobytes()
            change=[sum(on[i+c]-off[i+c] for c in range(3))/3 for i in range(0,len(on),3)]
            row['opaque_light_mean_delta']=sum(change)/len(change)
            row['opaque_light_changed_pixels']=sum(value>2 for value in change)
            assert row['opaque_light_mean_delta']>.4 and row['opaque_light_changed_pixels']>150, (path,row)
        rows.append(row)
    assert expected_captures<=observed, (group,'missing captures',expected_captures-observed)
(root/'probe-verification.json').write_text(json.dumps({'status':'pass','probes':rows},indent=2)+'\n')
print(f'PASS {len(rows)} station probe captures: {", ".join(args.groups)}')
