"""Check the actual room, resident poses, dialogue/input and location transitions."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
import math
from pathlib import Path
from PIL import Image, ImageChops, ImageStat


def colors(image):
    data = image.tobytes()
    return zip(data[0::3],data[1::3],data[2::3])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--phase', required=True)
    parser.add_argument('--aspect', default='16x9')
    parser.add_argument('--apis', nargs='+', default=APIS)
    parser.add_argument('--hosts', nargs='+', default=['runtime', 'editor'])
    parser.add_argument('--depot',type=Path,default=Path('D:/ProjectData/Research/PokemonColosseum/OutskirtInterior'))
    args = parser.parse_args()
    publication = json.loads((args.depot/'interior.json').read_text(encoding='utf-8'))
    source_residents = {r['id']:r for r in publication['residents']}
    records = []
    for api in args.apis:
        for host in args.hosts:
            base = args.directory/f'{args.aspect}-resolving-{api}-{host}'
            state = json.loads(base.with_suffix('.json').read_text(encoding='utf-8-sig'))
            field = state['exploration']; room = field['interior']
            assert state['api'] == api and state['host'] == host and state['mode'] == 'overworld', base
            assert len(state['imports']) == 12, base
            outside = args.phase in ('returned','outside-menu')
            visits = 2 if args.phase in ('reentry','inside-menu') else 1
            assert room['inside'] != outside and not room['transitioning'] and room['visits'] == visits, (base, room, field['player'])
            assert field['world_map']['phase'] == 'field' and not field['encounter_requested'], base
            residents = state['animation']['interior_residents']
            assert {r['id']: r['clip'] for r in residents} == ({} if outside else {
                'patron':2,'shopkeeper':1,'visitor':3,'visitor-woman':3,'rider':11}), base
            if not outside:
                assert not state['animation']['story_actors'], base
                assert abs(field['camera']['yaw']+1) < .001, base
            assert field['story']['completed'], base
            menu = field['field_menu']
            assert bool(menu['screen']) == args.phase.endswith('-menu'), (base,menu['screen'])
            assert [(p['name'],p['hp']) for p in menu['party']] == [('Umbreon',92),('Espeon',78)], base
            if args.phase in ('entry','reentry','inside-menu'):
                assert not room['talking'] and math.dist(field['player'],[-5.358,.9,2.478]) < .04, (base,field['player'])
            elif outside:
                # The capsule settles above the source foot point on the ramp.
                assert not room['talking'] and math.dist(field['player'],[-1.3,2.052,-2.430]) < .03, (base,field['player'])
                assert field['ground'] == 0, (base,field['ground'])
            else:
                resident = 'patron' if args.phase in ('patron','choice','choice-yes','answer') else args.phase
                assert room['talking'] and room['resident'] == resident, (base,room)
                assert room['text'] and room['conversations'][resident] == 1, (base,room)
                source = source_residents[resident]
                message = source['answers'][1] if args.phase == 'answer' else source['message_id']
                assert room['text'] == publication['messages'][str(message)]['pages'][0], (base,'source dialogue')
                assert math.dist(field['velocity'],[0,0,0]) < .001, base
                if args.phase in ('choice','choice-yes'):
                    assert room['choice'] == (0 if args.phase == 'choice-yes' else 1) and not room['answered'], (base,room)
                elif args.phase == 'answer':
                    assert room['answered'] and room['answer'] == 1 and room['page'] == 0, (base,room)
                else:
                    assert room['choice'] == -1 and room['page'] == 0 and room['waiting'], (base,room)
            if args.phase in ('rider','returned','outside-menu','reentry','inside-menu'):
                assert all(v >= 1 for v in room['conversations'].values()), (base,room)
            image = Image.open(base.with_suffix('.png')).convert('RGB')
            if host == 'editor':
                x,y,w,h = field['viewport']; image = image.crop((x,y,x+w,y+h))
            assert min(image.size) >= 288 and max(ImageStat.Stat(image).stddev) > 25, base
            pixels = {}
            reference_path = args.directory/f'{args.aspect}-resolving-{REFERENCE_API}-runtime.png'
            if api != REFERENCE_API and reference_path.exists():
                reference = Image.open(reference_path).convert('RGB')
                reference = reference.resize(image.size,Image.Resampling.LANCZOS)
                pixels['reference_mean_error'] = sum(ImageStat.Stat(ImageChops.difference(image,reference)).mean)/3
                assert pixels['reference_mean_error'] < 3, (base,pixels)
            if not outside and not args.phase.endswith('-menu'):
                # A hidden Wes or solid additive overlay must not pass merely
                # because the state says the correct location is loaded.
                image = image.resize((round(image.width*468/image.height),468))
                if args.phase in ('choice','choice-yes'):
                    # Retail menu is left-anchored, with silver frame and a red
                    # Poké Ball cursor on the selected row (not a text chevron).
                    pixels['choice_frame'] = sum(min(r,g,b)>145 and max(r,g,b)-min(r,g,b)<25
                        for r,g,b in colors(image.crop((50,196,199,279))))
                    row = 211 if args.phase == 'choice-yes' else 239
                    pixels['choice_cursor'] = sum(r>100 and r>g*1.6 and r>b*1.6
                        for r,g,b in colors(image.crop((76,row,106,row+24))))
                    assert pixels['choice_frame'] > 400 and pixels['choice_cursor'] > 25, (base,pixels)
                offset = (image.width-832)//2
                image = image.crop((offset,0,offset+832,468))
                pixels['wes_blue'] = sum(b>max(40,r*1.3) and b>g*.85
                    for r,g,b in colors(image.crop((375,160,461,335))))
                assert pixels['wes_blue'] > 500, (base,pixels)
                if args.phase in ('entry','patron','choice','choice-yes','answer','reentry'):
                    pixels['counter_floor'] = sum(r>80 and g>80 and b<g*.87
                        for r,g,b in colors(image.crop((325,175,483,339))))
                    assert pixels['counter_floor'] > 10000, (base,pixels)
            records.append({'api':api,'host':host,'phase':args.phase,'path':str(base),'room':room,'pixels':pixels})
    (args.directory/f'report-{args.aspect}-{"-".join(args.apis)}-{"-".join(args.hosts)}.json').write_text(
        json.dumps({'phase':args.phase,'captures':records},indent=2)+'\n')
    print(f'PASS {args.phase}: {len(records)} expected-content captures')


if __name__ == '__main__':
    main()
