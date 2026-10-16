"""Check the reproduced canopy seam and native wet/dry/source/water controls."""
import argparse
import json
import math
from pathlib import Path

import numpy as np

from verify_canopy_neon import basis, capture, reflection_masks


def edge_samples(scene, pixels, bounds):
    eye, forward, right, up = basis(scene)
    h, w = pixels.shape[:2]
    # Independently project the actual shelter boundary, excluding the player.
    points = np.array([[x, 0, bounds[3]] for x in np.linspace(bounds[0]+1, bounds[2]-1, 120)])
    d = points-eye
    scale = h/(2*math.tan(math.pi/8)*(d@forward))
    x = np.rint(w/2+(d@right)*scale).astype(int)
    y = np.rint(h/2-(d@up)*scale).astype(int)
    valid = (x>2)&(x<w-3)&(y>3)&(y<h-4)&(np.abs(x-w/2)>w*.09)
    x, y = x[valid], y[valid]
    assert len(x)>30, 'Shelter edge outside view'
    return float(np.median(np.abs(pixels[y+2,x]-pixels[y-2,x]).mean(axis=-1)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--baseline', type=Path, help='Prior continuous-canopy captures for dry and rough-ground comparisons')
    args = parser.parse_args()
    profile = json.loads(Path('.phlosion/outskirt-station/v1/profile.json').read_text())
    before, scene, old = capture(args.root, 'before-edge')
    after, fixed_scene, fixed = capture(args.root, 'after-edge')
    assert scene['camera']==fixed_scene['camera'] and before['imports']==after['imports']
    bounds = profile['shelter_bounds'][0]
    old_jump, new_jump = (edge_samples(scene, p, bounds) for p in (old, fixed))
    assert old_jump>8, ('Failed to reproduce hard wetness edge', old_jump)
    assert new_jump<old_jump*.3, ('Hard shelter edge remains', old_jump, new_jump)

    wet, front, on = capture(args.root, 'station-area')
    dry, dry_scene, dry_pixels = capture(args.root, 'dry')
    _, off_scene, off = capture(args.root, 'lights-off')
    _, water_off_scene, water_off = capture(args.root, 'puddles-off')
    assert front['camera']==dry_scene['camera']==off_scene['camera']==water_off_scene['camera']
    assert dry['environment']['surface_wetness']==0 and dry['environment']['puddle_amount']==0
    assert wet['environment']['surface_wetness']>.55 and wet['environment']['puddle_amount']>.02
    sources = [f for f in profile['fixtures'] if 'rectangle' in f]
    masks, ground = reflection_masks(front, on.shape, sources)
    water_delta = np.abs(on-water_off).mean(axis=-1)
    water = ground&(water_delta>3)
    assert np.count_nonzero(water)>100, 'Standing water lost its visible response'
    reflected_water = water&(masks[0]|masks[1])
    assert reflected_water.sum()>10, 'No water within reflected strip footprint'
    source_delta = (on-off).max(axis=-1)
    assert np.median(source_delta[reflected_water])>12, 'Water is not responding to source lights'
    report = {'shelter_edge_jump_255': {'before':old_jump, 'after':new_jump},
              'visible_water_pixels':int(water.sum()),
              'reflected_water_pixels':int(reflected_water.sum()),
              'water_source_delta_255':float(np.median(source_delta[reflected_water])),
              'wet_dry_ground_difference_255':float(np.abs(on-dry_pixels)[ground].mean())}
    if args.baseline:
        _, old_dry_scene, old_dry = capture(args.baseline, 'dry')
        old_wet, old_front, old_rough = capture(args.baseline, 'puddles-off')
        assert old_dry_scene['camera']==dry_scene['camera'] and old_front['camera']==front['camera']
        assert old_wet['environment']['rect_lights']==wet['environment']['rect_lights'], 'Light energy changed'
        dry_error = float(np.abs(dry_pixels-old_dry).mean())
        assert dry_error<.5, ('Dry scene changed', dry_error)
        mirror = (masks[0]|masks[1])&ground
        old_gloss = float(np.median(old_rough.max(axis=-1)[mirror]))
        new_gloss = float(np.median(water_off.max(axis=-1)[mirror]))
        assert new_gloss<old_gloss*.75, ('Rough ground still carries the smooth mirror coat', old_gloss, new_gloss)
        report['dry_mae_255']=dry_error
        report['rough_ground_mirror_brightness_255']={'before':old_gloss,'after':new_gloss}
    (args.root/'wet-surfaces-verification.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS shelter boundary continuity, wet/dry controls, source-responsive standing water')
    print(json.dumps(report))


if __name__=='__main__':
    main()
