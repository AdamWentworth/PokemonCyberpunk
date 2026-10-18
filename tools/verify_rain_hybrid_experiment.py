"""Verify captured hybrid content, clocks, PCM, resource health and API image agreement."""
from project_renderers import APIS, REFERENCE_API
import array
import json
import math
from pathlib import Path
import sys
import wave
from PIL import Image, ImageChops, ImageStat


def log_rows(path):
    raw = path.read_bytes()
    text = raw.decode('utf-16') if raw.startswith((b'\xff\xfe', b'\xfe\xff')) else raw.decode('utf-8-sig')
    return [json.loads(line.split('] ', 1)[1]) for line in text.splitlines()
            if line.startswith('[WorldEnvironment] {')]


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else 'artifacts/rain-hybrid-experiment')
    captures, differences = [], []
    for strength in ('0.5', '1'):
        folder = root / f'views-{strength}'
        for host in ('runtime', 'editor'):
            images = {}
            for api in APIS:
                stem = folder / f'16x9-night-{api}-{host}'
                state = json.loads(stem.with_suffix('.json').read_text())
                rain, audio, env = (state[k] for k in ('precipitation', 'weather_audio', 'environment'))
                assert rain['style'] == 'hybrid-experiment' and rain['falling_rain'] == 'cp2077-v4'
                assert not rain['r7_streaks_drawn']
                assert rain['spray_quads'] == rain['mist_quads'] == rain['glow_quads'] == 0
                assert rain['drops'] == 21845 and rain['far_triangles'] == 15000
                assert rain['cp2077_impacts'] > 0
                assert abs(rain['intensity'] - float(strength)) < 1e-6
                assert abs(rain['clock'] - env['precipitation_seconds'] - 60) < 1e-5
                assert audio['source'] == 'cp2077-original-rain/v1' and audio['voices'] == 2
                assert audio['wind_gain'] == 0 and audio['local_voices'] == 0
                assert env['surface_wetness'] > 0 and env['puddle_amount'] > 0
                assert {r['response'] for r in rain['surface_rules'].values()} == {'spread', 'cp2077'}
                traces = log_rows(stem.with_suffix('.log'))
                assert traces and all(r['allocation_failures'] == 0 and r['pending_scopes'] == 0 for r in traces)
                with wave.open(str(stem.with_suffix('.wav'))) as w:
                    assert w.getsampwidth() == 2 and w.getframerate() == 48000
                    frames = w.getnframes()
                    samples = array.array('h', w.readframes(frames))
                rms = math.sqrt(sum((s / 32768) ** 2 for s in samples) / len(samples))
                assert frames >= 70000 and 0 < rms < .2
                captures.append(dict(api=api, host=host, strength=float(strength), cp_impacts=rain['cp2077_impacts'],
                                     solid_impacts=rain['solid_impacts'], water_impacts=rain['water_impacts'],
                                     pcm_frames=frames, pcm_rms=rms, trace_rows=len(traces),
                                     retained_bytes=max(r['retained_bytes'] for r in traces)))
                images[api] = Image.open(stem.with_suffix('.png')).convert('RGB')
            for api in tuple(api for api in APIS if api != "d3d12"):
                assert images[api].size == images['d3d12'].size
                mae = sum(ImageStat.Stat(ImageChops.difference(images[api], images['d3d12'])).mean) / 3
                assert mae <= 3.5, (strength, host, api, mae)
                differences.append(dict(strength=float(strength), host=host, api=api, rgb_mae_255=mae))
    contacts = []
    for view in ('hard', 'puddle'):
        folder = root / 'contacts' / view
        reference = Image.open(folder / '16x9-night-d3d12-runtime.png').convert('RGB')
        for api in APIS:
            stem = folder / f'16x9-night-{api}-runtime'
            state = json.loads(stem.with_suffix('.json').read_text())
            rain = state['precipitation']
            assert not state['exploration']['camera']['obstructed']
            assert rain['review_layer_mask'] == 2 and rain['style'] == 'hybrid-experiment'
            assert rain['solid_impacts' if view == 'hard' else 'water_impacts'] > 0
            assert rain['spray_quads'] == rain['mist_quads'] == rain['glow_quads'] == 0
            image = Image.open(stem.with_suffix('.png')).convert('RGB')
            mae = sum(ImageStat.Stat(ImageChops.difference(reference, image)).mean) / 3
            assert mae <= 3.5
            traces = log_rows(stem.with_suffix('.log'))
            assert traces and all(r['allocation_failures'] == 0 for r in traces)
            contacts.append(dict(view=view, api=api, solid=rain['solid_impacts'], water=rain['water_impacts'], rgb_mae_255=mae))
    startup = []
    for frame in (5, 43, 90, 429, 510):
        states = {}
        for style in ('cp2077-v4', 'hybrid-experiment'):
            path = root / 'startup' / style / f'frame-{frame}' / '16x9-night-d3d12-runtime.json'
            state = states[style] = json.loads(path.read_text())
            env, rain = state['environment'], state['precipitation']
            offset = 60 if style == 'hybrid-experiment' else 0
            assert abs(rain['clock'] - env['precipitation_seconds'] - offset) < 1e-5
            assert rain['review_layer_mask'] == 1
            assert all(r['allocation_failures'] == 0 for r in log_rows(path.with_suffix('.log')))
        for key in ('precipitation_seconds', 'rain_intensity', 'surface_wetness', 'puddle_amount'):
            assert states['cp2077-v4']['environment'][key] == states['hybrid-experiment']['environment'][key]
        assert states['cp2077-v4']['weather_audio']['sample_frames'] == states['hybrid-experiment']['weather_audio']['sample_frames']
        startup.append(dict(frame=frame, world_seconds=states['cp2077-v4']['environment']['precipitation_seconds'], hybrid_offset=60))
    report = dict(status='passed', captures=captures, image_differences=differences, contacts=contacts, startup=startup,
                  performance='Not qualified: functional captures may run concurrently.')
    (root / 'native-verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(status='passed', captures=len(captures), contacts=len(contacts), startup_pairs=len(startup),
                          max_rgb_mae_255=max(d['rgb_mae_255'] for d in differences))))


if __name__ == '__main__':
    main()
