"""Build the private multi-species foliage package and deterministic planting plan."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import struct
import sys
import numpy as np
from PIL import Image
from prepare_outskirt_foliage import preserve_leaf_coverage
from outskirt_road_layout import clearance as road_clearance


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def dds(path):
    raw=path.read_bytes()
    if raw[:4]!=b'DDS ' or raw[84:88]!=b'DX10' or struct.unpack_from('<I',raw,128)[0] not in (28,29):
        raise ValueError('Expected RGBA8 DDS: '+str(path))
    h,w=struct.unpack_from('<II',raw,12);count=struct.unpack_from('<I',raw,28)[0]
    if w!=h or w not in (256,512,1024) or count!=int(np.log2(w))+1:raise ValueError('Unexpected mip layout')
    levels=[];offset=148
    for _ in range(count):
        levels.append(np.frombuffer(raw,np.uint8,w*h*4,offset).reshape(h,w,4)[::-1].copy())
        offset+=w*h*4;w=max(1,w//2);h=max(1,h//2)
    if offset!=len(raw):raise ValueError('Trailing DDS data')
    return levels


def mesh_lods(root):
    mesh=root['renderResourceBlob']['Data'];header=mesh['header']
    raw=base64.b64decode(mesh['renderBuffer']['Bytes'],validate=True)
    scale=np.array([header['quantizationScale'][c] for c in 'XYZ'],np.float32)
    offset=np.array([header['quantizationOffset'][c] for c in 'XYZ'],np.float32)
    result=[]
    for chunk in header['renderChunkInfos'][:3]:
        n=chunk['numVertices'];o=chunk['chunkVertices']['byteOffsets']['Elements']
        pos=np.maximum(np.frombuffer(raw,'<i2',n*4,o[0]).reshape(n,4)[:,:3].astype(np.float32)/32767,-1)*scale+offset
        uv=np.frombuffer(raw,'<f2',n*2,o[1]).reshape(n,2).astype(np.float32)
        packed=np.frombuffer(raw,'<u4',n*2,o[2]).reshape(n,2)
        basis=[]
        for i in (0,1):
            v=np.stack([(packed[:,i]>>s)&1023 for s in (0,10,20)],axis=1).astype(np.float32)/1023*2-1
            basis.append(v/np.linalg.norm(v,axis=1,keepdims=True))
        extra=np.frombuffer(raw,'<f2',n*12,o[4]).reshape(n,12).astype(np.float32)
        indices=np.frombuffer(raw,'<u2',chunk['numIndices'],header['indexBufferOffset']+chunk['chunkIndices']['teOffset']).astype('<u4')
        # The retained VS decodes TANGENT.w as UNORM*2-1. Preserve it for
        # mirrored leaf UVs; forcing +1 reverses normal detail on most cards.
        handedness=((packed[:,1]>>30).astype(np.float32)/3*2-1)[:,None]
        vertices=np.concatenate((pos,*basis,uv,extra,handedness),axis=1).astype('<f4')
        if not np.isfinite(vertices).all() or indices.max()>=n:raise ValueError('Invalid source mesh')
        result.append((vertices,indices))
    return result


def allowed(x,z,r):
    # Authoring map uses Blender XY; engine uses X,-Z. Bounds include wind room.
    y=-z
    if road_clearance(x,y) <= r+.4:return False
    if np.hypot(x,y)<18.5+r:return False
    for x0,y0,x1,y1 in ((-24,12,-8,34),(-9,18,9,32),(-4,0,9,22)):
        if x0-r<x<x1+r and y0-r<y<y1+r:return False
    return True


def placements(boxes=()):
    rng=np.random.default_rng(20771014)
    rows=[dict(species='atriplex_b',position=[11,0,-22],yaw=0,scale=1,tint=1)]
    # Loose asymmetric patches, with an open foreground and broad bare intervals.
    centers=[(-26,-21),(15,-27),(22,-12),(-25,2),(30,9),(-32,-39),(23,-43),
             (-14,-54),(40,-31),(-45,-18),(47,-2),(-44,31),(34,39),(-49,-63),
             (47,-69),(8,-82),(-31,-91),(70,-45),(-73,-49),(43,-117),(-55,-125),
             (85,12),(-90,20),(92,-105),(-97,-98),(20,-150),(-31,75),(61,82)]
    occupied=[(11,-22,2.15)]
    def clear(x,z,r):
        if not allowed(x,z,r):return False
        for box in boxes:
            cx,cy,cz=box['center'];hx,hy,hz=box['half_extents']
            if cy-hy>.8:continue
            dx=max(abs(x-cx)-hx,0);dz=max(abs(z-cz)-hz,0)
            if np.hypot(dx,dz)<r+.25:return False
        return True
    for cx,cz in centers:
        for _ in range(16):
            x,z=rng.normal([cx,cz],[4.5,3.5]);scale=float(rng.uniform(.7,1.15))
            species=str(rng.choice(['atriplex_b','atriplex_a','ephedra'],p=[.27,.45,.28]))
            # Source horizontal radii are 1.74/1.11/.64 m. Include the
            # qualified breeze envelope when reserving roots and walk space.
            radius={'atriplex_b':2.15,'atriplex_a':1.5,'ephedra':1.05}[species]*scale
            if not clear(x,z,radius) or any(np.hypot(x-a,z-b)<radius+r+.5 for a,b,r in occupied):continue
            occupied.append((x,z,radius))
            rows.append(dict(species=species,position=[round(float(x),3),0,round(float(z),3)],
                             yaw=float(rng.uniform(-np.pi,np.pi)),scale=scale,tint=float(rng.uniform(.83,1.05))))
        for _ in range(40):
            x,z=rng.normal([cx,cz],[5,4]);scale=float(rng.uniform(.8,1.4))
            if not clear(x,z,.3) or any(np.hypot(x-a,z-b)<r*.75 for a,b,r in occupied):continue
            rows.append(dict(species='grass',position=[round(float(x),3),0,round(float(z),3)],
                             yaw=float(rng.uniform(-np.pi,np.pi)),scale=scale,tint=float(rng.uniform(.8,1.03))))
    return rows


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--research',type=Path,required=True);ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--concept',type=Path,default=Path.home()/'Desktop/Outskirt Stand concept')
    ap.add_argument('--force',action='store_true');a=ap.parse_args()
    recipe=Path(__file__);manifest=a.out/'manifest.json'
    if manifest.exists() and not a.force:
        m=json.loads(manifest.read_text())
        if (m.get('recipe_sha256')==digest(recipe) and all(Path(p).is_file() and digest(Path(p))==h for p,h in m['inputs'].items())
                and all((a.out/p).is_file() and digest(a.out/p)==h for p,h in m['files'].items())):
            print('Vegetation package current: '+str(a.out));return
    sys.path.insert(0,str(a.research/'tools'))
    from decode_foliage_wind import decode
    from foliage_wind_math import authored_state
    root=a.research/'evidence/desert-foliage'
    sources=root/'source-meshes/base/environment/vegetation'
    definitions=[('atriplex_b',sources/'shrubs/atriplex/atriplex_bigest_b.mesh.json','atriplex','sagebrush'),
                 ('atriplex_a',sources/'shrubs/atriplex/atriplex_bigest_a.mesh.json','atriplex','sagebrush'),
                 ('ephedra',sources/'shrubs/ephedra/ephedra_big.mesh.json','ephedra','grass_stipa'),
                 ('grass',a.concept/'00_references/desert_scouting/json/grass_desert_low.mesh.json','atlas','grass_desert')]
    noise_path=root/'captured-textures/resource-3238.dds'
    noise=np.asarray(Image.open(noise_path).convert('RGBA'));assert noise.shape==(512,512,4)
    original_path=root/'full-frame-buffers/event-920/vs-b8.bin'
    original=np.frombuffer(original_path.read_bytes(),'<f4')[:52].reshape(13,4)
    phases=[float(original[5,3]),float(original[7,3]),float(original[9,2])]
    inputs={noise_path,original_path,Path(__file__).with_name('prepare_outskirt_foliage.py'),Path(__file__).with_name('outskirt_road_layout.py'),
            a.research/'tools/decode_foliage_wind.py',a.research/'tools/foliage_wind_math.py'}
    a.out.mkdir(parents=True,exist_ok=True);species=[];textures={}
    for name,source,atlas,appearance in definitions:
        inputs.add(source);s=json.loads(source.read_text())['Data']['RootChunk']
        wind=[p['Data']['buffer'] for p in s['parameters'] if p.get('Data',{}).get('$type')=='meshMeshParamSpeedTreeWind']
        profile=decode(base64.b64decode(wind[0],validate=True));lods=[]
        for level,(vertices,indices) in enumerate(mesh_lods(s)):
            prefix=f'{name}-lod{level}'
            (a.out/(prefix+'.f32')).write_bytes(vertices.tobytes());(a.out/(prefix+'.u32')).write_bytes(indices.tobytes())
            lods.append(dict(prefix=prefix,vertices=len(vertices),indices=len(indices)))
        app=a.concept/f'00_references/desert_detail_v01/json/{appearance}.fp.json';inputs.add(app)
        cutoff=round(float(json.loads(app.read_text())['Data']['RootChunk']['cutoffAlphaMinMip']),6)
        if atlas not in textures:
            folder=root/('raw-textures' if atlas=='atriplex' else 'dressing-v1/raw')
            paths=[next(folder.rglob(atlas+'_'+suffix+'.dds')) for suffix in ('color','normal','trans_gloss')];inputs.update(paths)
            color=dds(paths[0]);coverage=preserve_leaf_coverage(color,cutoff)
            normal=dds(paths[1])[0];trans=dds(paths[2])[0]
            # Vertex noise stays exact in the upper half. Normal data is sRGB
            # encoded to counter the texture's shared hardware decode.
            normal=np.asarray(Image.fromarray(normal).resize((512,512),Image.Resampling.BILINEAR)).copy()
            normal[:,:,1]=255-normal[:,:,1]
            linear=normal[:,:,:3].astype(float)/255
            encoded=np.where(linear<=.0031308,linear*12.92,1.055*linear**(1/2.4)-.055)
            normal[:,:,:3]=np.clip(np.rint(encoded*255),0,255).astype(np.uint8)
            normal_atlas=np.concatenate((noise,normal),axis=0)
            (a.out/(atlas+'-normal.rgba')).write_bytes(normal_atlas.tobytes())
            nmips=[];current=normal
            for size in (256,128,64,32,16,8,4,2,1):
                current=np.asarray(Image.fromarray(current).resize((size,size),Image.Resampling.BILINEAR))
                nmips.append(np.concatenate((np.repeat(current[:1],size,axis=0),current),axis=0).tobytes())
            nmips.append(current.tobytes())
            (a.out/(atlas+'-normal-mips.rgba')).write_bytes(b''.join(nmips))
            rough=np.zeros_like(trans);rough[:,:,0]=trans[:,:,0];rough[:,:,1]=255-trans[:,:,1];rough[:,:,3]=255
            (a.out/(atlas+'-surface.rgba')).write_bytes(rough.tobytes())
            (a.out/(atlas+'-color.rgba')).write_bytes(color[0].tobytes())
            (a.out/(atlas+'-color-mips.rgba')).write_bytes(b''.join(c.tobytes() for c in color[1:]))
            textures[atlas]=dict(color_size=[color[0].shape[1],color[0].shape[0]],surface_size=[trans.shape[1],trans.shape[0]],coverage=coverage)
        species.append(dict(id=name,texture=atlas,lods=lods,alpha_cutoff=cutoff,profile=profile,
                            state=authored_state(profile,.35,phases,(0,1,0),original).tolist()))
    encounter=a.out.parent/'encounter.json';inputs.add(encounter)
    rows=placements(json.loads(encounter.read_text(encoding='utf-8-sig'))['collision']['boxes'])
    config=dict(schema='cyberpunk-vegetation-v1',id='desert-dressing-v1',species=species,textures=textures,placements=rows,
                lod_distances=[20,26,42,54],strength=.35,recipe_sha256=digest(recipe),
                inputs={str(p.resolve()):digest(p) for p in sorted(inputs)},
                files={p.name:digest(p) for p in sorted(a.out.iterdir()) if p.suffix in ('.f32','.u32','.rgba')})
    manifest.write_text(json.dumps(config,indent=2)+'\n')
    print(json.dumps(dict(plants=len(rows),species={s['id']:sum(p['species']==s['id'] for p in rows) for s in species},output=str(a.out))))


if __name__=='__main__':main()
