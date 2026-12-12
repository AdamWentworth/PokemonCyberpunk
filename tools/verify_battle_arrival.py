"""Check opening choreography against the accepted RAM export and native images."""
from project_renderers import APIS, REFERENCE_API
import argparse
import hashlib
import json
import os
from itertools import product
from pathlib import Path
from PIL import Image, ImageChops, ImageStat
from verify_outskirt_encounter import ASPECTS, HOSTS, DISPLAY, projected_point

ROOT = Path(__file__).resolve().parents[1]
CASES = json.loads((ROOT / 'tests/fixtures/battle_arrival_cases.json').read_text())
SOURCE = json.loads((ROOT / 'config/scenes/outskirt_battle_opening.json').read_text())
BALL = json.loads((ROOT / 'config/assets/battle_pokeball.json').read_text())
TRANSITION = SOURCE['transition']['updateTicks']
CAMERA_START = TRANSITION[SOURCE['transition']['holdUpdates'] - 1]
OPENING_DURATION = CAMERA_START + SOURCE['cameraEnd']
LAUNCH = (1043, 1239, 506, 702)


def close(a, b, tolerance=2e-5):
    assert len(a) == len(b) and max(abs(x-y) for x,y in zip(a,b)) < tolerance, (a,b)


def verify(root, names, probe, only_aspect=None, *, vfx_root=None):
    totals=[]
    if vfx_root is None:
        vfx_root = Path(os.environ.get('PHLOSION_VFX_LIBRARY_ROOT') or ROOT.parents[1] / 'VFX/VFXLibrary')
    for name in names:
        case = CASES[name]
        manifest = root / name / 'manifest.json'
        legacy_editor = manifest.is_file() and json.loads(manifest.read_text(encoding='utf-8-sig')).get('editor_host') == 'legacy'
        combinations = product([only_aspect] if only_aspect else ASPECTS, APIS, HOSTS) if case.get('matrix') and not probe else [(only_aspect or '16x9',REFERENCE_API,'runtime')]
        report, images, states, ball_regions = [], {}, {}, {}
        for aspect, api, host in combinations:
            label=f'{aspect}-resolving-{api}-{host}'
            path=root/name/label
            state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
            raw=path.with_suffix('.log').read_bytes()
            log=raw.decode('utf-16' if raw.startswith(b'\xff\xfe') else 'utf-8',errors='replace')
            assert f'[ParityContract][{DISPLAY[api]}] PASS' in log, label
            assert not any(x in log for x in ('VUID-', 'Validation Error', 'DEVICE_REMOVED')), label
            assert (state['width'],state['height'])==ASPECTS[aspect], label
            frame_offset = (2 if legacy_editor else 1) if host == 'editor' else 0
            assert state['render_frame'] == case.get('frame', case['tick'] + 45) + frame_offset, label
            if name=='returned':
                assert state['mode']=='overworld' and state['last_outcome']=='aborted', label
                report.append({'capture':label,'returned':True})
                continue
            assert state['mode']=='battle', label
            b=state['battle']; t=case['tick']; a=b['arrival']
            assert b['tick']==t and a['duration_ticks']==OPENING_DURATION and a['transition_end']==TRANSITION[-1], label
            assert a['active']==(t<OPENING_DURATION), label
            assert a['ball_model']==dict(source='scarlet-violet',identity=BALL['identity'],
                                         vertices=733,triangles=1026,surface_maps=4), label
            assert b['rules']['history']==[] and b['rules']['current_action'] is None, label
            assert not b['battle_menu']['blocks_gameplay'], label
            for i, throw in ((4, 1002), (5, 465)):
                trainer=b['actors'][i]
                throwing=t<OPENING_DURATION and 0<=t-throw<70
                assert (trainer['animation_clip']==2)==throwing, (label,i)
                expected=(t-throw)/60 if throwing else t/60+i*.17
                close([trainer['animation_time']],[expected])
            if t<OPENING_DURATION:
                sample=SOURCE['camera'][max(0,t-CAMERA_START)]
                close(b['camera']['position'], [v*.1 for v in sample[:3]])
                close(b['camera']['target'], [v*.1 for v in sample[3:6]])
                close([b['camera']['fov']],[sample[6]])
                for i,start in enumerate(LAUNCH):
                    age=max(0,min(1,(t-start-50)/22))
                    scale=age*age*(3-2*age)
                    close([b['actors'][i]['arrival_scale']],[scale])
                    assert b['actors'][i]['visible']==(scale>0),label
                    close([b['actors'][i]['animation_time']],[(16+max(0,t-start-50)*.5)/30])
            if 'held' in case:
                i=case['held']; actor=b['actors'][i+4]
                assert a['held_balls'][i] and actor['animation_clip']==2, label
                close([actor['animation_time']],[(t-(1002 if i==0 else 465))/60])
            if case.get('exit'):
                assert b['recall']['active'] and b['recall']['tick']>=0, label
                assert 1454<=b['recall']['start_tick']<=1456, label
                if name=='recall': assert .5<b['recall']['scale']<.9, label
                if name=='recall-gone': assert b['recall']['scale']==0, label
            if 'burst' in case or name=='recall':
                assert b['encounter']['audio_voices']>0 and b['encounter']['audio_peak']>0, label
            x,y,w,h=b['viewport']
            image=Image.open(path.with_suffix('.png')).convert('RGB').crop((x,y,x+w,y+h))
            assert image.size==ASPECTS[aspect], label
            assert max(ImageStat.Stat(image).stddev)>10, (label,'blank image')
            content={}
            if 'actor' in case:
                actor=b['actors'][case['actor']]
                center=actor['position'][:];center[1]+=actor['focus_height']*actor['arrival_scale']
                cx,cy=projected_point(w,h,b['camera'],center)
                assert 30<cx<w-30 and 30<cy<h-30,(label,cx,cy)
                region=image.crop((cx-30,cy-30,cx+31,cy+31))
                checks={0:lambda r,g,b:max(r,g,b)<115,
                        1:lambda r,g,b:r>g+12 and b>g+10 and r>100,
                        2:lambda r,g,b:max(r,g,b)<140,
                        3:lambda r,g,b:max(r,g,b)<115,
                        4:lambda r,g,b:b>r*1.4 and b>g*1.12 and b>50,
                        5:lambda r,g,b:r>50 and r>g*1.1 and g>b*1.15 and b<140}
                content['actor_pixels']=sum(checks[case['actor']](*p) for p in region.get_flattened_data())
                assert content['actor_pixels']>35,(label,content)
            if 'burst' in case:
                cx,cy=projected_point(w,h,b['camera'],b['actors'][case['burst']]['position'])
                # Opening uses the native staged ball shot before the cut to
                # the creature root. Emergence checks the glow at that root.
                if name.endswith('-open'): cx,cy=w//2,h//2
                region=image.crop((max(0,cx-90),max(0,cy-110),min(w,cx+90),min(h,cy+25)))
                content['blue_white_effect_pixels']=sum(bl>220 and g>190 and bl>r+8 for r,g,bl in region.get_flattened_data())
                assert content['blue_white_effect_pixels']>200,(label,content)
            if 'opening' in case:
                center=b['actors'][case['opening']]['position'][:]
                center[1]=1.408484
                cx,cy=projected_point(w,h,b['camera'],center)
                region=image.crop((cx-28,cy-28,cx+29,cy+29))
                ball_regions[(aspect,api,host)]=region
                pixels=list(region.get_flattened_data())
                content['opening_white_pixels']=sum(min(p)>245 for p in pixels)
                # A release on the wrong side leaves a pink crescent of the
                # opaque shell interrupting the flash in this measured shot.
                content['opening_exposed_shell_pixels']=sum(r>g+20 and bl>g+20 for r,g,bl in pixels)
                assert content['opening_white_pixels']>200,(label,content)
                assert content['opening_exposed_shell_pixels']<10,(label,'misaligned release flash',content)
            if 'ball' in case:
                i=case['ball']
                package=vfx_root/'effects/colosseum/pokemon-sendout/poke-ball'
                source=json.loads((package/('double-player-native.vfx.json' if i<2 else 'double-enemy-native.vfx.json')).read_text())
                mesh=next(m for m in source['meshes'] if m['id']==('first' if i%2==0 else 'second')+'/optional-poke-ball')
                points=mesh['vertexFrames'][(t-LAUNCH[i])//2]
                center=[(min(p[k] for p in points)+max(p[k] for p in points))*.5 for k in range(3)]
                center[0]+=-3.5 if i<2 else 3.5
                cx,cy=projected_point(w,h,b['camera'],center)
                region=image.crop((max(0,cx-25),max(0,cy-25),min(w,cx+26),min(h,cy+26)))
                ball_regions[(aspect,api,host)]=region
                content['red_ball_pixels']=sum(r>100 and r>g*1.6 and r>b*1.3 for r,g,b in region.get_flattened_data())
                assert content['red_ball_pixels']>8,(label,content)
            images[(aspect,api,host)]=image
            states[(aspect,api,host)]=b
            report.append({'capture':label,'tick':t,'content':content,
                           'image_sha256':hashlib.sha256(path.with_suffix('.png').read_bytes()).hexdigest()})
        comparisons=[]
        for (aspect,api,host),image in images.items():
            ref=images[(aspect,REFERENCE_API,'runtime')]
            diff=ImageChops.difference(ref,image)
            mae=sum(ImageStat.Stat(diff).mean)/3
            assert mae<2.0,(name,aspect,api,host,'image parity',mae)
            close(states[(aspect,api,host)]['camera']['position'],states[(aspect,REFERENCE_API,'runtime')]['camera']['position'])
            # Qt draws the transition snapshot once before advancing the battle.
            # After fast-forward the final views must agree on temporal sampling.
            if not legacy_editor and case['tick'] > TRANSITION[-1]:
                views = states[(aspect,api,host)]['motion_history']['rendered_views']
                reference_views = states[(aspect,REFERENCE_API,'runtime')]['motion_history']['rendered_views']
                assert views == reference_views, (name, aspect, api, host, 'rendered views', views, reference_views)
            comparison={'aspect':aspect,'api':api,'host':host,'mae_8bit':mae}
            if ball_regions:
                ball_diff=ImageChops.difference(ball_regions[(aspect,REFERENCE_API,'runtime')],ball_regions[(aspect,api,host)])
                ball_mae=sum(ImageStat.Stat(ball_diff).mean)/3
                assert ball_mae<2.0,(name,aspect,api,host,'ball material parity',ball_mae)
                comparison['ball_mae_8bit']=ball_mae
            comparisons.append(comparison)
        (root/name/'report.json').write_text(json.dumps({'captures':report,'comparisons':comparisons},indent=2)+'\n')
        totals.append({'case':name,'captures':len(report),
                       'maximum_mae_8bit':max((c['mae_8bit'] for c in comparisons),default=0)})
        print(f'PASS {name}: {len(report)} native captures, source timing/content/API parity')
    (root/('summary-probe.json' if probe else 'summary.json')).write_text(json.dumps({
        'cases':totals,'captures':sum(t['captures'] for t in totals),
        'camera_recipe_sha256':hashlib.sha256((ROOT/'config/scenes/outskirt_battle_opening.json').read_bytes()).hexdigest()},indent=2)+'\n')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root',type=Path)
    parser.add_argument('--cases',nargs='+',choices=CASES,default=list(CASES))
    parser.add_argument('--probe',action='store_true')
    parser.add_argument('--aspect',choices=ASPECTS)
    args=parser.parse_args()
    verify(args.root,args.cases,args.probe,args.aspect)
