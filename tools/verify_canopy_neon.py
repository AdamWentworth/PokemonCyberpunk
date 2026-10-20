"""Verify native wet light reflections, angular response, puddles and optical halo."""
import argparse
import json
import math
from pathlib import Path
import numpy as np
from PIL import Image


def capture(root, group, preset='night', api='d3d12'):
    path=root/group/f'16x9-{preset}-{api}-runtime.json'
    state=json.loads(path.read_text(encoding='utf-8-sig'))
    scene=state['exploration'];x,y,w,h=scene['viewport']
    pixels=np.asarray(Image.open(path.with_suffix('.png')).convert('RGB').crop((x,y,x+w,y+h)),dtype=float)
    return state,scene,pixels


def basis(scene):
    c=scene['camera'];yaw,pitch=c['yaw'],c['pitch']
    forward=np.array([-math.sin(yaw)*math.cos(pitch),-math.sin(pitch),-math.cos(yaw)*math.cos(pitch)])
    right=np.array([math.cos(yaw),0,-math.sin(yaw)])
    return np.array(c['position']),forward,right,np.cross(right,forward)


def reflection_masks(scene, shape, sources):
    h,w=shape[:2];eye,forward,right,up=basis(scene)
    y,x=np.mgrid[:h,:w];scale=2*math.tan(math.pi/8)/h
    rays=forward+(x[...,None]+.5-w/2)*scale*right-(y[...,None]+.5-h/2)*scale*up
    distance=-eye[1]/np.where(abs(rays[...,1])>1e-9,rays[...,1],1e-9)
    floor=eye+distance[...,None]*rays
    valid=(rays[...,1]<-.01)&(floor[...,2]>-15.5)&(floor[...,2]<3)&(floor[...,0]>-24)&(floor[...,0]<-8)
    # Exclude the player's silhouette; the tested foreground is otherwise clear.
    valid &= abs(x-w/2)>w*.07
    reflected=rays.copy();reflected[...,1]*=-1
    masks={0:np.zeros((h,w),bool),1:np.zeros((h,w),bool)}
    for source in sources:
        r=source['rectangle'];center=np.array(r['position']);u=np.array(r['half_u']);v=np.array(r['half_v'])
        normal=np.cross(u,v);normal/=np.linalg.norm(normal)
        denom=reflected@normal
        travel=((center-floor)@normal)/np.where(abs(denom)>1e-9,denom,1e-9)
        hit=floor+travel[...,None]*reflected-center
        inside=(travel>0)&((floor-center)@normal>0)&(abs(hit@u/(u@u))<.96)&(abs(hit@v/(v@v))<1)
        masks[source['group']] |= inside&valid
    return masks,valid


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root',type=Path)
    args=parser.parse_args()
    profile=json.loads(Path('.phlosion/outskirt-station/v1/profile.json').read_text())
    sources=[f for f in profile['fixtures'] if 'rectangle' in f]
    result={}
    for group,off_group in [('station-area','lights-off'),('oblique','oblique-off')]:
        state,scene,on=capture(args.root,group);off_state,off_scene,off=capture(args.root,off_group)
        assert scene['camera']==off_scene['camera'] and state['imports']==off_state['imports']
        masks,ground=reflection_masks(scene,on.shape,sources)
        delta=on-off;measure={}
        for color,channel,label in [(0,0,'pink'),(1,2,'blue')]:
            mask=masks[color]
            assert mask.sum()>8,(group,label,'projected emitter not in frame',int(mask.sum()))
            brightness=float(np.median(delta[...,channel][mask]))
            assert brightness>12,(group,label,'missing reflection in independently predicted mirror footprint',brightness)
            measure[label]={'pixels':int(mask.sum()),'median_channel_delta_255':brightness,
                            'pixel_center_xy':np.argwhere(mask)[:,::-1].mean(axis=0).tolist()}
        result[group]=measure
    assert abs(result['station-area']['pink']['pixel_center_xy'][0]-result['oblique']['pink']['pixel_center_xy'][0])>10
    state,scene,on=capture(args.root,'station-area')
    _,_,no_bloom=capture(args.root,'bloom-off')
    _,_,no_puddles=capture(args.root,'puddles-off')
    dry,_,_=capture(args.root,'dry')
    masks,ground=reflection_masks(scene,on.shape,sources)
    puddle_delta=np.abs(on-no_puddles).mean(axis=-1)
    assert np.count_nonzero(ground&(puddle_delta>3))>100,'Puddle material has no visible response'
    # A halo must add colored pixels just outside the visible front fascia.
    front=next(f for f in sources if f['id']=='canopy-pink-south')['rectangle']
    eye,fwd,right,up=basis(scene);h,w=on.shape[:2]
    corners=[np.array(front['position'])+a*np.array(front['half_u'])+b*np.array(front['half_v']) for a in (-1,1) for b in (-1,1)]
    coords=[]
    for p in corners:
        d=p-eye;scale=h/(2*math.tan(math.pi/8)*(d@fwd))
        coords.append((w/2+(d@right)*scale,h/2-(d@up)*scale))
    bounds=np.array(coords);left,top=np.floor(bounds.min(axis=0)).astype(int);right_edge,bottom=np.ceil(bounds.max(axis=0)).astype(int)
    y,x=np.mgrid[:h,:w]
    halo=(x>left+5)&(x<right_edge-5)&(y>=top-5)&(y<=bottom+5)&((y<top-1)|(y>bottom+1))
    halo_gain=float(np.mean((on-no_bloom)[...,0][halo]))
    assert halo_gain>.5,('missing pink halo',halo_gain)
    # Both captures already contain all emissive sources; only the post effect changes.
    assert np.quantile(np.abs(on-no_bloom).mean(axis=-1)[h//2:],.5)<1,'Bloom changed broad unlit ground'
    result['puddle_changed_pixels']=int(np.count_nonzero(ground&(puddle_delta>3)))
    result['halo_red_gain_255']=halo_gain
    assert dry['environment']['surface_wetness']==0 and dry['environment']['puddle_amount']==0
    assert state['environment']['surface_wetness']>.55 and state['environment']['puddle_amount']>.02
    (args.root/'neon-verification.json').write_text(json.dumps(result,indent=2)+'\n')
    print('PASS front/oblique analytic light reflections, puddle response, dry state and localized bloom')
    print(json.dumps(result))


if __name__=='__main__':main()
