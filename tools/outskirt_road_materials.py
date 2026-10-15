"""Small opaque PBR tiles for asphalt, a layered shoulder and compacted gravel."""
import json
from pathlib import Path

import bpy
import numpy as np

from outskirt_desert_ground import noise, read_image, sample, save_map, sha, smooth, prefilter
from outskirt_station_bake import portable_material, principled


EDGE_WIDTH = 1.25
PAD = 2/128
ROAD_FILES = tuple('asphalt_old_fractured_01_300_'+c+'.png' for c in 'dnr')
GROUND_FILES = tuple(n+'_'+c+'.png' for n in
    ('sand_loose_01_300', 'gravel_01_300', 'soil_generic_sandy_01_300') for c in 'dn')


def linear(rgb):
    return np.where(rgb <= .04045, rgb/12.92, ((rgb+.055)/1.055)**2.4)


def srgb(rgb):
    return np.where(rgb <= .0031308, rgb*12.92, 1.055*np.maximum(rgb, 0)**(1/2.4)-.055)


def normal(rgb, strength):
    xy = (rgb[..., :2]*2-1)*[strength, -strength]
    n = np.dstack((xy, np.sqrt(np.maximum(.001, 1-(xy*xy).sum(axis=2)))))
    return n/np.linalg.norm(n, axis=2)[..., None]


def coverage(u, v, crack):
    d = np.clip((v-PAD)/(1-2*PAD), 0, 1)
    breakup = (noise(u, d, 17, 91, True)-.5)*.25
    breakup += (noise(u, d, 43, 71, True)-.5)*.12
    breakup -= np.clip(crack, 0, 1)*.12
    return 1-smooth(.04, .96, d+breakup*np.sin(d*np.pi))


