"""Verify the one-shrub native review, including content, motion and host parity."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from verify_sky_weather_clock import log_text, rows


def capture(root, group, api, host):
    path = root / group / f'16x9-noon-{api}-{host}.json'
    state = json.loads(path.read_text(encoding='utf-8-sig'))
    assert state['api'] == api and state['host'] == host, path
    x, y, w, h = state['exploration']['viewport']
    image = Image.open(path.with_suffix('.png')).convert('RGB')
    image = np.asarray(image.crop((x, y, x+w, y+h))).astype(np.int16)
    assert image.shape == (468, 832, 3), path
    trace = rows(path.with_suffix('.log'))
    assert trace and all(r['allocation_failures'] == 0 for r in trace), path
    assert not any(s in log_text(path.with_suffix('.log')) for s in
                   ('VUID-', 'Validation Error', 'DEVICE_REMOVED')), path
    if group == 'battle':
        assert {'field', 'battle'} <= {r['phase'] for r in trace}, path
        for previous, current in zip(trace, trace[1:]):
            delta = current['precipitation_seconds']-previous['precipitation_seconds']
            assert -1e-8 <= delta <= .017, (path, 'shared world clock jumped', delta)
    if host == 'runtime':
        release = [r for r in trace if r['phase'] == 'released']
        assert len(release) == 1 and release[0]['pending_scopes'] == 0, path
        assert release[0]['reclaimed_bytes'] > 6*1024*1024, path
    return state, image


def verify_shadow(root, package):
    manifest = json.loads((package/'manifest.json').read_text())
    reference = np.fromfile(package/'reference.f32', dtype='<f4').reshape(-1, manifest['vertices'], 3)
    poses = [i for i, c in enumerate(manifest['reference_cases']) if c['strength'] == .7 and c['seconds'] in (0, 6)]
    points = reference[poses].reshape(-1, 3)[:, [0, 2, 1]].copy()
    points[:, 2] *= -1; points += manifest['placement']
    first, a = capture(root, 'shadow-0', 'd3d12', 'runtime')
    second, b = capture(root, 'shadow-6', 'd3d12', 'runtime')
    camera = first['exploration']['camera']
    assert camera == second['exploration']['camera']
    forward = np.array(camera['pivot'])-camera['position']; forward /= np.linalg.norm(forward)
    right = np.cross(forward, [0, 1, 0]); right /= np.linalg.norm(right)
    up = np.cross(right, forward)
    relative = points-camera['position']; depth = relative@forward
    assert np.all(depth > 0)
    # The close review uses ExplorationCamera's 45-degree vertical FOV.
    scale = 234/np.tan(np.deg2rad(45/2))
    pixels = np.column_stack((416+(relative@right)/depth*scale, 234-(relative@up)/depth*scale))
    low = np.floor(pixels.min(0)).astype(int)-4; high = np.ceil(pixels.max(0)).astype(int)+4
    # Exclude the complete projected triangles from both poses, including their
    # transparent texels. Dilate for rasterization/filtering differences. A box
    # also hides the cast shadow visible through gaps between separate branches.
    body = Image.new('L', (832, 468)); draw = ImageDraw.Draw(body)
    triangles = np.fromfile(package/'indices.u32', dtype='<u4').reshape(-1, 3)
    for pose in pixels.reshape(2, manifest['vertices'], 2):
        for triangle in triangles:
            draw.polygon([tuple(p) for p in pose[triangle]], fill=255)
    body = np.asarray(body.filter(ImageFilter.MaxFilter(9))) > 0
    delta = np.max(np.abs(a-b), axis=2) > 8
    delta[body] = False
    changed = int(delta.sum())
    assert changed > 30, ('No moving cast shadow outside the shrub body', changed)
    assert first['environment']['sun_direction'][1] < .6
    for s in (first, second):
        f = s['environment']['foliage']
        assert f['pose_checksum'] == f['visible_pose_checksum'] == f['shadow_pose_checksum'] != '0'
    assert first['environment']['foliage']['pose_checksum'] != second['environment']['foliage']['pose_checksum']
    return dict(api='d3d12', host='runtime', moving_shadow_pixels=changed,
                excluded_projected_body_bounds=[low.tolist(), high.tolist()])


def verify(root, package, close_only=False, shadow=False, scene_switch=False):
    groups = ['time-0', 'time-6', 'off'] + ([] if close_only else ['default', 'battle'])
    report = dict(status='pass', captures=[], comparisons=[], content=[])
    images, poses = {}, {}
    manifest = json.loads((package/'manifest.json').read_text())
    for group in groups:
        poses[group] = set()
        for api in ('opengl', 'vulkan', 'd3d12'):
            for host in ('runtime', 'editor'):
                state, image = capture(root, group, api, host)
                f = state['environment']['foliage']
                assert f['enabled'] == (group != 'off'), (group, api, host)
                assert f['plants'] == 1 and f['vertices'] == 1880 and f['triangles'] == 826
                assert f['placement'] == manifest['placement']
                assert f['texture_bytes'] == 4194304
                assert f['wind_model'] == 'source-derived-cpu' and f['gust_controller'] == 'fixed-strength'
                assert state['mode'] == ('battle' if group == 'battle' else 'overworld')
                if group != 'off':
                    assert f['visible_pose_checksum'] == f['shadow_pose_checksum'] == f['pose_checksum'] != '0'
                    assert 0 < f['max_displacement'] < 2
                    if group in ('time-0', 'time-6'):
                        assert f['seconds'] == (6 if group == 'time-6' else 0)
                        assert abs(f['strength']-.7) < 1e-6
                    else:
                        assert abs(f['seconds']-state['environment']['animation_seconds']) < 1e-8
                        assert abs(f['strength']-.35) < 1e-6
                        assert f['seconds'] > (1 if group == 'battle' else .3)
                images[group, api, host] = image
                poses[group].add(f['pose_checksum'])
                report['captures'].append(dict(group=group, api=api, host=host, **f))
        assert len(poses[group]) == 1, (group, poses[group])
        reference = images[group, 'd3d12', 'runtime']
        for api in ('opengl', 'vulkan', 'd3d12'):
            for host in ('runtime', 'editor'):
                delta = np.abs(images[group, api, host]-reference)
                mae = float(delta.mean())
                assert mae < 3.5, (group, api, host, mae)
                if group.startswith('time-'):
                    # Local shrub region keeps a mostly-identical background
                    # from hiding a missing or incorrectly shaded plant.
                    assert float(delta[170:340, 250:570].mean()) < 6
                if host == 'editor':
                    assert np.abs(images[group, api, 'runtime']-images[group, api, host]).mean() < .1
                report['comparisons'].append(dict(group=group, api=api, host=host, mae_8bit=mae))
    assert poses['time-0'] != poses['time-6']
    for api in ('opengl', 'vulkan', 'd3d12'):
        for host in ('runtime', 'editor'):
            a, b, off = (images[g, api, host] for g in ('time-0', 'time-6', 'off'))
            present = np.max(np.abs(a-off), axis=2) > 8
            moving = np.max(np.abs(a-b), axis=2) > 8
            assert 10000 < present.sum() < 35000 and moving.sum() > 10000
            ys, xs = np.nonzero(present)
            assert xs.min() >= 250 and xs.max() < 590 and ys.min() >= 160 and ys.max() < 350
            # Transparent gaps must survive inside the plant's bounding box.
            occupied = float(present[ys.min():ys.max()+1, xs.min():xs.max()+1].mean())
            assert .2 < occupied < .8, (api, host, occupied)
            report['content'].append(dict(api=api, host=host, visible_pixels=int(present.sum()),
                                          moving_pixels=int(moving.sum()), occupied_fraction=occupied))
    # The independent reference cases span five strengths and three times.
    # Their envelope is a sampled clearance check, not a proof of every phase.
    source = np.fromfile(package/'reference.f32', dtype='<f4').reshape(-1, 3)
    p = source[:, [0, 2, 1]].copy(); p[:, 2] *= -1; p += manifest['placement']
    low, high = p.min(0), p.max(0)
    radial = float(np.linalg.norm(p[:, [0, 2]], axis=1).min())
    assert radial > 18.5, radial
    scene = json.loads((package.parent/'encounter.json').read_text())
    nearest = []
    for box in scene['collision']['boxes']:
        c, h = np.array(box['center']), np.array(box['half_extents'])
        gap = np.maximum(c-h-high, low-c-h)
        clearance = float(np.linalg.norm(np.maximum(gap[[0, 2]], 0)))
        assert clearance > .5, (box['name'], clearance)
        nearest.append((clearance, box['name']))
    report['sampled_clearance'] = dict(bounds=[low.tolist(), high.tolist()],
        battle_min_radius=radial, nearest_boxes=sorted(nearest)[:3])
    if shadow:
        report['cast_shadow_pixels'] = verify_shadow(root, package)
    if scene_switch:
        switches = []
        for api in ('opengl', 'vulkan', 'd3d12'):
            path = root/'scene-switch'/f'{api}-16x9'/'locations.jsonl'
            samples = [json.loads(line) for line in path.read_text(encoding='utf-8-sig').splitlines()]
            assert len(samples) == 5, path
            for i, sample in enumerate(samples):
                station = i % 2 == 0
                assert sample['scene'] == ('fixture/scene' if station else 'outskirt/colosseum')
                f = sample['environment']['foliage']
                assert f['enabled'] == station and f['plants'] == int(station), (path, i)
                resources = sample['resources']
                assert resources['pending_scopes'] == resources['allocation_failures'] == 0
                if i >= 2:
                    for key in ('live_scopes', 'payload_bytes'):
                        assert resources[key] == samples[i-2]['resources'][key], (path, i, key)
                switches.append(dict(api=api, scene=sample['scene'], foliage=f['enabled'], resources=resources))
            assert samples[-1]['resources']['reclaimed_bytes'] > 0
        report['normal_editor_scene_switches'] = switches
    identities = root/'binary-identities.json'
    if identities.exists():
        records = json.loads(identities.read_text(encoding='utf-8-sig'))
        assert isinstance(records, list), 'Use the v3 frozen-binary capture manifest'
        for item in records:
            assert hashlib.sha256(Path(item['path']).read_bytes()).hexdigest() == item['sha256'].lower(), item['path']
        report['binary_snapshot_unchanged'] = True
    (root/'foliage-verification.json').write_text(json.dumps(report, indent=2)+'\n')
    print(f"PASS foliage: {len(report['captures'])} captures, motion/cutouts/shadow poses, API/host parity and sampled clearance")


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('root', type=Path)
    ap.add_argument('package', type=Path)
    ap.add_argument('--close-only', action='store_true')
    ap.add_argument('--shadow', action='store_true')
    ap.add_argument('--scene-switch', action='store_true')
    args = ap.parse_args()
    verify(args.root, args.package, args.close_only, args.shadow, args.scene_switch)
