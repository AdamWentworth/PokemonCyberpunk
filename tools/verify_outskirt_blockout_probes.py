"""Assert observed traversal, roof audio, local illumination and battle return."""
import json
from pathlib import Path
import sys
import wave
import array
import math

from PIL import Image

root = Path(sys.argv[1])
rows = []
for group in ('pump','door','wall','shelter','lit','unlit','returned'):
    captures = sorted((root/group).glob('*-*-*.json'))
    assert captures, f'No captures: {group}'
    for path in captures:
        s = json.loads(path.read_text(encoding='utf-8-sig'))
        assert s['mode'] == 'overworld', path
        assert s['precipitation']['environment_profile'] == 'outskirt-blockout-v01', path
        x,y,z = s['exploration']['player']
        assert .8 < y < 1.3, (path, [x,y,z])
        if group == 'pump':
            assert abs(x+16)<.1 and -19.5<z<-18.5, (path,[x,y,z])
        if group == 'door':
            assert abs(x-4.8)<.1 and z<-22, (path,[x,y,z])
        if group == 'wall':
            assert abs(x+1)<.1 and -21<z<-20, (path,[x,y,z])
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
        row={'probe':group,'host':s['host'],'api':s['api'],'player':[x,y,z]}
        if group == 'lit':
            other=root/'unlit'/path.with_suffix('.png').name
            control=json.loads(other.with_suffix('.json').read_text(encoding='utf-8-sig'))
            assert s['exploration']==control['exploration'] and s['imports']==control['imports'], path
            assert not any(channel for vector in control['environment']['point_lights'] for channel in vector), path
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
(root/'probe-verification.json').write_text(json.dumps({'status':'pass','probes':rows},indent=2)+'\n')
print(f'PASS {len(rows)} blockout probe captures: traversal, pump/wall collision, shelter audio, opaque illumination, battle return')
