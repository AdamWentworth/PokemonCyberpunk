"""Verify close-up animated model captures in the Qt editor."""
from project_renderers import APIS
import argparse
import json
import math
import os
from pathlib import Path
import subprocess
from PIL import Image, ImageChops, ImageDraw, ImageStat

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT.parent.parent / 'Phlosion/PhlosionEngine'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output-root', type=Path, default=ROOT / 'artifacts/material-lunge-fix/qt-materials')
parser.add_argument('--verify-only', action='store_true')
options = parser.parse_args()
OUT = options.output_root.resolve()
OUT.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, PHLOSION_VFX_LIBRARY_ROOT=str(ROOT.parent.parent / 'VFX/VFXLibrary'),
    PHLOSION_COLOSSEUM_MODEL_ROOT='D:/Projects/Research/Pokemon/Colosseum/BattleCast',
    PHLOSION_EXPLORATION_CASE='walk', PHLOSION_BACKEND_SCREENSHOT_FRAME='5',
    PHLOSION_BACKEND_SCREENSHOT_DEFER='0')
reports = []
actors = [('espeon', 1, 0), ('espeon-shiny', 1, 0), ('poochyena', 0, -.45),
          ('poochyena-shiny', 0, -.45), ('umbreon', 0, -.3), ('umbreon-shiny', 0, -.3)]
samples = [(0.1, 20), (.7, -25), (1., 45), (1.6, -50)]
for actor, clip, offset in actors:
    sheet = Image.new('RGB', (272 * len(samples), 214 * len(APIS)))
    for column, (seconds, yaw) in enumerate(samples):
        baseline = None
        for row, api in enumerate(APIS):
            label = f'{actor}-{seconds}-{api}'
            env['PHLOSION_BACKEND_SCREENSHOT_PATH'] = str(OUT / f'{label}.png')
            metrics = OUT / f'{label}-metrics.json'
            args = [str(ENGINE / 'build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe'),
                f'--project={ROOT}/phlosion.project.json', f'--renderer={api}',
                '--frames=7', '--fixed-delta=0.016666667',
                f'--asset-preview=colosseum/{actor}', f'--asset-preview-animation={clip}',
                f'--asset-preview-time={seconds}', '--asset-preview-zoom=5',
                f'--asset-preview-yaw={yaw}', f'--asset-preview-target-offset-y={offset}',
                f'--state-directory={OUT}/state-{label}', f'--metrics-output={metrics}']
            if not options.verify_only:
                with (OUT / f'{label}.log').open('w') as log:
                    result = subprocess.run(args, cwd=ENGINE, env=env, stdout=log, stderr=subprocess.STDOUT)
                assert result.returncode == 0, label
            report = json.loads(metrics.read_text(encoding='utf-8'))
            capture = report['capture']
            preview = report['asset_preview']
            assert capture['host'] == 'qt' and report['renderer']['backend'] == api, (label, 'wrong editor or API')
            assert preview['id'] == f'colosseum/{actor}' and preview['ready'], (label, 'wrong preview')
            assert preview['animation_index'] == clip and abs(preview['animation_time_seconds'] - seconds) < .001, (
                label, 'wrong animation pose')
            camera = preview['camera']
            dx, dy, dz = (p - t for p, t in zip(camera['position'], camera['target']))
            observed_yaw = math.degrees(math.atan2(dx, dz))
            assert abs(observed_yaw - yaw) < .01 and abs(dy) < .001, (label, 'wrong camera', camera)
            with Image.open(OUT / f'{label}.png') as screenshot:
                image = screenshot.convert('RGB')
            assert image.size == (capture['viewport_width'], capture['viewport_height']), (label, 'wrong drawable')
            assert sum(max(p)-min(p) > 8 for p in image.get_flattened_data()) > 250, (label,'empty model')
            if baseline is None:
                baseline = image
            assert image.size == baseline.size, (label, 'API drawable dimensions differ')
            difference = ImageStat.Stat(ImageChops.difference(image, baseline)).mean
            assert max(difference) < 2, (label, 'API appearance mismatch', difference)
            detail = None
            if actor == 'espeon':
                gem = [(x,y) for y in range(baseline.height) for x in range(baseline.width)
                    if (lambda r,g,b: r > 100 and r > g*1.5 and r > b*1.25)(*baseline.getpixel((x,y)))]
                assert len(gem) > 10, (label,'missing red gem')
                box = (min(x for x,y in gem)-2, min(y for x,y in gem)-2,
                       max(x for x,y in gem)+3, max(y for x,y in gem)+3)
                detail = ImageStat.Stat(ImageChops.difference(image.crop(box), baseline.crop(box))).mean
                # Allows bilinear/edge rounding, but rejects the original
                # mip-filtered gem wedge (roughly 8 levels mean error here).
                assert max(detail) < 1, (label,'gem detail differs across APIs',detail)
            tile = image.copy()
            tile.thumbnail((272, 194), Image.Resampling.LANCZOS)
            sheet.paste(tile, (column*272, row*214+20))
            ImageDraw.Draw(sheet).text((column*272, row*214), f'{api} {seconds}s yaw {yaw}', fill='white')
            reports.append(dict(capture=label, mean_channel_difference=difference,
                                gem_mean_channel_difference=detail, camera=camera))
    sheet.save(OUT / f'{actor}-review.png')
    print(f'PASS {actor}: {len(samples) * len(APIS)} close captures across {len(APIS)} APIs', flush=True)
(OUT / 'report.json').write_text(json.dumps(reports, indent=2)+'\n')
