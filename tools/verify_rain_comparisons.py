"""Check real same-process scene switches, source selection and GPU lifetime."""
import argparse
import json
from pathlib import Path

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('trace', type=Path)
    parser.add_argument('--api', required=True)
    parser.add_argument('--launch-style', default='current')
    parser.add_argument('--launch-audio', default='current')
    parser.add_argument('--descriptor', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    comparisons = json.loads((root / 'config/scenes/rain_comparisons.json').read_text())['scenes']
    profiles = {c['id']: c for c in comparisons}
    spread_materials = set(json.loads((root / 'config/environment/rain_hybrid_experiment.json').read_text())['spread_materials'])
    main_descriptor = json.loads((root / 'phlosion.project.json').read_text())
    normal_scenes = ['fixture/scene', 'outskirt/colosseum', 'outskirt/rebuild']
    assert [s['scene_id'] for s in main_descriptor['scenes']] == normal_scenes
    descriptor = json.loads(args.descriptor.read_text(encoding='utf-8-sig'))
    assert [s['scene_id'] for s in descriptor['scenes']] == [*normal_scenes, *profiles]
    entries = {s['scene_id']: s for s in descriptor['scenes'] if s['category'] == 'Rain comparisons'}
    assert len(profiles) == len(comparisons) == len(entries) == 14
    assert descriptor['startup_scene']['scene_id'] == main_descriptor['startup_scene']['scene_id'] == 'fixture/scene'
    for key, profile in profiles.items():
        assert entries[key]['display_name'] == profile['name']
        assert entries[key]['environment_asset_id'] == 'fixture/environment'
    expected = ['fixture/scene', *profiles, 'rain/cp2077-heavy', 'rain/mix-heavy',
                'rain/hybrid-heavy', 'rain/cp2077-heavy', 'fixture/scene', 'outskirt/colosseum', 'fixture/scene']
    samples = [json.loads(line) for line in args.trace.read_text().splitlines() if line.strip()]
    assert [s['scene'] for s in samples] == expected, [s['scene'] for s in samples]
    station = samples[0]['imports'][0]['identity']
    camera = None
    resources = {}
    for s in samples:
        scene = s['scene']
        r = s['resources']
        assert s['api'] == args.api
        assert r['allocation_failures'] == 0 and r['pending_scopes'] == 0, r
        if scene in resources:
            assert (r['live_scopes'], r['payload_bytes']) == resources[scene], (scene, resources[scene], r)
        resources[scene] = (r['live_scopes'], r['payload_bytes'])
        comparison = profiles.get(scene)
        audio = s['weather_audio']
        style = comparison['visual'] if comparison else args.launch_style
        source = comparison['audio'] if comparison else args.launch_audio
        assert s['precipitation'].get('style', 'current') == style, (scene, s['precipitation'])
        assert audio['source'] == ('cp2077-original-rain/v1' if source == 'cp2077' else 'colosseum-rain-dance/v1')
        if source == 'cp2077':
            assert audio['local_voices'] == 0 and audio['wind_gain'] == 0
            assert abs(s['precipitation']['intensity']-s['rain_intensity']) < 1e-6
        if style == 'hybrid-experiment':
            rain = s['precipitation']
            assert rain['falling_rain'] == 'cp2077-v4' and not rain['r7_streaks_drawn']
            assert rain['spray_quads'] == rain['mist_quads'] == rain['glow_quads'] == 0
            assert rain['surface_rules']
            for material, rule in rain['surface_rules'].items():
                expected_response = 'spread' if material in spread_materials else 'cp2077'
                assert rule['response'] == expected_response, (scene, material, rule)
            if scene != 'outskirt/colosseum':
                assert {r['response'] for r in rain['surface_rules'].values()} == {'cp2077', 'spread'}
        if scene != 'outskirt/colosseum':
            assert s['imports'][0]['identity'] == station and len(s['environment']['fixtures']) == 15
            assert not s['story_enabled'] and not s['interior_enabled']
        else:
            assert s['imports'][0]['identity'] != station
        if comparison:
            assert s['comparison'] and s['cloud_coverage'] == .93
            if 'day_cycle_seconds' in comparison:
                assert s['day_cycling'] and 12 <= s['hour'] < 12.1
            else:
                assert not s['day_cycling'] and s['hour'] == 22
            assert abs(s['rain_intensity'] - comparison['intensity']) < 1e-8
            assert s['rain_sweeping'] == comparison['sweep']
            pose = s['exploration'].get('camera')
            assert pose is not None, 'camera evidence missing'
            if camera is None:
                camera = pose
            assert pose == camera, (scene, 'starting camera changed')
            if comparison['intensity'] == 0 and not comparison['sweep']:
                assert s['precipitation']['drops'] == s['precipitation']['far_triangles'] == s['precipitation']['impacts'] == 0
                assert audio['rain_gain'] == audio['wind_gain'] == 0
        else:
            assert not s['comparison']
    assert samples[-1]['resources']['reclaimed_bytes'] > 0
    report = {'status': 'passed', 'api': args.api, 'switch_samples': len(samples),
              'comparison_scenes': len(profiles), 'shared_station_identity': station,
              'peak_retained_bytes': max(s['resources']['payload_bytes'] for s in samples)}
    args.trace.with_name('verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report))

if __name__ == '__main__':
    main()
