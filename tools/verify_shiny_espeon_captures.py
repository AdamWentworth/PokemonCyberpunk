"""Check shiny Espeon's shared hind-leg palette, native motion and renderer parity."""
import argparse
import json
import statistics
from itertools import product
from pathlib import Path

from PIL import Image
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, pixels, compare


def fur_colors(image):
    return [(r,g,b) for r,g,b in image.get_flattened_data()
            if g > r+8 and g > b+18 and g > 95]


def catalog(root):
    cases = ('espeon-shiny', 'espeon-shiny-gc-original', 'espeon-shiny-gc-idle',
             'espeon-shiny-gc-gem-idle-peak', 'espeon-shiny-gc-gem-attack-peak',
             'espeon-shiny-gc-attack-plant', 'espeon-shiny-gc-damage-knee',
             'espeon-shiny-gc-faint')
    report = []
    for case, api in product(cases, APIS):
        path = root/case/api/'capture.png'
        full = Image.open(path).convert('RGB')
        colors = fur_colors(full.crop((825,160,1175,510)))
        ratios = [r/g for r,g,b in colors]
        ratio = statistics.median(ratios)
        deciles = statistics.quantiles(ratios,n=10)
        spread = deciles[-1]-deciles[0]
        assert len(colors)>4000, (path,'fur missing',len(colors))
        assert (.3<ratio<.5 if case=='espeon-shiny' else .8<ratio<.97), (path,'wrong fur palette',ratio)
        if case!='espeon-shiny':
            assert spread<.06, (path,'regional fur colors differ',spread)
        if case in ('espeon-shiny','espeon-shiny-gc-original'):
            # Same original SV pose: the eye, gem and inner ear stay identical.
            control = Image.open(root/'espeon-shiny'/api/'capture.png').convert('RGB')
            # Erode the colored sample by one pixel to exclude antialiasing
            # against the intentionally changed fur at the surface boundary.
            selected = []
            def non_fur(p):
                return (p[2]>p[1]+20 and p[2]>p[0]+5) or (p[0]>p[1]+35 and p[0]>p[2]+10)
            for y in range(270,310):
                for x in range(910,960):
                    if all(non_fur(control.getpixel((x+dx,y+dy))) for dx,dy in product((-1,0,1),repeat=2)):
                        selected.append((control.getpixel((x,y)),full.getpixel((x,y))))
            assert len(selected)>20, (path,'eye/gem sample missing')
            assert max(max(abs(a-b) for a,b in zip(p,q)) for p,q in selected)<=1, (path,'eye/gem recolored')
        report.append(dict(case=case,api=api,fur_pixels=len(colors),median_red_green=ratio,
                           red_green_decile_spread=spread))
    (root/'fur-content-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS 24 Inspector captures: shared hind-leg palette, preserved SV eye/gem colors')


def battle(root):
    game = Path(__file__).resolve().parents[1]
    manifest = json.loads((game/'config/assets/espeon_shiny_colosseum_package.json').read_text())
    report = []
    for case, delay in (('idle',26),('espeon-gem-pulse',186),('espeon-attack-plant',236)):
        images, states = {}, {}
        for aspect,api,host in product(ASPECTS,APIS,HOSTS):
            path = root/case/f'{aspect}-resolving-{api}-{host}.json'
            capture = json.loads(path.read_text(encoding='utf-8-sig'))
            state = capture['battle']; actor = state['actors'][1]
            assert actor['model']==manifest['object'] and actor['presentation']=='native-phlo', path
            assert state['rules']['action_delay']==delay, path
            assert state['rules']['current_action']['actor']==1, path
            assert state['rules']['current_action']['vfx_cue']=='morning-sun', path
            expected = 'GC_Espeon_Idle' if case=='idle' else 'GC_Espeon_Attack'
            assert actor['animation']==expected, (path,actor['animation'])
            seconds = .753333333 if case=='idle' else (delay-32)/60
            assert abs(actor['animation_time']-seconds)<1e-5, (path,actor['animation_time'])
            w,h = ASPECTS[aspect]
            viewport = capture['exploration']['viewport'] if host=='editor' else [0,0,w,h]
            data = pixels(path.with_suffix('.png'),viewport)
            image = Image.frombytes('RGB',(w,h),data)
            # Omit HUD, sky and text; fur's yellow-green excludes the blue grid/coat.
            colors = fur_colors(image.crop((int(w*.28),int(h*.36),int(w*.75),int(h*.75))))
            assert len(colors)>100, (path,'shiny Espeon fur missing',len(colors))
            ratio = statistics.median(r/g for r,g,b in colors)
            assert .75<ratio<.97, (path,'wrong battle fur palette',ratio)
            images[aspect,api,host],states[aspect,api,host] = data,state
            report.append(dict(case=case,aspect=aspect,api=api,host=host,
                               fur_pixels=len(colors),median_red_green=ratio,seconds=actor['animation_time']))
        for aspect in ASPECTS:
            baseline = images[aspect,APIS[0],HOSTS[0]]
            reference = states[aspect,APIS[0],HOSTS[0]]
            for api,host in product(APIS,HOSTS):
                diff = compare(baseline,images[aspect,api,host])
                assert diff['mae_8bit']<1 and diff['changed_over_8_ratio']<.02, (case,api,host,diff)
                for key in ('camera','camera_subject','actors','rules','move_camera_random'):
                    assert states[aspect,api,host][key]==reference[key], (case,api,host,key)
        print('PASS',case,'12 battle captures: native motion, shared fur palette, API/host parity')
    (root/'shiny-espeon-report.json').write_text(json.dumps(report,indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--catalog',type=Path)
    parser.add_argument('--battle',type=Path)
    args = parser.parse_args()
    assert args.catalog or args.battle
    if args.catalog: catalog(args.catalog)
    if args.battle: battle(args.battle)
