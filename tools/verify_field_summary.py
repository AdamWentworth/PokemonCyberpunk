"""Qualify summary navigation, model composition, move permutations and native UI content."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from PIL import Image, ImageChops, ImageStat

PHASES = ['party-entering', 'party', 'action', 'info', 'moves', 'detail', 'swapping', 'reordered',
          'espeon-moves', 'espeon-detail', 'ribbons', 'paused', 'espeon-info', 'switched']
REGIONS = {'title': (20, 42, 370, 80), 'identity': (28, 309, 212, 361),
           'content': (229, 83, 632, 450), 'model': (40, 130, 201, 281)}
PARTY_REGIONS = {'members': (38, 80, 283, 320), 'empty-slots': (295, 45, 614, 347),
                 'help': (11, 386, 409, 449), 'action': (423, 328, 606, 437)}


def dhash(im):
    p = list(im.convert('L').resize((9, 8)).get_flattened_data())
    return sum(int(p[y*9+x] > p[y*9+x+1]) << (y*8+x) for y in range(8) for x in range(8))


def canvas(path, state):
    im = Image.open(path).convert('RGB')
    x, y, w, h = state['viewport']
    assert x >= 0 and y >= 0 and x+w <= im.width and y+h <= im.height, path
    im = im.crop((x, y, x+w, y+h))
    scale = min(w/640, h/480)
    left, top = (w-640*scale)/2, (h-480*scale)/2
    return im.crop((round(left), round(top), round(left+640*scale), round(top+480*scale))).resize((640,480))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('root', type=Path)
    p.add_argument('--screens', nargs='+', default=PHASES)
    p.add_argument('--apis', nargs='+', default=APIS)
    p.add_argument('--aspects', nargs='+', default=['16x9','21x9'])
    p.add_argument('--hosts', nargs='+', default=['runtime','editor'])
    a = p.parse_args()
    reference = json.loads((Path(__file__).resolve().parent.parent/'tests/field_summary_visual_reference.json').read_text())
    cases, parity = [], []
    for phase in a.screens:
      for aspect in a.aspects:
        images = []
        for api in a.apis:
          for host in a.hosts:
            stem = a.root/phase/f'{aspect}-resolving-{api}-{host}'
            d = json.loads(stem.with_suffix('.json').read_text()); s = d['exploration']; m = s['field_menu']
            assert d['mode']=='overworld' and d['encounter_count']==0, stem
            assert m['screen']==({'party-entering':'party','party':'party','action':'party-action'}.get(phase,'summary')), stem
            assert m['blocks_gameplay'] and m['potion_count']==2, stem
            assert abs(s['player'][0]+2)<.002 and abs(s['player'][2]-3)<.002, (stem,'movement leaked')
            assert abs(s['camera']['yaw'])<.001 and abs(s['camera']['pitch']-.48)<.001, (stem,'camera leaked')
            assert s['viewport'][2:]==[d['width'],d['height']], (stem,'viewport changed')
            assert [(v['name'],v['hp']) for v in m['party']]==(
                [('Espeon',78),('Umbreon',92)] if phase=='switched' else [('Umbreon',92),('Espeon',78)]), stem
            umbreon = next(v for v in m['party'] if v['name']=='Umbreon')
            names = [v['name'] for v in umbreon['moves']]
            assert names == (['Bite','Helping Hand','Moonlight','Quick Attack'] if PHASES.index(phase)>=7
                             else ['Bite','Moonlight','Helping Hand','Quick Attack']), (stem,'move permutation')
            assert {v['name']:v['pp'] for v in umbreon['moves']}=={'Bite':25,'Moonlight':5,'Helping Hand':20,'Quick Attack':30}, stem
            im = canvas(stem.with_suffix('.png'),s)
            if phase not in ['party-entering','party','action']:
                page = 0 if phase in ['info','espeon-info','switched'] else 2 if phase in ['ribbons','paused'] else 1
                assert m['summary_page']==page and m['move_info']==(phase in ['detail','swapping','reordered','espeon-detail']), stem
                assert m['move_swap']==(1 if phase=='swapping' else -1), stem
                expected = 'Umbreon' if PHASES.index(phase)<8 else 'Espeon'
                assert m['party'][m['pokemon']]['name']==expected, stem
                model = s['field_summary_model']
                assert model['rendered'] and model['name']==expected and model['animation']==f'GC_{expected}_Idle', stem
                assert f'{expected}_SV_Colosseum' in model['resource'] and model['viewport']==[d['width'],d['height']], stem
                assert abs(model['seconds']-m['presentation']['model_seconds'])<.0001, (stem,'model clock diverged')
                if phase=='paused': assert abs(model['seconds']-79/60)<.0002, (stem,'paused model advanced')
                pane = im.crop(REGIONS['model'])
                if expected=='Espeon':
                    assert sum(r>60 and b>70 and g<r*.95 and b>g*1.1 for r,g,b in pane.get_flattened_data())>150, (stem,'missing Espeon model')
                else:
                    assert sum(r>60 and r>g*1.5 and r>b*1.5 for r,g,b in pane.get_flattened_data())>4, (stem,'missing Umbreon eyes')
                black = im.crop((30,309,210,360))
                assert sum(max(rgb)<45 for rgb in black.get_flattened_data())>3500, (stem,'missing identity panel')
            else:
                assert sum(r>g*2 and r>b*2 and r>80 for r,g,b in im.get_flattened_data())>120, (stem,'missing red party selection')
            if phase != 'party-entering':
                regions = PARTY_REGIONS if phase in ['party','action'] else REGIONS
                for name, rect in regions.items():
                    # The fine grid behind dark models aliases differently at 360 vs 468 pixels.
                    key = 'model-21x9' if name == 'model' and aspect == '21x9' else name
                    actual = dhash(im.crop(rect)); wanted = int(reference[phase][key],16)
                    assert (actual^wanted).bit_count()<=10, (stem,'expected content',name,hex(actual),hex(wanted))
            assert s['field_audio']['counts']['confirm']>=1 and s['field_audio']['peak']>.001, stem
            cases.append(dict(phase=phase,aspect=aspect,api=api,host=host,passed=True))
            images.append((stem,im))
        for stem,im in images[1:]:
            error=sum(ImageStat.Stat(ImageChops.difference(images[0][1],im)).mean)/3
            assert error<2.0, (stem,'renderer parity',error)
            parity.append(dict(capture=str(stem),mean_rgb_error=error))
    (a.root/'qualification.json').write_text(json.dumps(dict(passed=True,cases=cases,parity=parity),indent=2)+'\n')
    print(f'PASS {len(cases)} native party/summary/navigation/model/content cases')


if __name__=='__main__': main()
