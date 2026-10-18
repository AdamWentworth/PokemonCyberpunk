"""Native rectangle-light checks: independent mirror rays, controls and API parity."""
from project_renderers import APIS, REFERENCE_API
import argparse,json,math
from pathlib import Path
import numpy as np
from PIL import Image

HOSTS=('runtime','editor')

def capture(root,group,api,host):
    path=root/group/f'16x9-noon-{api}-{host}.json'
    s=json.loads(path.read_text(encoding='utf-8-sig'))
    scene=s.get('state',s.get('exploration'))
    x,y,w,h=scene['viewport']
    image=np.array(Image.open(path.with_suffix('.png')).convert('RGB').crop((x,y,x+w,y+h)),dtype=float)
    return s,scene,image

def floor_rays(scene,w,h):
    camera=scene['camera'];eye=np.array(camera['position'])
    yaw,pitch=camera['yaw'],camera['pitch']
    forward=np.array([-math.sin(yaw)*math.cos(pitch),-math.sin(pitch),-math.cos(yaw)*math.cos(pitch)])
    right=np.array([math.cos(yaw),0,-math.sin(yaw)])
    up=np.cross(right,forward)
    y,x=np.mgrid[:h,:w];scale=2*math.tan(math.pi/8)/h
    ray=forward+(x[...,None]+.5-w/2)*scale*right-(y[...,None]+.5-h/2)*scale*up
    distance=-eye[1]/np.where(abs(ray[...,1])>1e-9,ray[...,1],1e-9)
    point=eye+distance[...,None]*ray
    valid=(ray[...,1]<-.01)&(abs(point[...,0])<24)&(abs(point[...,2])<24)&(y<h*.88)
    # Exclude any pixel hidden by one of the three known opaque fixture boxes.
    player=scene['player']
    for center in ([player[0],1.25,player[2]],[-4,1.25,-8],[4,1.25,-20]):
        low=np.array(center)-[.9,1.25,.9];high=np.array(center)+[.9,1.25,.9]
        safe=np.where(abs(ray)>1e-9,ray,1e-9)
        a=(low-eye)/safe;b=(high-eye)/safe
        near=np.minimum(a,b).max(axis=-1);far=np.maximum(a,b).min(axis=-1)
        valid &= ~((far>=np.maximum(near,0))&(near<distance))
    reflected=ray.copy();reflected[...,1]*=-1
    hit=point+reflected*(4/np.maximum(reflected[...,1],1e-9))[...,None]
    return point,hit,valid

def main():
    parser=argparse.ArgumentParser();parser.add_argument('root',type=Path);parser.add_argument('--api',choices=APIS);parser.add_argument('--host',choices=HOSTS)
    args=parser.parse_args();rows=[];images={}
    for api in ([args.api] if args.api else APIS):
      for host in ([args.host] if args.host else HOSTS):
        captures={g:capture(args.root,g,api,host) for g in ('diffuse','specular','rotated','back','off')}
        off=captures['off'][2];back=captures['back'][2]
        assert np.max(abs(back-off))<=1,(api,host,'back of emitter lit receiver')
        checks={}
        for group in ('specular','rotated'):
            s,scene,image=captures[group];h,w=image.shape[:2]
            _,hit,valid=floor_rays(scene,w,h)
            dx,dz=(1.8,.25) if group=='specular' else (.25,1.8)
            inside=(abs(hit[...,0]-4)<dx*.8)&(abs(hit[...,2]+3)<dz*.8)&valid
            outside=((abs(hit[...,0]-4)>dx+1.5)|(abs(hit[...,2]+3)>dz+1.5))&valid
            delta=(image-off).mean(axis=-1)
            assert inside.sum()>25,(api,host,group,'source projection out of view',int(inside.sum()))
            assert np.median(delta[inside])>50,(api,host,group,'missing rectangle reflection',float(np.median(delta[inside])))
            assert np.quantile(delta[outside],.99)<15,(api,host,group,'reflection escapes rectangle',float(np.quantile(delta[outside],.99)))
            # Engine PBR has a 0.16 roughness floor: the reflected outline has
            # a finite blur. Verify its world-space aspect/centroid, not a hard
            # perfect-mirror edge that this material cannot produce.
            bright=(delta>150)&valid
            assert bright.sum()>100,(api,host,group,'reflection too small')
            extents=np.quantile(hit[bright][:,[0,2]],[.05,.95],axis=0)
            span=extents[1]-extents[0];center=extents.mean(axis=0)
            assert np.max(abs(center-[4,-3]))<.5,(api,host,group,'misplaced reflection',center.tolist())
            aspect=span[0]/span[1]
            assert (aspect>2 if group=='specular' else aspect<.6),(api,host,group,'rectangle aspect lost',float(aspect))
            checks[group]={'world_aspect':float(aspect),'world_center':center.tolist(),'interior_pixels' :int(inside.sum()),'interior_median':float(np.median(delta[inside])),'outside_p99':float(np.quantile(delta[outside],.99))}
            images[(api,host,group)]=image
        diffuse=captures['diffuse'][2]-off
        assert (diffuse.mean(axis=-1)>8).sum()>1000,(api,host,'missing diffuse area illumination')
        rows.append({'api':api,'host':host,'mirror':checks,'back_max_delta':float(np.max(abs(back-off)))})
    parity=[]
    if not args.api:
      for host in ([args.host] if args.host else HOSTS):
       for group in ('specular','rotated'):
        reference=images[('d3d12',host,group)]
        for api in tuple(api for api in APIS if api != "d3d12"):
            delta=abs(images[(api,host,group)]-reference)
            mae=float(delta.mean());assert mae<1.5,(api,host,group,'API pixel divergence',mae)
            parity.append({'api':api,'host':host,'group':group,'mae':mae})
    report={'status':'pass','captures':rows,'parity':parity}
    suffix='-'+args.api if args.api else ''
    (args.root/('rect-verification'+suffix+'.json')).write_text(json.dumps(report,indent=2)+'\n')
    print('PASS rectangle reflected footprint, rotated aspect, back-face/off controls and API parity:',len(rows),'API/host pairs')
if __name__=='__main__':main()
