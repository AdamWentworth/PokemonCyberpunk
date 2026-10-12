"""Check retained R4 mono asset hashes, format, loop seams and signal bounds."""
import hashlib
import json
import math
import wave
from array import array
from pathlib import Path


def verify(root):
    manifest=json.loads((root/'sources.json').read_text());report=[]
    for item in manifest['sources']+manifest['loops']+manifest['local_loops']:
        assert hashlib.sha256((root/item['file']).read_bytes()).hexdigest()==item['sha256'],item['file']
    for item in manifest['local_loops']:
        with wave.open(str(root/item['file']),'rb') as wav:
            assert (wav.getnchannels(),wav.getsampwidth(),wav.getframerate(),wav.getnframes())==(1,2,48000,480000)
            pcm=array('h',wav.readframes(480000))
        samples=[x/32768 for x in pcm]
        peak=max(abs(x) for x in samples);rms=math.sqrt(sum(x*x for x in samples)/len(samples))
        step_rms=math.sqrt(sum((a-b)**2 for a,b in zip(samples,samples[1:]))/(len(samples)-1))
        join=abs(samples[-1]-samples[0])
        assert 0.005<rms<=item['rms_target']+.0001 and peak<=item['peak_limit']+.0001
        assert abs(sum(samples)/len(samples))<.00001 and join<6*step_rms
        report.append({'file':item['file'],'peak':peak,'rms':rms,'join_step':join,'step_rms':step_rms})
    return report


if __name__=='__main__':
    print(json.dumps(verify(Path(__file__).resolve().parents[1]/'content/audio/weather'),indent=2))
