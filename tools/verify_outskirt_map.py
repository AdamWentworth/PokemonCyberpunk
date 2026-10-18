"""Expected state and recovered-map pixels for native travel captures."""
from project_renderers import APIS, REFERENCE_API
import argparse
import hashlib
import json
from pathlib import Path
from PIL import Image, ImageChops, ImageStat


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--phase', required=True)
    parser.add_argument('--aspect', default='16x9')
    parser.add_argument('--apis', nargs='+', default=APIS)
    parser.add_argument('--hosts', nargs='+', default=['runtime', 'editor'])
    parser.add_argument('--retail-reference', type=Path, default=Path(
        'D:/ProjectData/Research/PokemonColosseum/WorldMap/20261007-retail-match/exit-south.png'))
    args = parser.parse_args()
    records = []
    on_map = args.phase.endswith('map')
    completed = args.phase.startswith('completed')
    source = Image.open('D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/world-map/menu_039.png').convert('RGB')
    publication = json.loads(Path('D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/world-map/manifest.json').read_text())
    expected_edges = publication['exit_boundary']['edges_metres']
    reference = None
    if on_map:
        assert hashlib.sha256(args.retail_reference.read_bytes()).hexdigest() == '61a7118de85d59419ed64da240249d62ed116fd5a74188a2aaba7ce1716e5585'
        reference = Image.open(args.retail_reference).convert('RGB').resize((640,480),Image.Resampling.LANCZOS)
    root = Path(__file__).resolve().parents[1]
    rules = json.loads((root/'config/scenes/outskirt_willie_battle_rules.json').read_text())
    profile = json.loads((root/'config/scenes/outskirt_field_menu.json').read_text())
    party = rules['pokemon'][:2]
    for pokemon in party:
        pokemon['hp'] = pokemon.get('hp',pokemon['max_hp'])
        pokemon['held_item'] = pokemon.get('held_item','')
        pokemon['summary'] = profile['pokemon'][pokemon['name']]
        for move in pokemon['moves']:
            move['max_pp'] = move['pp']; move['pp'] = move.get('current_pp',move['pp'])
    for api in args.apis:
        for host in args.hosts:
            base = args.directory / f'{args.aspect}-resolving-{api}-{host}'
            state = json.loads(base.with_suffix('.json').read_text(encoding='utf-8-sig'))
            field = state['exploration']; travel = field['world_map']; story = field['story']
            assert state['api'] == api and state['host'] == host and state['mode'] == 'overworld', base
            assert travel['phase'] == ('map' if on_map else 'field') and travel['fade'] == 0, (base, travel)
            assert travel['visits'] == (2 if args.phase.startswith('second') else 1), (base, travel)
            assert travel['destinations'] == ['outskirt-stand'] and travel['selected'] == 'outskirt-stand', base
            assert len(travel['exit_edges']) == len(expected_edges) == 4, base
            assert all(abs(a-b)<.00001 for edge,expected in zip(travel['exit_edges'],expected_edges)
                       for p,q in zip(edge,expected) for a,b in zip(p,q)), (base,'retail exit geometry')
            assert not story['active'] and story['completed'] == completed and story['pending'] != completed, base
            assert story['play_count'] == int(completed) and not story['skipped'], base
            assert not field['can_interact'] and field['field_menu']['screen'] == '', base
            if on_map:
                x, _, z = field['player']
                assert travel['crossed_edge'] == 0 and abs(travel['crossing'][1]-9.61586533)<.00001, base
                assert 9.6158 <= z < 9.72, (base, field['player'])
                assert field['input']['applied_move'] == [0,0] and not field['input']['run'], base
            else:
                assert abs(field['player'][0]-.1)<.01 and abs(field['player'][2]-8)<.01, (base, field['player'])
            assert field['field_menu']['party'] == party, base
            assert field['field_menu']['potion_count'] == rules['potion_count'], base
            image = Image.open(base.with_suffix('.png')).convert('RGB')
            if host == 'editor':
                x,y,w,h = field['viewport']; image = image.crop((x,y,x+w,y+h))
            assert min(image.size)>=288 and max(ImageStat.Stat(image).stddev)>20, base
            error = None; ui_errors = {}
            if on_map:
                # Uncovered terrain rectangle must match the recovered map;
                # this fails for a blank, stale field, inverted or stretched UI.
                w,h=image.size; scale=min(w/640,h/480); ox=(w-640*scale)/2; oy=(h-480*scale)/2
                rect=(200,100,450,230)
                crop=image.crop(tuple(round(v) for v in (ox+rect[0]*scale,oy+rect[1]*scale,ox+rect[2]*scale,oy+rect[3]*scale)))
                expected=source.crop(rect).resize(crop.size,Image.Resampling.BILINEAR)
                error=sum(ImageStat.Stat(ImageChops.difference(crop,expected)).mean)/3
                assert error<15, (base, 'map pixels', error)
                normalized=image.crop(tuple(round(v) for v in (ox,oy,ox+640*scale,oy+480*scale))).resize((640,480),Image.Resampling.LANCZOS)
                # Compare pixels actually changed by the retail UI, so the map
                # underneath cannot make a missing panel/font/button pass.
                for name,rect in {'photograph':(14,329,166,441),
                                  'description':(184,312,610,447),
                                  'buttons':(516,32,636,100),
                                  'crosshair_horizontal':(20,265,480,269),
                                  'crosshair_vertical':(523,5,527,235)}.items():
                    expected=reference.crop(rect)
                    channels=ImageChops.difference(expected,source.crop(rect)).split()
                    mask=ImageChops.lighter(ImageChops.lighter(channels[0],channels[1]),channels[2]).point(lambda v:255 if v>45 else 0)
                    diff=ImageChops.difference(normalized.crop(rect),expected)
                    ui_errors[name]=sum(ImageStat.Stat(diff,mask).mean)/3
                    assert ui_errors[name]<25, (base,name,ui_errors[name])
                red=sum(r>200 and g<100 and b<100 for r,g,b in normalized.crop((508,250,541,283)).get_flattened_data())
                assert red>25, (base,'missing red Outskirt diamond',red)
            records.append({'api':api,'host':host,'phase':travel['phase'],'visits':travel['visits'],
                            'map_pixel_error':error,'retail_ui_errors':ui_errors,'size':image.size,'path':str(base)})
    report=args.directory/f'report-{args.aspect}-{"-".join(args.apis)}-{"-".join(args.hosts)}.json'
    report.write_text(json.dumps({'phase':args.phase,'captures':records},indent=2)+'\n')
    print(f'PASS {args.phase}: {len(records)} expected-content captures')


if __name__ == '__main__':
    main()
