"""Check native menu state, modal movement/camera gating, content and renderer parity."""
from project_renderers import APIS, REFERENCE_API
import argparse,json
from pathlib import Path
from PIL import Image, ImageStat, ImageChops

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('root',type=Path)
    p.add_argument('--screens',nargs='+',default=['root','pda','snag','mail','items','balls','party','summary','closed'])
    p.add_argument('--apis',nargs='+',default=APIS);p.add_argument('--aspects',nargs='+',default=['16x9','21x9'])
    p.add_argument('--hosts',nargs='+',default=['runtime','editor']);a=p.parse_args();rows=[];parity=[]
    for screen in a.screens:
      for aspect in a.aspects:
       images=[]
       for api in a.apis:
        for host in a.hosts:
         stem=a.root/screen/f'{aspect}-resolving-{api}-{host}';d=json.loads(stem.with_suffix('.json').read_text());s=d['exploration'];m=s['field_menu']
         expected={'balls':'items','closed':''}.get(screen,screen)
         assert d['mode']=='overworld' and d['encounter_count']==0,(stem,d['mode'])
         assert m['screen']==expected,(stem,m['screen'],expected)
         assert m['blocks_gameplay']==(screen!='closed'),stem
         assert abs(s['player'][0]+2)<.002 and abs(s['player'][2]-3)<.002,(stem,'movement leaked')
         assert abs(s['camera']['yaw'])<.001 and abs(s['camera']['pitch']-.48)<.001,(stem,'camera leaked')
         assert m['potion_count']==2 and [p['name'] for p in m['party']]==['Umbreon','Espeon'],stem
         if screen=='balls':assert m['pocket']==1 and m['options']==['CANCEL'],stem
         if screen=='pda':assert m['options']==['Snag List',"WES's e-mail",'Cancel'],stem
         im=Image.open(stem.with_suffix('.png')).convert('RGB')
         vx,vy,w,h=s['viewport']
         assert w==d['width'] and h==d['height'] and vx>=0 and vy>=0 and vx+w<=im.width and vy+h<=im.height,(stem,'viewport bounds')
         im=im.crop((vx,vy,vx+w,vy+h));scale=min(w/640,h/480)
         x=(w-640*scale) if screen=='root' else (w-640*scale)/2
         canvas=im.crop((round(x),0,round(x+640*scale),h)).resize((640,480))
         if screen in ('pda','snag','mail'):
          canvas=im.resize((640,480))
          # Green signal must reach BOTH viewport edges, including ultrawide.
          for edge in (im.crop((0,round(h*.24),max(2,round(w*.025)),round(h*.75))),
                       im.crop((round(w*.975),round(h*.24),w,round(h*.75)))):
           assert sum(g>r*1.4 and g>15 for r,g,b in edge.get_flattened_data())>edge.width*edge.height*.08,(stem,'pillarboxed PDA')
         audio=s['field_audio']
         assert audio['counts'].get('open',0)==1 and audio['peak']>.001,(stem,'missing menu sound PCM')
         pixels=canvas
         assert max(ImageStat.Stat(canvas).stddev)>18,(stem,'empty capture')
         if screen in ('pda','snag','mail'):
          header=canvas.crop((30,30,605,80));assert sum(g>r*1.2 and g>70 for r,g,b in header.get_flattened_data())>150,(stem,'missing green header')
         if screen=='items':
          frame=canvas.crop((265,40,630,450));assert sum(max(rgb)-min(rgb)<20 for rgb in frame.get_flattened_data())>1800,(stem,'missing item frame')
         if screen=='party':assert sum(g>r*1.5 and g>30 for r,g,b in canvas.get_flattened_data())>10000,(stem,'missing party panels')
         if screen!='closed':images.append((stem,pixels))
         rows.append(dict(screen=screen,aspect=aspect,api=api,host=host,passed=True))
       if images:
        base=images[0][1]
        for stem,pixels in images[1:]:
         # Full-screen PDA is deterministic; field layers tolerate different raster edges.
         error=sum(ImageStat.Stat(ImageChops.difference(pixels,base)).mean)/3
         parity.append(dict(screen=screen,aspect=aspect,capture=str(stem),mean_rgb_error=error))
         assert error<2.0,(stem,'image parity',error)
    (a.root/'qualification.json').write_text(json.dumps(dict(passed=True,cases=rows,parity=parity),indent=2)+'\n')
    print(f'PASS {len(rows)} native field-menu content/modal/parity cases')
if __name__=='__main__':main()
