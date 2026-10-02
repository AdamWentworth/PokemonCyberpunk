"""Expected ring content and three-API parity for Inspector/battle captures."""
import argparse
import json
from itertools import product
from pathlib import Path
from PIL import Image, ImageChops
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, pixels, compare


def catalog(root):
    report = []
    for variant, phase, api in product(('umbreon','umbreon-shiny'),('dim','color','peak'),APIS):
        path = root/f'{variant}-gc-rings-{phase}/{api}/capture.png'
        full = Image.open(path).convert('RGB')
        # Upper rings stay above the colored Inspector grid. The dim ear
        # region also excludes the eyes, whose colors remain unchanged.
        image = full.crop((885,190,1065,298))
        colors = list(image.get_flattened_data())
        bright = sum(max(c)>140 for c in colors)
        white = sum(min(c)>140 and max(c)-min(c)<35 for c in colors)
        yellow = sum(r>g*.9 and g>b*1.3 and r>140 for r,g,b in colors)
        teal = sum(g>r*1.2 and b>r*1.2 and min(g,b)>140 and abs(g-b)<50 for r,g,b in colors)
        assert white < 60, (path,'unwanted white flash',white)
        if phase == 'dim':
            ears = list(full.crop((885,190,1065,253)).get_flattened_data())
            assert not any(max(c)>140 for c in ears), (path,'ring pigment still visible at zero emission')
            assert bright < 250 and yellow < 200 and teal < 10, (path,'unexpected dim surface',bright,yellow,teal)
        else:
            assert 1200 < bright < 2500, (path,'missing rings or emission leaking onto fur',bright)
            assert (teal if variant.endswith('shiny') else yellow) > 1200, (path,'incorrect yellow/teal ring hue',yellow,teal)
        report.append(dict(capture=str(path),bright=bright,white=white,yellow=yellow,teal=teal))
    for variant, api in product(('umbreon','umbreon-shiny'),APIS):
        original = Image.open(root/f'{variant}/{api}/capture.png').convert('RGB')
        derivative = Image.open(root/f'{variant}-gc-original/{api}/capture.png').convert('RGB')
        box = (542,121,1432,511)
        assert ImageChops.difference(original.crop(box),derivative.crop(box)).getbbox() is None, (variant,api,'original SV clip appearance changed')
    (root/'ring-content-report.json').write_text(json.dumps(report,indent=2)+'\n')
    print('PASS 30 Inspector captures: truly dim rings, yellow/SV teal peaks, no white flash, unchanged original SV clips')


def battle(root):
    report = []
    for case in json.loads((root/'ring-cases.json').read_text(encoding='utf-8-sig')):
        images, states = {}, {}
        for aspect, api, host in product(ASPECTS,APIS,HOSTS):
            path = root/case['name']/f'{aspect}-resolving-{api}-{host}.json'
            capture = json.loads(path.read_text(encoding='utf-8-sig'))
            state = capture['battle']; actor = state['actors'][0]
            assert state['rules']['action_delay'] == case['delay']
            assert actor['presentation'] == 'native-phlo' and actor['model'] == case['model']
            assert actor['animation'] == 'GC_Umbreon_Physical'
            assert abs(actor['animation_time']-case['seconds']) < 1e-5
            width,height = ASPECTS[aspect]
            viewport = capture['exploration']['viewport'] if host=='editor' else [0,0,width,height]
            data = pixels(path.with_suffix('.png'),viewport)
            image = Image.frombytes('RGB',(width,height),data)
            region = image.crop((int(width*.43),int(height*.34),int(width*.66),int(height*.65)))
            colors = list(region.get_flattened_data())
            assert sum(max(c)<85 for c in colors) > 1000, (path,'dark Umbreon body missing')
            def ring_pixels(box):
                # Screen coordinates scale with vertical FOV across aspects.
                scaled = tuple(round(width/2+(v-416)*height/468) if i%2==0
                               else round(v*height/468) for i,v in enumerate(box))
                return list(image.crop(scaled).get_flattened_data())
            if case['name'].endswith('peak'):
                ring = ring_pixels((502,204,511,216))
                colored = sum(g>r*1.2 and b>r*1.2 and min(g,b)>110 and abs(g-b)<50 for r,g,b in ring) if case['name'].startswith('shiny') else sum(r>g*.9 and g>b*1.3 and r>110 for r,g,b in ring)
                assert colored > 30, (path,'yellow/teal forehead peak missing',colored)
                assert sum(min(c)>130 and max(c)-min(c)<25 for c in ring)<10, (path,'unwanted white peak')
            else:
                # Sample ear, tail and forehead rings, excluding the yellow
                # arena markings and eyes that lie in the wider body region.
                rings = [c for box in ((404,181,416,190),(441,179,448,189),
                                       (381,211,392,220),(431,196,439,202))
                         for c in ring_pixels(box)]
                assert not any(r>g*.9 and g>b*1.3 and r>110 for r,g,b in rings), (path,'yellow remains at trough')
                assert not any(g>r*1.2 and b>r*1.2 and min(g,b)>110 and abs(g-b)<50 for r,g,b in rings), (path,'teal remains at trough')
            images[aspect,api,host],states[aspect,api,host] = data,state
            report.append(dict(capture=str(path),seconds=actor['animation_time']))
        for aspect in ASPECTS:
            reference = images[aspect,APIS[0],HOSTS[0]]
            for api,host in product(APIS,HOSTS):
                difference = compare(reference, images[aspect,api,host])
                assert difference['mae_8bit'] < 1 and difference['changed_over_8_ratio'] < .02, (case,api,host,difference)
                # Editor viewport origin differs from the standalone window.
                comparable = lambda s: {k:v for k,v in s.items() if k != 'viewport'}
                assert comparable(states[aspect,api,host]) == comparable(states[aspect,APIS[0],HOSTS[0]]), (case,api,host,'battle state differs')
        print('PASS',case['name'],'12 battle captures / native clip and time / API and host parity')
    assert len(report) == 48
    (root/'ring-report.json').write_text(json.dumps(report,indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--catalog',type=Path)
    parser.add_argument('--battle',type=Path)
    args = parser.parse_args()
    assert args.catalog or args.battle
    if args.catalog: catalog(args.catalog)
    if args.battle: battle(args.battle)