def build(source, ground_source, output):
    source, ground_source, output = map(Path, (source, ground_source, output))
    road_inputs = {n:sha(source/n) for n in ROAD_FILES}
    ground_inputs = {n:sha(ground_source/n) for n in GROUND_FILES}
    key = sha(__file__)+sha(Path(__file__).with_name('outskirt_desert_ground.py'))
    key += json.dumps([road_inputs, ground_inputs], sort_keys=True)
    sizes = {'asphalt':{'base':(256,256),'normal':(256,256),'mr':(64,64)},
             'shoulder':{'base':(128,128),'normal':(128,128),'mr':(64,64)},
             'forecourt':{'base':(128,64),'normal':(128,64),'mr':(32,16)}}
    paths = {kind:{role:output/f'road-{kind}-{role}.png' for role in roles} for kind,roles in sizes.items()}
    cache_path = output/'road-material-cache.json'
    cache = json.loads(cache_path.read_text()) if cache_path.exists() else {}
    if cache.get('key') != key or any(not p.is_file() or sha(p) != cache.get('images',{}).get(p.name)
                                    for group in paths.values() for p in group.values()):
        road = {c:read_image(source/f'asphalt_old_fractured_01_300_{c}.png') for c in 'dnr'}
        ground = {n:{c:read_image(ground_source/f'{n}_01_300_{c}.png') for c in 'dn'}
                  for n in ('sand_loose','gravel','soil_generic_sandy')}
        means = {n:float(m['d'].mean()) for n,m in ground.items()}
        for kind, roles in sizes.items():
            for role,(w,h) in roles.items():
                u,v = np.meshgrid((np.arange(w)+.5)/w, (np.arange(h)+.5)/h)
                if kind == 'asphalt':
                    raw = prefilter(road[{'base':'d','normal':'n','mr':'r'}[role]], w)
                    if role == 'base':value = srgb(np.clip(linear(raw)*3,0,1))
                    elif role == 'normal':value = normal(raw,.7)*.5+.5
                    else:value = np.dstack((np.ones((h,w)), .70+.23*raw[...,0], np.zeros((h,w))))
                elif kind == 'shoulder':
                    d = np.clip((v-PAD)/(1-2*PAD),0,1)*EDGE_WIDTH
                    rd = sample(prefilter(road['d'],128),u,d/3)
                    sand_d = sample(prefilter(ground['sand_loose']['d'],128),u,d/3)
                    mask = coverage(u,v,1-rd.mean(axis=2)/.42)[...,None]
                    if role == 'base':
                        asphalt = linear(rd)*[.40,.39,.37]
                        grain = np.clip(sand_d.mean(axis=2)/means['sand_loose'],.3,1.6)**.83
                        sand = linear(np.array([.625,.50,.37]))*grain[...,None]
                        value = srgb(np.clip(2*(asphalt*(1-mask)+sand*mask),0,1))
                    elif role == 'normal':
                        a = normal(sample(prefilter(road['n'],128),u,d/3),.7)
                        b = normal(sample(prefilter(ground['sand_loose']['n'],128),u,d/3),.42)
                        value = a*(1-mask)+b*mask
                        value = value/np.linalg.norm(value,axis=2)[...,None]*.5+.5
                    else:
                        rough = .70+.23*sample(prefilter(road['r'],128),u,d/3)[...,0]
                        value = np.dstack((np.ones((h,w)),rough*(1-mask[...,0])+.94*mask[...,0],np.zeros((h,w))))
                else:
                    weights = smooth(.25,.75,noise(u,v,5,31,True))*.5+.25
                    value = np.zeros((h,w,3))
                    for name,weight,color in (('gravel',weights,[.52,.43,.32]),
                            ('soil_generic_sandy',1-weights,[.59,.46,.32])):
                        if role == 'base':
                            d = sample(prefilter(ground[name]['d'],128),u,v).mean(axis=2)
                            value += weight[...,None]*linear(np.array(color))*np.clip(d/means[name],.3,1.6)[...,None]**.83
                        elif role == 'normal':
                            value += weight[...,None]*normal(sample(prefilter(ground[name]['n'],128),u,v),.48)
                        else:value += weight[...,None]*[1,.89 if name=='gravel' else .93,0]
                    if role == 'base':value = srgb(np.clip(value*2,0,1))
                    elif role == 'normal':value = value/np.linalg.norm(value,axis=2)[...,None]*.5+.5
                save_map(paths[kind][role], np.clip(value,0,1))
        cache_path.write_text(json.dumps(dict(key=key,images={p.name:sha(p) for group in paths.values() for p in group.values()}),indent=2)+'\n')
    materials, maps = {}, {}
    for kind,group in paths.items():
        images = {}
        maps[kind] = {}
        for role,path in group.items():
            images[role] = bpy.data.images.load(str(path),check_existing=False)
            images[role].colorspace_settings.name = 'sRGB' if role=='base' else 'Non-Color'
            maps[kind][role] = linear(read_image(path)) if role=='base' else read_image(path)
        material = portable_material('Road | '+kind,images)
        nodes,links = material.node_tree.nodes,material.node_tree.links
        shader = principled(material);base = shader.inputs['Base Color'].links[0].from_socket
        tint = nodes.new('ShaderNodeVertexColor');tint.layer_name = 'RoadDust'
        multiply = nodes.new('ShaderNodeMixRGB');multiply.blend_type='MULTIPLY';multiply.inputs[0].default_value=1
        links.new(base,multiply.inputs[1]);links.new(tint.outputs['Color'],multiply.inputs[2])
        links.new(multiply.outputs[0],shader.inputs['Base Color'])
        materials[kind] = material
    stats = dict(source=str(source.resolve()),inputs=road_inputs,ground_source=str(ground_source.resolve()),
        ground_inputs=ground_inputs,decoded_texture_bytes=sum(w*h*4 for group in sizes.values() for w,h in group.values()),
        textures={kind:{role:dict(path=str(p.resolve()),sha256=sha(p),size=list(sizes[kind][role])) for role,p in group.items()} for kind,group in paths.items()})
    return materials,maps,stats
