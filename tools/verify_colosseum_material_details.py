"""Close, animated Inspector captures; GPU jobs deliberately run sequentially."""
from project_renderers import APIS, REFERENCE_API
import json
import os
from pathlib import Path
import subprocess
import sys
from PIL import Image, ImageChops, ImageDraw, ImageStat

ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT.parent.parent / 'Phlosion/PhlosionEngine'
OUT = ROOT / 'artifacts/material-lunge-fix/materials'
OUT.mkdir(parents=True, exist_ok=True)
env = dict(os.environ, PHLOSION_VFX_LIBRARY_ROOT=str(ROOT.parent.parent / 'VFX/VFXLibrary'),
    PHLOSION_COLOSSEUM_MODEL_ROOT='D:/ProjectData/Research/PokemonColosseum/BattleCast',
    PHLOSION_EXPLORATION_CASE='walk', PHLOSION_BACKEND_SCREENSHOT_FRAME='5')
reports = []
actors = [('espeon', 1, 0), ('espeon-shiny', 1, 0), ('poochyena', 0, -.45),
          ('poochyena-shiny', 0, -.45), ('umbreon', 0, -.3), ('umbreon-shiny', 0, -.3)]
samples = [(0.1, 20), (.7, -25), (1., 45), (1.6, -50)]
for actor, clip, offset in actors:
    sheet = Image.new('RGB', (272 * len(samples), 214 * 3))
    for column, (seconds, yaw) in enumerate(samples):
        baseline = None
        for row, api in enumerate(APIS):
            label = f'{actor}-{seconds}-{api}'
            env['PHLOSION_BACKEND_SCREENSHOT_PATH'] = str(OUT / f'{label}.png')
            args = [str(ENGINE / 'build-presentation/RelWithDebInfo/PhlosionEditor.exe'),
                f'--project={ROOT}/phlosion.project.json', f'--renderer={api}', '--hidden',
                '--no-auto-reload', '--frames=7', '--fixed-delta=0.016666667',
                f'--asset-preview=colosseum/{actor}', f'--asset-preview-animation={clip}',
                f'--asset-preview-time={seconds}', '--asset-preview-zoom=5',
                f'--asset-preview-yaw={yaw}', f'--asset-preview-target-offset-y={offset}',
                f'--state-directory={OUT}/state-{label}']
            if '--verify-only' not in sys.argv:
                with (OUT / f'{label}.log').open('w') as log:
                    result = subprocess.run(args, cwd=ENGINE, env=env, stdout=log, stderr=subprocess.STDOUT)
                assert result.returncode == 0, label
            image = Image.open(OUT / f'{label}.png').convert('RGB').crop((1160,122,1432,316))
            assert sum(max(p)-min(p) > 8 for p in image.get_flattened_data()) > 250, (label,'empty model')
            if baseline is None: baseline = image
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
            sheet.paste(image, (column*272, row*214+20))
            ImageDraw.Draw(sheet).text((column*272, row*214), f'{api} {seconds}s yaw {yaw}', fill='white')
            reports.append(dict(capture=label, mean_channel_difference=difference,
                                gem_mean_channel_difference=detail))
    sheet.save(OUT / f'{actor}-review.png')
    print('PASS', actor, '12 close captures / four poses and angles / three APIs', flush=True)
(OUT / 'report.json').write_text(json.dumps(reports, indent=2)+'\n')
