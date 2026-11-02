"""Prepare linear wet-material masks from explicitly exported source images."""
import argparse, hashlib, json
from pathlib import Path
from PIL import Image

def fnv64(data):
    value=14695981039346656037
    for b in data:value=((value^b)*1099511628211)&0xffffffffffffffff
    return f'{value:016x}'

def prepare(source,output):
    output.mkdir(parents=True,exist_ok=False)
    entries=[]
    for name,size in [('raindrops_mask',512),('rainleaks_mask',1024),('rainripples_mask',1024)]:
        path=source/(name+'.png')
        image=Image.open(path).convert('RGBA')
        if image.size!=(size,size):raise ValueError(f'Unexpected mask extent: {path}')
        data=bytearray();levels=0
        while True:
            data.extend(image.tobytes());levels+=1
            if image.size==(1,1):break
            image=image.resize((max(1,image.width//2),max(1,image.height//2)),Image.Resampling.BOX)
        file=name+'.rgba'
        (output/file).write_bytes(data)
        entries.append(dict(file=file,width=size,height=size,levels=levels,bytes=len(data),
            fnv64=fnv64(data),sha256=hashlib.sha256(data).hexdigest(),
            source_png_sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    manifest=dict(schema='cyberpunk.wet-surfaces/v1',sampling='linear-rgba8-repeat',mips='linear-box',masks=entries)
    (output/'wet.json').write_text(json.dumps(manifest,indent=2)+'\n')
    return manifest

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--exports',type=Path,required=True);p.add_argument('--output',type=Path,required=True)
    a=p.parse_args();prepare(a.exports,a.output)
