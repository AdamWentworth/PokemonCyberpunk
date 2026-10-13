"""Prepare private, continuously looped Rain Dance weather composites."""
from array import array
import argparse
import hashlib
import json
import math
import os
import random
from pathlib import Path
import subprocess
import wave

PROJECT = Path(__file__).resolve().parents[1]
RATE, FRAMES = 48000, 480000
FULL_HASH = '04ef390171d1fd8fe75d9a85430102181866a48501a51fb65244e9e90789cb61'
D_HASH = '4ebf53aea80da6ea35b2d7bd048df018e0ff7bfee3c0915e040b4e9efc743674'
SOURCES = {
    'A': (103, '3a65b879dbb3439f4ffba2b260fd76d9879038fe2f6a6bf7d9a40686cbf9e5da'),
    'B': (86, '1c187f0b0653d623358da9965d9685e2307b47a42e32814158a32fe83ca2e9ea'),
    'C': (108, 'b3bb664a1acdd4883580326f102af0d85a8c0134ebf36f8a36b3b4899458b119'),
    'D': (124, D_HASH),
    'E': (92, '6834014e19cabd18e7bc0bda362e3665f428caf6e30f7c2544ee761a8cd7d880'),
    'F': (85, 'e841829fb80a7b8c636b9fce40af1c53b507ae1d62b3dfb7f4e525e4b5ed2631'),
    'G': (87, '109b5e7bbd5b3658b58f58794e9afd753751deb1e72524b3bc338a5642856ce3'),
}
HEAVY_FRAMES = RATE*60


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def decode(path, filters=None):
    command = ['ffmpeg', '-v', 'error', '-i', str(path)]
    if filters:
        command += ['-af', filters]
    pcm = array('f', subprocess.check_output(command + ['-ar', str(RATE), '-ac', '2', '-f', 'f32le', 'pipe:1']))
    assert pcm and all(math.isfinite(v) for v in pcm), path
    return pcm


def rms(pcm):
    return math.sqrt(sum(v*v for v in pcm)/len(pcm))


def normal(pcm, target=1):
    gain = target/rms(pcm)
    return array('f', (v*gain for v in pcm))


def cyclic(pcm, seconds):
    count = round(seconds*RATE)
    frames = len(pcm)//2
    assert frames > count*2
    result = array('f', pcm[:(frames-count)*2])
    for i in range(count):
        w = .5-.5*math.cos(math.pi*i/count)
        for c in range(2):
            result[i*2+c] = pcm[i*2+c]*w+pcm[(frames-count+i)*2+c]*(1-w)
    return result


