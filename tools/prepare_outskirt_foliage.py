"""Prepare one private, source-derived shrub without changing the station GLB."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import struct
import sys
import numpy as np
from PIL import Image


def color_mips(path):
    """Read the qualified WolvenKit RGBA8/sRGB export, retaining authored RGB."""
    raw=path.read_bytes()
    if (raw[:4]!=b'DDS ' or raw[84:88]!=b'DX10' or
            struct.unpack_from('<5I',raw,128)!=(29,3,0,1,0)):
        raise ValueError('Expected a single RGBA8 sRGB 2D DDS: '+str(path))
    h,w=struct.unpack_from('<II',raw,12);count=struct.unpack_from('<I',raw,28)[0]
    if (w,h,count)!=(1024,1024,11):
        raise ValueError('Unqualified foliage color dimensions/mips')
    offset=148;levels=[]
    for _ in range(count):
        level=np.frombuffer(raw,dtype=np.uint8,count=w*h*4,offset=offset).reshape(h,w,4)
        levels.append(level[::-1].copy())  # Undo WKit's row flip at every level.
        offset+=w*h*4;w=max(1,w//2);h=max(1,h//2)
    if offset!=len(raw):raise ValueError('Unexpected trailing DDS data')
    return levels


def preserve_leaf_coverage(levels,cutoff):
    """Keep at least the near silhouette's coverage with a fixed alpha test.

    This is our distance filtering policy, not a port of the retail pixel shader.
    Small final levels cannot exactly represent fractional coverage.
    """
    threshold=int(np.ceil(cutoff*255))
    target=float((levels[0][:,:,3]>=threshold).mean());report=[]
    for index,level in enumerate(levels):
        original=level[:,:,3].copy();gain=1.
        if index:
            histogram=np.bincount(original.ravel(),minlength=256)
            coverage=np.cumsum(histogram[::-1])[::-1]/original.size
            # A threshold between adjacent alpha values gives the closest
            # achievable coverage. Prefer no correction when it already matches.
            choices=[(abs(float(coverage[k])-target),abs(np.log(threshold/k)),k) for k in range(1,256)]
            _,_,k=min(choices);gain=max(1.,(threshold-.25)/k)
            level[:,:,3]=np.clip(np.floor(original.astype(float)*gain+.5),0,255).astype(np.uint8)
        actual=float((level[:,:,3]>=threshold).mean())
        report.append(dict(size=[level.shape[1],level.shape[0]],alpha_gain=gain,
                           source_coverage=float((original>=threshold).mean()),coverage=actual))
    return report


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--research',type=Path,required=True)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--appearance-profile',type=Path,default=Path.home()/'Desktop/Outskirt Stand concept/00_references/desert_detail_v01/json/sagebrush.fp.json')
    a=ap.parse_args()
    root=a.research/'evidence/desert-foliage'
    for name in ('decoded-wind.json','wind-math-verification.json','buffer-writer-audit.json'):
        if not json.loads((root/name).read_text())['passed']:
            raise ValueError('Unqualified source evidence: '+name)
    sys.path.insert(0,str(a.research/'tools'))
    from foliage_wind_math import authored_state, advance_phases, load_noise
    from verify_foliage_wind_math import evaluate
    profiles=json.loads((root/'decoded-wind.json').read_text())['profiles']
    source=next(Path(p) for p in profiles if p.endswith('atriplex_bigest_b.mesh.json'))
    profile=profiles[str(source)]
    mesh=json.loads(source.read_text())['Data']['RootChunk']['renderResourceBlob']['Data']
    header=mesh['header'];chunk=header['renderChunkInfos'][0]
    raw=base64.b64decode(mesh['renderBuffer']['Bytes'],validate=True)
    n=chunk['numVertices'];offsets=chunk['chunkVertices']['byteOffsets']['Elements']
    scale=np.array([header['quantizationScale'][c] for c in 'XYZ'],dtype=np.float32)
    offset=np.array([header['quantizationOffset'][c] for c in 'XYZ'],dtype=np.float32)
    pos=np.maximum(np.frombuffer(raw,dtype='<i2',count=n*4,offset=offsets[0]).reshape(n,4)[:,:3].astype(np.float32)/np.float32(32767),-1)*scale+offset
    uv=np.frombuffer(raw,dtype='<f2',count=n*2,offset=offsets[1]).reshape(n,2).astype(np.float32)
    packed=np.frombuffer(raw,dtype='<u4',count=n*2,offset=offsets[2]).reshape(n,2)
    basis=[]
    for index in (0,1):
        v=np.stack([(packed[:,index]>>s)&1023 for s in (0,10,20)],axis=1).astype(np.float32)/np.float32(1023)*2-1
        basis.append(v/np.linalg.norm(v,axis=1,keepdims=True))
    normal,tangent=basis
    extra=np.frombuffer(raw,dtype='<f2',count=n*12,offset=offsets[4]).reshape(n,3,4).astype(np.float32)
    indices=np.frombuffer(raw,dtype='<u2',count=chunk['numIndices'],offset=header['indexBufferOffset']+chunk['chunkIndices']['teOffset']).astype('<u4')
    vertices=np.concatenate((pos,normal,tangent,uv,extra.reshape(n,12)),axis=1).astype('<f4')
    assert vertices.shape==(1880,23) and len(indices)==2478 and np.isfinite(vertices).all()
    a.out.mkdir(parents=True,exist_ok=True)
    (a.out/'vertices.f32').write_bytes(vertices.tobytes())
    (a.out/'indices.u32').write_bytes(indices.tobytes())
    # Restore WKit's exported row orientation to the GPU convention.
    color_path=next((root/'raw-textures').rglob('atriplex_color.dds'))
    levels=color_mips(color_path)
    appearance=json.loads(a.appearance_profile.read_text())['Data']['RootChunk']
    cutoff=round(float(appearance['cutoffAlphaMinMip']),6)
    if not 0<cutoff<1:raise ValueError('Invalid source alpha cutoff')
    coverage=preserve_leaf_coverage(levels,cutoff)
    (a.out/'color.rgba').write_bytes(levels[0].tobytes())
    (a.out/'color-mips.rgba').write_bytes(b''.join(level.tobytes() for level in levels[1:]))
    noise_path=root/'captured-textures/resource-3238.dds'
    noise_bytes=Image.open(noise_path).convert('RGBA')
    (a.out/'noise.rgba').write_bytes(noise_bytes.tobytes())
    original=np.frombuffer((root/'full-frame-buffers/event-920/vs-b8.bin').read_bytes(),dtype='<f4')[:52].reshape(13,4)
    phases=[float(original[5,3]),float(original[7,3]),float(original[9,2])]
    config=dict(schema='cyberpunk-foliage-v1',id='atriplex-bigest-b-wind-v2',vertices=n,indices=len(indices),
                color_size=[levels[0].shape[1],levels[0].shape[0]],noise_size=list(noise_bytes.size),state=original.tolist(),profile=profile,
                alpha_cutoff=cutoff,color_mips=coverage,mip_policy='authored RGB, coverage-preserving alpha',
                placement=[11,0,-22],strength=.35,source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),
                source_shader='224f3ae1cd5fb003',shader_clock='source speeds per second; retail hitch clamp/gust controller unresolved',
                texture_budget_bytes=6*1024*1024,recipe_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest())
    # Immutable external equation oracle: retained DXIL instruction evaluator.
    lines=(root/'material/disassembly/224f3ae1cd5fb003.txt').read_text(encoding='utf-8-sig').splitlines()
    noise=load_noise(noise_path);cases=[];reference=[]
    world=np.array([213.217,-176.321],dtype=np.float32)
    for strength in (0,.1,.35,.7,1):
        for seconds in (0,6,12):
            state=authored_state(profile,strength,advance_phases(profile,strength,phases,seconds),(.35,.93675,0),original)
            answer=evaluate(lines,pos,normal,tangent,extra[:,1],extra[:,2],state,world,np.float32(int(world[0]*131072)),noise,False)
            assert np.isfinite(answer).all()
            reference.append(answer.astype('<f4'))
            cases.append(dict(strength=strength,seconds=seconds))
    (a.out/'reference.f32').write_bytes(np.asarray(reference,dtype='<f4').tobytes())
    config['reference_cases']=cases
    inputs=[source,noise_path,root/'decoded-wind.json',root/'full-frame-buffers/event-920/vs-b8.bin',
            color_path,root/'material/disassembly/224f3ae1cd5fb003.txt',
            a.research/'tools/foliage_wind_math.py',a.research/'tools/verify_foliage_wind_math.py',a.appearance_profile]
    config['inputs']={str(p.resolve()):hashlib.sha256(p.read_bytes()).hexdigest() for p in inputs}
    config['files']={name:hashlib.sha256((a.out/name).read_bytes()).hexdigest() for name in ('vertices.f32','indices.u32','color.rgba','color-mips.rgba','noise.rgba','reference.f32')}
    (a.out/'manifest.json').write_text(json.dumps(config,indent=2)+'\n')
    print(json.dumps(dict(prepared=str(a.out),vertices=n,triangles=len(indices)//3,reference_cases=len(cases),color_size=config['color_size'],mip_levels=len(levels),alpha_cutoff=cutoff)))


if __name__=='__main__':main()
