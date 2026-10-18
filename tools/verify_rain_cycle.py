"""Verify the shared automatic rain cycle in native traces and optional PCM."""
from project_renderers import APIS, REFERENCE_API
import argparse
from array import array
from itertools import product
import json
import math
from pathlib import Path
import wave

from verify_sky_weather_clock import rows
from verify_local_rain_audio import check_local
from verify_rain_weather import load
from verify_outskirt_encounter import compare

HOSTS = ('runtime', 'editor')


def check_profile(actual, presets, strength):
    a, b = (presets['light'], presets['steady']) if strength <= .5 else (presets['steady'], presets['heavy'])
    t = strength*2 if strength <= .5 else (strength-.5)*2
    weight = t*t*(3-2*t)

    def compare(value, left, right):
        assert value.keys() == left.keys() == right.keys(), 'profile fields changed'
        for name in left:
            if isinstance(left[name], dict):
                compare(value[name], left[name], right[name])
            else:
                expected = left[name]+(right[name]-left[name])*weight
                assert math.isclose(value[name], expected, rel_tol=2e-6, abs_tol=2e-6), (name, value[name], expected)
    compare(actual, a, b)


def verify(root):
    presets = json.loads((Path(__file__).resolve().parents[1]/'config/environment/rain_presets.json').read_text())['presets']
    result = {}
    reference_state = reference_image = None
    for api, host in product(APIS, HOSTS):
        path = root/f'16x9-cycle-{api}-{host}.log'
        trace = [r for r in rows(path) if r['phase'] in ('field', 'battle')]
        assert {r['phase'] for r in trace} == {'field', 'battle'}, 'field/battle handoff missing'
        frames = {r['frame']-int(host=='editor'): r for r in trace}
        for start in (100, 150):
            assert all(frame in frames and not frames[frame]['active'] for frame in range(start, start+30)), 'pause/focus case missing'
        assert min(r['rain_intensity'] for r in trace) < .001 and max(r['rain_intensity'] for r in trace) > .999
        for row in trace:
            assert row['rain_preset'] == 'cycle' and row['weather_cycling']
            period, phase = row['weather_cycle_seconds'], row['weather_cycle_position']
            assert period > 0 and 0 <= phase < period
            expected = .5-.5*math.cos(phase/period*math.tau)
            assert abs(row['rain_intensity']-expected) < 1e-9, 'cycle delayed, discontinuous or offset'
            assert abs(row['cloud_coverage']-.93*expected) < 1e-9
            check_profile(row['rain_resolved'], presets, expected)
            assert abs(row['rain_strength']-expected*row['rain_resolved']['visual']['density_scale']) < 1e-6
            check_local(row)
            audio = row['weather_audio']
            if audio['sample_frames']:
                settings = row['rain_resolved']['audio']
                detail = expected**settings['detail_exponent']*settings['mix_gain']
                body = expected**settings['body_exponent']*settings['mix_gain']
                for key, target in [('rain_gain', detail*(1-audio['shelter'])*settings['detail_gain']),
                    ('muffled_gain', detail*audio['shelter']*settings['muffled_detail_gain']),
                    ('wash_gain', body*(1-audio['shelter'])*settings['body_gain']),
                    ('muffled_wash_gain', body*audio['shelter']*settings['muffled_body_gain'])]:
                    assert abs(audio[key]-target) < 2e-6, (key, audio[key], target)
        for a, b in zip(trace, trace[1:]):
            elapsed = b['precipitation_seconds']-a['precipitation_seconds']
            assert elapsed >= 0, 'weather clock restarted at handoff'
            assert abs(b['weather_audio']['sample_frames']-a['weather_audio']['sample_frames']-elapsed*48000) < .01
            if not b['active']:
                assert b['weather_cycle_position'] == a['weather_cycle_position'] and b['rain_resolved'] == a['rain_resolved']
            expected_phase = (a['weather_cycle_position']+elapsed) % b['weather_cycle_seconds']
            error = abs(b['weather_cycle_position']-expected_phase)
            assert min(error, abs(error-b['weather_cycle_seconds'])) < 1e-8, 'cycle clock drift'
        state = json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
        assert state['mode'] == 'overworld' and state['encounter_count'] >= 1 and len(state['imports']) == 3
        assert state['animation']['tick'] > 0 and state['exploration']['world_map']['phase'] == 'field'
        rain = state['precipitation']
        assert rain['preset'] == 'cycle' and rain['drops'] <= 1215 and rain['impacts'] <= 81
        assert rain['impact_quads'] <= rain['impacts']*21 <= 1701 and rain['queries'] <= 1345
        assert 0 <= rain['spray_quads'] <= rain['impacts']*8 <= 648 and rain['total_contact_quads'] <= 2430
        assert 0 <= rain['mist_quads'] <= 784 and 0 <= rain['glow_quads'] <= 81
        assert rain['total_contact_quads'] == rain['impact_quads'] + rain['spray_quads'] + rain['glow_quads']
        assert sum(rain['band_drops']) == rain['drops'] and rain['cover_triangles'] > 0
        _, image = load(path)
        if reference_image is None:
            reference_state, reference_image = state, image
        parity = compare(reference_image, image)
        assert parity['mae_8bit'] < 3.5 and parity['changed_over_8_ratio'] < .07, (api, host, parity)
        for field in ('animation', 'imports'):
            assert state[field] == reference_state[field], (api, host, field)
        # The editor embeds the same scene in a different window rectangle.
        content = lambda s: {k: v for k, v in s['exploration'].items() if k != 'viewport'}
        assert content(state) == content(reference_state), (api, host, 'exploration')
        result[f'{api}/{host}'] = {'traceRows': len(trace), 'periodSeconds': trace[-1]['weather_cycle_seconds'],
            'acceptedSeconds': trace[-1]['precipitation_seconds'], 'voices': state['weather_audio']['voices'],
            'peakIntensity': max(r['rain_intensity'] for r in trace), 'handoffAndPause': 'pass', 'imageParity': parity}
    (root/'rain-cycle-report.json').write_text(json.dumps(result, indent=2)+'\n')
    print('PASS automatic rain cycle, shared profile/audio, field/battle and pause/focus on all three APIs and both hosts')
    return result


