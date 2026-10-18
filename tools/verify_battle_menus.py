"""Check restored battle views, live data, action timing, modal input and image content."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from PIL import Image, ImageChops, ImageStat
from verify_field_summary import canvas, dhash
from verify_outskirt_encounter import content as field_content, pixels

PHASES = ['party', 'info', 'paused', 'ribbons', 'espeon', 'switch', 'closed',
          'items', 'balls', 'invalid', 'queued', 'reserved', 'healed', 'returned']


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('root', type=Path)
    p.add_argument('--audio-output', action='store_true')
    p.add_argument('--screens', nargs='+', default=PHASES)
    p.add_argument('--apis', nargs='+', default=APIS)
    p.add_argument('--aspects', nargs='+', default=['16x9', '21x9'])
    p.add_argument('--hosts', nargs='+', default=['runtime', 'editor'])
    a = p.parse_args()
    references = json.loads((Path(__file__).resolve().parent.parent/'tests/field_summary_visual_reference.json').read_text())
    rows, parity = [], []
    for phase in a.screens:
      for aspect in a.aspects:
        images = []
        for api in a.apis:
          for host in a.hosts:
            stem = a.root/phase/f'{aspect}-resolving-{api}-{host}'
            d = json.loads(stem.with_suffix('.json').read_text())
            assert d['encounter_count'] == 1, stem
            if phase == 'returned':
                assert d['mode'] == 'overworld' and d['last_outcome'] == 'aborted', stem
                m = d['exploration']['field_menu']
                assert not m['blocks_gameplay'] and m['potion_count'] == 0, stem
                assert m['party'][0]['hp'] == 50 and m['party'][0]['held_item'] == 'Potion', stem
                assert [member['name'] for member in m['party']] == ['Umbreon', 'Espeon'], stem
                assert m['party'][0]['moves'][0]['pp'] == 2, (stem, 'field PP reset')
                viewport = d['exploration']['viewport'] if host == 'editor' else [0, 0, d['width'], d['height']]
                data = pixels(stem.with_suffix('.png'), viewport)
                metrics = field_content(data, *viewport[2:], 'returned')
                images.append((stem, Image.frombytes('RGB', tuple(viewport[2:]), data)))
                rows.append(dict(phase=phase, aspect=aspect, api=api, host=host, content=metrics))
                continue
            assert d['mode'] == 'battle', (stem, d['mode'])
            s = d['battle']; m = s['battle_menu']; r = s['rules']
            expected = {'info':'summary', 'paused':'summary', 'ribbons':'summary', 'espeon':'summary',
                        'switch':'message', 'closed':'', 'balls':'items', 'invalid':'message',
                        'queued':'', 'reserved':'items', 'healed':''}.get(phase, phase)
            assert m['screen'] == expected and m['blocks_gameplay'] == bool(expected), (stem, m['screen'])
            assert r['screen'] == ('resolving' if phase == 'healed' else 'command' if phase in ['closed','queued']
                                   else 'pokemon' if phase in PHASES[:6] else 'item'), (stem, r['screen'])
            assert r['actor'] == (1 if phase in ['queued','reserved','healed'] else 0), stem
            assert r['party'][0]['hp'] == (50 if phase == 'healed' else 30), (stem, 'premature healing')
            assert r['potion_count'] == (0 if phase == 'healed' else 1), (stem, 'premature inventory consumption')
            assert r['available_potions'] == (0 if phase in ['queued','reserved','healed'] else 1), stem
            assert r['party'][0]['held_item'] == 'Potion' and r['party'][0]['moves'][0]['pp'] == 2, stem
            assert [v['name'] for v in r['party'][0]['moves']] == ['Bite','Moonlight','Helping Hand','Quick Attack'], stem
            assert s['camera_mode'] != 'free', (stem, 'menu input moved free camera')
            assert s['viewport'][2:] == [d['width'], d['height']], (stem, 'viewport changed')
            assert s['battle_menu_audio']['peak'] > .001 and s['battle_menu_audio']['counts']['open'] >= 1, stem
            if a.audio_output:
                assert s['battle_menu_audio']['device_opened'] and s['battle_menu_audio']['output_requested'], (stem, 'menu SDL device did not open')
            im = canvas(stem.with_suffix('.png'), s)
            assert max(ImageStat.Stat(im).stddev) > 18, (stem, 'empty capture')
            if expected == 'summary':
                assert m['summary_page'] == (1 if phase == 'paused' else 2 if phase == 'ribbons' else 0), stem
                assert m['move_info'] == (phase == 'paused') and m['move_swap'] == -1, stem
                species = 'Espeon' if phase == 'espeon' else 'Umbreon'
                model = s['battle_summary_model']
                assert model['rendered'] and model['name'] == species and model['animation'] == f'GC_{species}_Idle', stem
                assert model['viewport'] == [d['width'], d['height']], stem
                assert abs(model['seconds']-m['presentation']['model_seconds']) < .0001, stem
                if phase == 'paused':
                    assert m['cursor'] == 1 and abs(model['seconds']-55/60) < .0002, (stem, 'paused/readonly detail changed')
                reference = references['espeon-info' if species == 'Espeon' else 'info']
                assert (dhash(im.crop((28,309,212,361))) ^ int(reference['identity'],16)).bit_count() <= 10, (stem, 'identity art')
                pane = im.crop((40,130,201,281))
                if species == 'Espeon':
                    assert sum(r>60 and b>70 and g<r*.95 and b>g*1.1 for r,g,b in pane.get_flattened_data()) > 150, (stem,'missing model')
                else:
                    assert sum(r>60 and r>g*1.5 and r>b*1.5 for r,g,b in pane.get_flattened_data()) > 4, (stem,'missing model eyes')
            elif phase == 'party':
                assert sum(g>r*1.5 and g>30 for r,g,b in im.get_flattened_data()) > 10000, (stem,'party panels missing')
            elif expected == 'items':
                assert m['pocket'] == (1 if phase == 'balls' else 0), stem
                assert m['options'] == (['POTION','CANCEL'] if phase == 'items' else ['CANCEL']), stem
                if phase == 'items':
                    assert abs(m['presentation']['progress']-11/15) < .0001, (stem, 'focus loss advanced opening animation')
                frame = im.crop((265,40,630,450))
                assert sum(max(rgb)-min(rgb)<20 for rgb in frame.get_flattened_data()) > 1800, (stem,'item frame missing')
            elif phase == 'switch': assert 'No reserves' in m['message'], stem
            elif phase == 'invalid': assert m['message'] == "It won't have any effect.", stem
            if expected: images.append((stem, im))
            rows.append(dict(phase=phase, aspect=aspect, api=api, host=host))
        for stem, im in images[1:]:
            error = sum(ImageStat.Stat(ImageChops.difference(im, images[0][1])).mean)/3
            assert error < 2, (stem, 'renderer/host parity', error)
            parity.append(dict(capture=str(stem), mean_rgb_error=error))
    (a.root/'qualification.json').write_text(json.dumps(dict(passed=True, cases=rows, parity=parity), indent=2)+'\n')
    print(f'PASS {len(rows)} native battle-menu content/action/input/parity cases')


if __name__ == '__main__': main()