def loop(pcm, join=.18, frames=FRAMES):
    period = cyclic(pcm, join)
    length = (frames+12000)*2
    return cyclic((period*(length//len(period)+1))[:length], .25)


def texture(pcm, grain_seconds, seed):
    frames = HEAVY_FRAMES+RATE*2
    result = array('f', [0.])*(frames*2)
    energy = array('f', [0.])*frames
    rng = random.Random(seed)
    start = -round(grain_seconds*RATE)
    while start < frames:
        length = round(grain_seconds*rng.uniform(.7, 1.3)*RATE)
        offset = rng.randrange(len(pcm)//2-length)
        for i in range(length):
            frame = start+i
            if not 0 <= frame < frames:
                continue
            weight = math.sin(math.pi*(i+.5)/length)**2
            energy[frame] += weight*weight
            for channel in range(2):
                result[frame*2+channel] += pcm[(offset+i)*2+channel]*weight
        start += round(grain_seconds*rng.uniform(.22, .36)*RATE)
    # Energy compensation avoids rhythmic dips from the variable Hann windows.
    for i in range(frames):
        gain = 1/math.sqrt(max(energy[i], 1e-8))
        result[i*2] *= gain
        result[i*2+1] *= gain
    return cyclic(result, 2)


def heavy_weather(source_dir, bed):
    # User-selected texture treatment: no complete cue or event restarts.
    result = array('f', (v*.75 for v in normal(texture(bed, 1.3, 770))))
    weights = {'A':.025, 'B':.10, 'C':.08, 'D':.40, 'E':.06, 'F':.06, 'G':.10}
    for key, weight in weights.items():
        grain = .18 if key == 'A' else .75 if key == 'D' else .55
        part = normal(texture(decode(source_dir/f'native-{key}.wav'), grain, 800+ord(key)))
        for i, value in enumerate(part):
            result[i] += value*weight
    return result, {'method':'overlapping stochastic grains, stereo locked, unchanged pitch',
                    'source_weights':weights, 'bed_weight':.75, 'seam_seconds':2}


def prepare(args):
    output = args.output
    manifest_path = output/'manifest.json'
    recipe_hash = digest(Path(__file__))
    if manifest_path.exists() and not args.force:
        manifest = json.loads(manifest_path.read_text())
        if manifest.get('recipe_sha256') == recipe_hash and all(
                (output/name).is_file() and digest(output/name) == info['sha256']
                for name, info in manifest['files'].items()):
            print('PASS prepared Rain Dance audio hashes'); return
    source_d = args.source_dir/'native-D.wav'
    source_full = args.library/'effects/colosseum/rain-dance/audio/attack.wav'
    for path, expected in [(source_full, FULL_HASH)]+[
            (args.source_dir/f'native-{key}.wav', info[1]) for key,info in SOURCES.items()]:
        if not path.is_file() or digest(path) != expected:
            raise RuntimeError(f'Missing or different source: {path}. Restore the verified Rain Dance export; use --source-dir / --library. See docs/agent-work/rain-quality/R7_AUDIO_IMPLEMENTATION.md.')
    selected = {'light': loop(decode(source_d, 'highpass=f=220,lowpass=f=2400')),
                'steady': loop(decode(source_d))}
    patter = decode(PROJECT/'content/audio/weather/patter.wav')
    wash = decode(PROJECT/'content/audio/weather/wash.wav')
    assert len(patter) == len(wash) == FRAMES*2
    # Clip levels are calibrated to the retained runtime detail/body envelopes.
    # Fixed R6 calibration; later runtime gain edits must remain audible.
    profiles = {'light': {'detail_gain':.07,'body_gain':.12,'mix_gain':2},
                'steady': {'detail_gain':.09,'body_gain':.23,'mix_gain':4},
                'heavy': {'detail_gain':.09,'body_gain':.24,'mix_gain':6}}
    targets = {'light': .007, 'steady': .021, 'heavy': .0365}
    result = {'schema': 'cyberpunk.rain-audio/v1', 'recipe_sha256': recipe_hash,
              'sample_rate': RATE, 'source_full_sha256': FULL_HASH,
              'source_D_sha256': D_HASH, 'heavy_source_samples': [85,86,87,92,103,108,124],
              'heavy_source_events': 9, 'heavy_macro_layers': [1712,1713,1714,1715],
              'heavy_source': 'All seven cue 295 components and previous bed, varied as overlapping textures',
              'source_exports': {key:{'sample':info[0], 'sha256':info[1]} for key,info in SOURCES.items()},
              'files': {}}
    output.mkdir(parents=True, exist_ok=True)
    for name in ('light', 'steady', 'heavy'):
        settings = profiles[name]
        bed = normal(array('f', (a*settings['detail_gain']+b*settings['body_gain'] for a,b in zip(patter,wash))))
        gain = (settings['detail_gain']+settings['body_gain'])*settings['mix_gain']
        if name == 'heavy':
            composite, result['heavy_texture'] = heavy_weather(args.source_dir, bed)
            weights = result['heavy_texture']['source_weights'] | {'existing_bed':.75}
        else:
            native = normal(selected[name])
            composite = array('f', (a*.80+b*.20 for a,b in zip(native,bed)))
            weights = {'existing_bed':.20, 'D':.80}
        composite = normal(composite, targets[name]/gain)
        assert max(abs(v)*gain for v in composite) < .65, 'Insufficient mix headroom'
        pcm = array('h', (round(v*32767) for v in composite))
        path = output/(name+'.wav')
        with wave.open(str(path), 'wb') as wav:
            wav.setparams((2,2,RATE,len(pcm)//2,'NONE','not compressed'));wav.writeframes(pcm.tobytes())
        step_rms = math.sqrt(sum((pcm[i]-pcm[i-2])**2 for i in range(2,len(pcm)))/(len(pcm)-2))
        join = max(abs(pcm[c]-pcm[-2+c]) for c in range(2))
        assert join < 6*step_rms, (name,'loop discontinuity',join,step_rms)
        result['files'][path.name] = {'sha256':digest(path),'weights':weights,'frames':len(pcm)//2,
             'full_strength_rms_target':targets[name], 'clip_rms':rms(composite),
             'peak_at_full_strength':max(abs(v)*gain for v in composite),
             'loop_step':join/32768, 'sample_step_rms':step_rms/32768}
    manifest_path.write_text(json.dumps(result,indent=2)+'\n')
    print('PASS prepared D1/light, D/steady and 60-second varied heavy texture; all seven sources, loop joins and headroom')


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-dir', type=Path, default=Path(os.environ.get('PHLOSION_RAIN_AUDIO_SOURCE_ROOT','D:/ProjectData/Games/PokemonCyberpunk/weather-source/rain-dance')))
    parser.add_argument('--library',type=Path,default=Path(os.environ.get('PHLOSION_VFX_LIBRARY_ROOT',str(PROJECT/'../../VFX/VFXLibrary'))))
    parser.add_argument('--output',type=Path,default=PROJECT/'.phlosion/weather/rain-dance/v1')
    parser.add_argument('--force',action='store_true')
    prepare(parser.parse_args())