def audio_review(root):
    result = {}
    for name in ('rising', 'falling'):
        with wave.open(str(root/(name+'.wav'))) as wav:
            assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()) == (2, 2, 48000, 90*48000)
            pcm = array('h', wav.readframes(wav.getnframes()))
        levels = [math.sqrt(sum(v*v for v in pcm[i:i+480000])/480000)/32768 for i in range(0, len(pcm), 480000)]
        peak = max(abs(v) for v in pcm)/32768
        assert 0 < peak < .4
        quiet = levels[0] if name == 'rising' else levels[-1]
        # Measure the ten seconds nearest peak intensity.
        endpoint = pcm[-960000:] if name == 'rising' else pcm[:960000]
        heavy = math.sqrt(sum(v*v for v in endpoint)/len(endpoint))/32768
        assert quiet < heavy/50 and .026 < heavy < .048, (name, quiet, heavy)
        steps = math.sqrt(sum((pcm[i]-pcm[i-2])**2 for i in range(2, len(pcm)))/(len(pcm)-2))
        joins = [max(abs(pcm[second*96000+c]-pcm[second*96000-2+c]) for c in (0, 1)) for second in range(10, 90, 10)]
        assert max(joins) < 6*steps, 'loop boundary discontinuity'
        result[name] = {'rmsPerFiveSeconds': levels, 'peak': peak, 'quietRms': quiet, 'heavyRms': heavy}
    samples = json.loads((root/'cycle-audio.json').read_text())
    assert len(samples) == 180
    for sample in samples:
        assert abs(sample['intensity']-(.5-.5*math.cos(sample['seconds']/180*math.tau))) < 1e-10
        assert sample['audio']['voices'] == 7
    (root/'cycle-pcm-report.json').write_text(json.dumps(result, indent=2)+'\n')
    print('PASS full 180-second rain PCM progression, heavy endpoint levels and loop boundaries')
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('root', type=Path)
    parser.add_argument('--audio', action='store_true')
    args = parser.parse_args()
    audio_review(args.root) if args.audio else verify(args.root)
