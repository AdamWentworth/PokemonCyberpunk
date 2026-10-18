"""Check the hybrid surface/haze iteration against native snapshots and prior evidence."""
from project_renderers import APIS, REFERENCE_API
import array
import json
import math
from pathlib import Path
import sys
import wave
from PIL import Image, ImageChops, ImageStat
from verify_rain_hybrid_experiment import log_rows


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else 'artifacts/rain-hybrid-v2')
    records, differences = [], []
    apis = APIS

    def read(folder, api, host='runtime'):
        stem = root / folder / f'16x9-night-{api}-{host}'
        state = json.loads(stem.with_suffix('.json').read_text())
        rows = log_rows(stem.with_suffix('.log'))
        assert rows and all(r['allocation_failures'] == r['pending_scopes'] == 0 for r in rows), stem
        records.append(dict(capture=str(stem.relative_to(root)), retained_bytes=max(r['retained_bytes'] for r in rows)))
        return state, stem

    def hybrid(state):
        rain, env = state['precipitation'], state['environment']
        assert rain['style'] == 'hybrid-experiment' and rain['falling_rain'] == 'cp2077-v4'
        assert rain['impact_model'] == 'sampled-surface-contacts/v2'
        assert not rain['r7_streaks_drawn'] and rain['secondary_drops_simulated'] == 0
        assert rain['spray_quads'] == rain['mist_quads'] == rain['glow_quads'] == 0
        assert rain['solid_impacts'] <= 64 and rain['water_impacts'] <= 32
        assert rain['secondary_queries'] <= 4096 and rain['contact_cache_entries'] <= 4096
        assert abs(rain['clock'] - env['precipitation_seconds'] - 60) < 1e-5
        assert rain['drops'] == 21845 and rain['far_triangles'] == 15000
        assert rain['cp2077_impacts'] > 0
        assert {r['response'] for r in rain['surface_rules'].values()} == {'spread', 'cp2077'}
        assert state['weather_audio']['source'] == 'cp2077-original-rain/v1'
        assert state['weather_audio']['local_voices'] == state['weather_audio']['wind_gain'] == 0
        return rain

    def compare(folder, host='runtime'):
        ref = Image.open(root / folder / f'16x9-night-d3d12-{host}.png').convert('RGB')
        for api in apis[1:]:
            im = Image.open(root / folder / f'16x9-night-{api}-{host}.png').convert('RGB')
            mae = sum(ImageStat.Stat(ImageChops.difference(ref, im)).mean) / 3
            assert mae <= 3.5, (folder, host, api, mae)
            differences.append(dict(folder=folder, host=host, api=api, mae_255=mae))

    for strength in ('0.5', '1'):
        for host in ('runtime', 'editor'):
            for api in apis:
                state, stem = read(f'views-{strength}', api, host)
                rain = hybrid(state)
                assert abs(rain['intensity'] - float(strength)) < 1e-6
                assert rain['water_impacts'] >= (1 if strength == '0.5' else 3)
                if strength == '1':
                    medium = json.loads((root / 'views-0.5' / stem.with_suffix('.json').name).read_text())
                    assert rain['water_impacts'] > medium['precipitation']['water_impacts']
                assert state['environment']['puddle_amount'] > 0
                with wave.open(str(stem.with_suffix('.wav'))) as w:
                    assert w.getsampwidth() == 2 and w.getframerate() == 48000 and w.getnframes() >= 70000
                    samples = array.array('h', w.readframes(w.getnframes()))
                rms = math.sqrt(sum((s / 32768) ** 2 for s in samples) / len(samples))
                assert 0 < rms < .2
                records[-1].update(solid=rain['solid_impacts'], water=rain['water_impacts'], rms=rms)
            compare(f'views-{strength}', host)

    for view in ('hard', 'puddle', 'rock'):
        for api in apis:
            state, _ = read(f'contacts/{view}', api)
            rain = hybrid(state)
            assert rain['review_layer_mask'] == 2 and not state['exploration']['camera']['obstructed']
            assert rain['water_impacts' if view == 'puddle' else 'solid_impacts'] >= (3 if view == 'puddle' else 1)
            if view == 'rock':
                fixture = json.loads((root / 'contact-views/rock.json').read_text(encoding='utf-8-sig'))
                rock = next(b for b in fixture['collision']['boxes'] if b['name'] == 'Desert rock | cluster 01 piece 01')
                assert any(c['water'] == 0 and all(abs(c['point'][axis] - rock['center'][axis]) < rock['half_extents'][axis] + .2
                           for axis in range(3)) for c in rain['contacts']), (api, 'No impact on the actual close rock')
            records[-1].update(solid=rain['solid_impacts'], water=rain['water_impacts'])
        compare(f'contacts/{view}')

    haze = []
    for api in apis:
        off, stem = read('haze-off', api)
        hybrid(off)
        on_path = root / 'views-1' / f'16x9-night-{api}-runtime'
        on = json.loads(on_path.with_suffix('.json').read_text())
        assert off['precipitation']['contacts'] == on['precipitation']['contacts']
        a, b = (Image.open(p).convert('RGB') for p in (on_path.with_suffix('.png'), stem.with_suffix('.png')))
        delta = ImageChops.difference(a, b)
        mae = sum(ImageStat.Stat(delta).mean) / 3
        assert 0 < mae < 3, (api, mae)
        # Nearby ground/actors occupy the lower image; the extra atmosphere must leave it alone.
        lower = delta.crop((0, a.height * 3 // 4, a.width, a.height))
        assert sum(ImageStat.Stat(lower).mean) / 3 < .05
        haze.append(dict(api=api, mae_255=mae, bounds=delta.getbbox()))
    compare('haze-off')

    for style in ('cp2077-v4', 'current'):
        for host in ('runtime', 'editor'):
            for api in apis:
                state, _ = read(f'source-controls/{style}', api, host)
                rain, audio = state['precipitation'], state['weather_audio']
                assert rain.get('style', 'current') == style
                assert 'distant_haze' not in rain and 'secondary_drops_simulated' not in rain
                assert audio['source'] == ('cp2077-original-rain/v1' if style == 'cp2077-v4' else 'colosseum-rain-dance/v1')
                if style == 'current':
                    assert rain['drops'] > 0 and rain['mist_quads'] > 0 and rain['spray_quads'] > 0
                else:
                    assert rain['drops'] == 21845 and rain['far_triangles'] == 15000
            compare(f'source-controls/{style}', host)

    report = dict(status='passed', captures=records, api_image_differences=differences, haze_ab=haze,
                  performance='Functional verification; no frame-time qualification.')
    (root / 'native-verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(status='passed', captures=len(records), max_api_mae_255=max(d['mae_255'] for d in differences), haze_ab=haze)))


if __name__ == '__main__':
    main()
