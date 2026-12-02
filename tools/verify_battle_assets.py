"""Check rendered battle assets, catalog coverage and native renderer parity."""
import argparse
from collections import Counter
import json
from pathlib import Path

from PIL import Image
from verify_outskirt_encounter import compare, APIS, DISPLAY

EFFECTS = ['bite-attack', 'bite-damage', 'confusion-attack', 'confusion-damage',
           'moonlight', 'morning-sun', 'reflect', 'helping-hand-attack',
           'helping-hand-special', 'quick-attack', 'swift-attack', 'swift-damage', 'swift-combined']
MODELS = ['umbreon', 'espeon', 'poochyena', 'zigzagoon', 'wes', 'willie']
MODELS += [name + '-shiny' for name in MODELS[:4]]
ALL = EFFECTS + MODELS + ['espeon-sv']


def verify(root: Path, cases: list[str], apis: list[str]) -> None:
    report = []
    for case in cases:
        reference = None
        for api in apis:
            run = root / case / api
            metrics = json.loads((run / 'metrics.json').read_text(encoding='utf-8'))
            raw = (run / 'editor.log').read_bytes()
            log = raw.decode('utf-16' if raw.startswith(b'\xff\xfe') else 'utf-8', errors='replace')
            assert f'[ParityContract][{DISPLAY[api]}] PASS' in log, (case, api)
            preview = metrics['asset_preview']
            assert metrics['renderer']['backend'] == api and preview['ready'], (case, api)
            assert preview['id'] == metrics['capture']['requested_asset'], (case, api)
            assets = metrics['project']['editor_contents']['assets']
            ids = [asset['id'] for asset in assets]
            assert len(ids) == len(set(ids)), 'Duplicate browser identities'
            for effect in EFFECTS:
                expected = 'vfx/' + ('quick-attack-damage' if effect == 'quick-attack' else effect)
                asset = next(a for a in assets if a['id'] == expected)
                assert asset['previewable'] and asset['category'].startswith('Battle VFX/'), asset
            for model in MODELS:
                asset = next(a for a in assets if a['id'] == 'colosseum/' + model)
                assert asset['previewable'] and asset['category'].startswith('Models/Colosseum/'), asset
            assert preview['animation_duration_seconds'] > .1, (case, api)
            if case in EFFECTS:
                assert preview['kind'] == 'visual-effect' and preview['active_element_count'] > 0, (case, api)
            else:
                assert preview['kind'] == 'model' and preview['vertex_count'] > 400, (case, api)
                assert preview['triangle_count'] > 200 and preview['bone_count'] > 30, (case, api)
                assert preview['texture_count'] > 0, (case, api)
            image = Image.open(run / 'capture.png').convert('RGB')
            qt = metrics['capture'].get('host') == 'qt'
            if qt:
                capture = metrics['capture']
                assert image.size == (capture['viewport_width'], capture['viewport_height']), (case, api)
                # Qt captures the asset drawable, including its neutral fill.
                crop = image
            else:
                assert image.size == (1440, 900), (case, api)
                crop = image.crop((1160, 120, 1432, 317))
            data = crop.tobytes()
            rgb = list(zip(data[0::3], data[1::3], data[2::3]))
            if qt:
                edge = rgb[:crop.width] + rgb[-crop.width:]
                background = Counter(edge).most_common(1)[0][0]
                visible = sum(max(abs(a - b) for a, b in zip(pixel, background)) > 12 for pixel in rgb)
            else:
                visible = sum(max(pixel) > 12 for pixel in rgb)
            minimum = 1000 if case.startswith('confusion-') else 400 if case not in EFFECTS else 200
            assert visible >= minimum, (case, api, 'missing preview content', visible)
            if case.startswith('bite-'):
                assert sum(b > g+25 and r > g+5 and b > r+5 for r,g,b in rgb) > 200, (case, api)
            if case == 'umbreon':
                assert sum(r > g+20 and r > b+20 for r,g,b in rgb) > 5, (case, api, 'missing red eyes')
                assert sum(r > 120 and g > 120 and b < min(r,g)-15 for r,g,b in rgb) > 20, (case,api,'missing lit rings')
            if case in ('espeon', 'espeon-sv'):
                assert sum(r > g+12 and b > g+10 for r,g,b in rgb) > 100, (case, api, 'missing purple coat')
            if case == 'umbreon-shiny':
                assert sum(b > r+25 and b > g+10 for r,g,b in rgb) > 20, (case, api, 'missing blue rings')
            if case == 'espeon-shiny':
                assert sum(g > r+10 and g > b+20 for r,g,b in rgb) > 100, (case, api, 'missing green coat')
            if case == 'poochyena-shiny':
                assert sum(r > b+30 and g > b+20 for r,g,b in rgb) > 100, (case, api, 'missing golden coat')
            if case == 'zigzagoon-shiny':
                assert sum(r > g+20 and g > b+5 for r,g,b in rgb) > 100, (case, api, 'missing orange coat')
            difference = compare(reference, data) if reference is not None else None
            if difference:
                assert difference['mae_8bit'] <= 1.5 and difference['changed_over_8_ratio'] <= .05, (case, api, difference)
            else:
                reference = data
            report.append({'case': case, 'api': api, 'id': preview['id'],
                           'visible_pixels': visible, 'difference': difference})
    (root / 'report.json').write_text(json.dumps(report, indent=2)+'\n', encoding='utf-8')
    print(f'PASS {len(report)} battle asset captures, expected content, catalog and renderer parity')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path)
    parser.add_argument('--cases', nargs='+', choices=ALL, default=ALL)
    parser.add_argument('--apis', nargs='+', choices=APIS, default=list(APIS))
    args = parser.parse_args()
    verify(args.root, args.cases, args.apis)
