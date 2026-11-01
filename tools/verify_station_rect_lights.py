"""Check native canopy source alignment/state, renderer parity and matched cost."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image
from verify_sky_weather_clock import rows, log_text
from verify_sky_weather_performance import summarize

def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--profile', type=Path, default=Path('.phlosion/outskirt-station/v1/profile.json'))
    parser.add_argument('--performance', action='store_true')
    parser.add_argument('--response', choices=('auto','native','finite-line','ltc'), default='auto')
    parser.add_argument('--shadow-filter', choices=('moments','pcf'))
    args = parser.parse_args()
    profile = read(args.profile)
    sources = [f for f in profile['fixtures'] if 'rectangle' in f]
    assert len(sources) == 6
    for group, count in ((0, 4), (1, 2)):
        fixtures = [f for f in sources if f['group'] == group]
        assert len(fixtures) == count
        first = fixtures[0]
        assert first['emission'] > 1, 'Canopy emission must survive the normalized-color limit'
        for fixture in fixtures:
            assert fixture['condition'] == 'healthy'
            assert fixture['color'] == first['color'] and fixture['emission'] == first['emission']
            assert fixture['rectangle']['radiance'] == first['rectangle']['radiance']
    images, checks = {}, []
    for api in APIS:
        for host in ('runtime', 'editor'):
            path = args.root / 'station-area' / f'16x9-night-{api}-{host}.json'
            state = read(path)
            assert state['api'] == api and state['host'] == host
            assert state['imports'][0]['identity'] == profile['geometry_identity']
            env = state['environment']
            if args.shadow_filter:
                expected_filter = 1 if args.shadow_filter == 'moments' else 0
                assert env['local_shadow_filters'] == [expected_filter]*6 + [0]*10, (api, host, 'shadow filter mismatch')
            gains = {f['id']: f['gain'] for f in env['fixtures']}
            emissions = {f['id']: f['emission'] for f in env['fixtures']}
            assert len(gains) == len(profile['fixtures'])
            packet = np.array(env['rect_lights'])
            assert packet.shape in ((64,4),(112,4)), 'Unexpected area-light packet layout'
            actual = packet[:64].reshape(16,4,4)
            expected = np.zeros((16,4,4))
            metadata = np.zeros((48,4))
            for i, fixture in enumerate(sources):
                assert gains[fixture['id']] == 1, (api, host, fixture['id'], 'working night lamp')
                assert np.allclose(emissions[fixture['id']], np.array(fixture['color']) * fixture['emission'], atol=2e-5)
                rect = fixture['rectangle']
                expected[i, 0] = [*rect['position'], rect['range']]
                expected[i, 1, :3] = rect['half_u']
                native = args.response == 'native' or (args.response == 'auto' and 'source' in rect)
                expected[i, 1, 3] = 2 if native else (0 if args.response == 'ltc' else 1)
                if native:
                    source=rect['source']
                    flags=1+2*source.get('inverse_square',True)+4*source.get('cone',False)+8*source.get('directional',False)
                    outer=source.get('outer_angle',180)
                    metadata[i*3]=[*source['axis'],flags]
                    metadata[i*3+1]=[source.get('radius',0),source.get('length',0),source.get('roughness_bias',1),source.get('attenuation_cap',0)]
                    metadata[i*3+2]=[np.cos(np.radians(source.get('inner_angle',0)*.5)),0 if outer==180 else np.cos(np.radians(outer*.5)),source.get('softness',1),source.get('intensity_scale',1)]
                expected[i, 2, :3] = rect['half_v']
                expected[i, 3, :3] = np.array(rect['radiance']) * gains[fixture['id']]
                expected[i, 3, 3] = 65535 if packet.shape[0]==112 else actual[i,3,3]
            assert np.allclose(actual, expected, atol=2e-5), (api, host, 'fixture packet mismatch')
            if packet.shape[0]==112:
                assert np.allclose(packet[64:],metadata,atol=2e-5),(api,host,'source metadata mismatch')
            assert np.max(np.abs(np.array(env['point_lights'])[[1, 3],:3])) == 0
            timing = rows(path.with_suffix('.log'))
            assert timing and all(r['allocation_failures'] == 0 for r in timing)
            assert not any(marker in log_text(path.with_suffix('.log')) for marker in ('VUID-', 'Validation Error', 'DEVICE_REMOVED'))
            x, y, w, h = state['exploration']['viewport']
            images[api, host] = np.array(Image.open(path.with_suffix('.png')).convert('RGB').crop((x, y, x+w, y+h)), dtype=float)
            checks.append({'api': api, 'host': host, 'sources': len(sources), 'active': int(np.count_nonzero(actual[:, 3, :3].max(axis=1)))})
    parity = []
    for (api, host), image in images.items():
        error = float(np.abs(image-images['d3d12', host]).mean())
        assert error < 1.5, (api, host, 'image parity', error)
        parity.append({'api': api, 'host': host, 'mae_255': error})
    host_parity = []
    for api in APIS:
        error = float(np.abs(images[api, 'runtime']-images[api, 'editor']).mean())
        assert error < 1.5, (api, 'runtime/editor image parity', error)
        host_parity.append({'api': api, 'mae_255': error})
    report = {'response': args.response, 'shadow_filter': args.shadow_filter, 'station': checks, 'parity': parity, 'host_parity': host_parity}
    if args.performance:
        performance = {}
        for api in APIS:
            values, states = {}, []
            for mode in ('area', 'old-point'):
                path = args.root / f'performance-{mode}' / f'16x9-night-{api}-runtime.log'
                state = read(path.with_suffix('.json'))
                assert (state['width'], state['height']) == (1920, 1080)
                states.append(state)
                timing = rows(path)
                assert all(r['allocation_failures'] == 0 for r in timing)
                gpu = [r['gpu_ms'] for r in timing if r['gpu_valid'] and 30 <= r['frame'] < 230]
                cpu = [r['ms'] for r in rows(path, '[BattlePerformance] ') if r['stage'] == 'host-frame' and 30 <= r['tick'] < 230]
                values[mode] = {'gpu': summarize(gpu), 'cpu': summarize(cpu)}
            for key in ('exploration', 'imports'):
                assert states[0][key] == states[1][key], (api, 'mismatched performance scene', key)
            values['gpu_median_delta_ms'] = values['area']['gpu']['median_ms'] - values['old-point']['gpu']['median_ms']
            values['cpu_median_delta_ms'] = values['area']['cpu']['median_ms'] - values['old-point']['cpu']['median_ms']
            values['within_existing_environment_review_limits'] = values['gpu_median_delta_ms'] <= 1.5 and values['cpu_median_delta_ms'] <= 2
            performance[api] = values
            print(api, 'GPU area/point/delta ms:', *(round(values[m]['gpu']['median_ms'], 3) for m in ('area', 'old-point')), round(values['gpu_median_delta_ms'], 3))
            if not values['within_existing_environment_review_limits']:
                print('REVIEW:', api, 'exceeds the existing +1.5 ms GPU / +2 ms CPU environment cost limits')
        report['performance'] = performance
    (args.root / 'station-verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print('PASS 6 aligned continuous strips, uniform blue/pink HDR emission, no duplicate canopy points, API/host parity and allocation checks')


if __name__ == '__main__':
    main()
