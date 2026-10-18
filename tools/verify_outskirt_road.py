"""Verify road geometry, unchanged source/site, private provenance and budgets."""
from project_renderers import APIS, REFERENCE_API
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import struct

import numpy as np
from outskirt_road_layout import clearance, box_clear


def load(root):
    payload = (root/'station.glb').read_bytes()
    size = struct.unpack_from('<I', payload, 12)[0]
    return json.loads(payload[20:20+size]), payload[28+size:]


def values(doc, binary, index):
    a = doc['accessors'][index];v = doc['bufferViews'][a['bufferView']]
    dtype = np.dtype({5126:'<f4',5125:'<u4',5123:'<u2',5121:'u1'}[a['componentType']])
    width = {'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}[a['type']]
    data = np.ndarray((a['count'],width),dtype=dtype,buffer=binary,
        offset=v.get('byteOffset',0)+a.get('byteOffset',0),strides=(v.get('byteStride',width*dtype.itemsize),dtype.itemsize))
    return data.astype(float)/np.iinfo(dtype).max if a.get('normalized') else data


def verify(root, baseline):
    manifest = json.loads((root/'manifest.json').read_text())
    old = json.loads((baseline/'manifest.json').read_text())
    assert manifest['source_sha256'] == old['source_sha256'] == hashlib.sha256(Path(manifest['source']).read_bytes()).hexdigest()
    assert manifest['ground'] == old['ground'], 'Accepted horizon ground changed'
    assert json.loads((root/'fixtures.json').read_text()) == json.loads((baseline/'fixtures.json').read_text())
    profile, previous = (json.loads((p/'profile.json').read_text()) for p in (root,baseline))
    for key in profile:
        if key not in ('geometry_sha256','geometry_identity'):assert profile[key] == previous[key], key
    scene, old_scene = (json.loads((p/'encounter.json').read_text()) for p in (root,baseline))
    a,b = scene['collision'].pop('boxes'), old_scene['collision'].pop('boxes')
    assert scene == old_scene, 'Spawns, camera or original collision floor changed'
    assert len(a) == len(b)
    changes = [x['name'] for x,y in zip(a,b) if x != y]
    assert all(any('cluster '+n in s for n in ('03','04','12')) for s in changes), changes
    for p in manifest['rocks']['placements']: assert box_clear(p['low'],p['high']), p['name']
    road = manifest['road']
    assert not any(d['kind'] == 'asphalt_chip' for d in road.get('details',[]))
    for name,digest in road['inputs'].items():
        assert hashlib.sha256((Path(road['source'])/name).read_bytes()).hexdigest() == digest
    for name,digest in road.get('ground_inputs',{}).items():
        assert hashlib.sha256((Path(road['ground_source'])/name).read_bytes()).hexdigest() == digest
    if 'textures' in road:
        from PIL import Image
        for group in road['textures'].values():
            for texture in group.values():
                path=Path(texture['path'])
                assert hashlib.sha256(path.read_bytes()).hexdigest()==texture['sha256']
                assert list(Image.open(path).size)==texture['size']
        shoulder=road['textures']['shoulder']
        rough=np.asarray(Image.open(shoulder['mr']['path']).convert('RGB'))[:,:,1]/255
        # PNG top is the asphalt end; the bottom is accumulated loose sand.
        assert rough[-2:].mean()>.93 and rough[:2].mean()<.93, 'Shoulder roughness did not transition to sand'
        normal=np.asarray(Image.open(shoulder['normal']['path']).convert('RGB'))/255
        assert np.abs(normal[-16:]-normal[:16]).mean()>.005, 'Shoulder normal map did not transition'
    doc,buf = load(root);old_doc,old_buf = load(baseline)
    assert all(n.get('name') != 'Terrain | sparse asphalt chips' for n in doc['nodes'])
    def primitive(d,name):
        node = next(n for n in d['nodes'] if n.get('name') == name)
        parts = d['meshes'][node['mesh']]['primitives'];assert len(parts) == 1
        return parts[0]
    floor = 'Terrain | flat isolated backdrop'
    p,q = primitive(doc,floor),primitive(old_doc,floor)
    for k,i in p['attributes'].items():assert np.array_equal(values(doc,buf,i),values(old_doc,old_buf,q['attributes'][k])), k
    assert np.array_equal(values(doc,buf,p['indices']),values(old_doc,old_buf,q['indices']))
    road_triangles = 0
    borders = {}
    for name in road['render_meshes']:
        p = primitive(doc,name);attrs = p['attributes']
        assert set(attrs) == {'POSITION','NORMAL','TANGENT','TEXCOORD_0','COLOR_0'}
        for i in attrs.values(): assert np.isfinite(values(doc,buf,i)).all()
        pos = values(doc,buf,attrs['POSITION']);normal = values(doc,buf,attrs['NORMAL'])
        assert normal[:,1].min() > .97
        active = (pos[:,0] >= -36)&(pos[:,0] <= 26)&(pos[:,2] >= -40)&(pos[:,2] <= 26)
        expected = .009 if 'markings' in name else .004 if 'forecourt' in name else .006
        assert active.any() and np.abs(pos[active,1]-expected).max() < 1e-5
        assert pos[:,1].min() > -.08 and pos[:,1].max() < .25
        c = values(doc,buf,attrs['COLOR_0']);assert np.all(c[:,3] == 1)
        idx = values(doc,buf,p['indices']).ravel().reshape(-1,3);tri = pos[idx]
        area = np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])[:,1]
        assert np.all(area > 0), ('degenerate/reversed road triangle',area.min())
        if name in ('Terrain | worn asphalt road','Terrain | layered sandy shoulders'):
            centerline = 10.5+2.8*np.tanh(pos[:,0]/45)
            assert np.abs(-pos[:,2]-centerline).max() < 4.1, 'Asphalt leaves the regular road corridor'
            points=[tuple(p) for p in np.round(pos,6)]
            edges=Counter(tuple(sorted((points[a],points[b]))) for t in idx for a,b in zip(t,np.roll(t,-1)))
            borders[name]={edge for edge,count in edges.items() if count==1}
        road_triangles += len(idx)
        mat = doc['materials'][p['material']]
        assert mat.get('alphaMode','OPAQUE') == 'OPAQUE' and mat.get('normalTexture')
        if 'shoulders' in name:
            for texture in (mat['pbrMetallicRoughness']['baseColorTexture'],
                    mat['pbrMetallicRoughness']['metallicRoughnessTexture'],mat['normalTexture']):
                sampler=doc['samplers'][doc['textures'][texture['index']]['sampler']]
                assert sampler['wrapS']==10497 and sampler['wrapT']==33071, 'Shoulder end-to-end texture bleed'
        if 'forecourt' in name:
            assert pos[:,0].min()>-24.1 and pos[:,0].max()<9.1
            assert pos[:,2].min()>-20.51 and pos[:,2].max()<-10.9
    detail_triangles=0
    for name in road.get('detail_meshes',[]):
        p=primitive(doc,name)
        pos=values(doc,buf,p['attributes']['POSITION'])
        assert np.isfinite(pos).all() and pos[:,1].min()>=0 and pos[:,1].max()<=.031
        idx=values(doc,buf,p['indices']).ravel().reshape(-1,3);tri=pos[idx]
        assert np.all(np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])[:,1]>0)
        detail_triangles+=len(idx)
    assert road_triangles+detail_triangles <= 70000
    if 'Terrain | layered sandy shoulders' in borders:
        unmatched=borders['Terrain | worn asphalt road']-borders['Terrain | layered sandy shoulders']
        cracks=[edge for edge in unmatched if all(abs(p[0])<30 for p in edge)]
        assert not cracks, ('Unmatched road/shoulder edges near the station',cracks[:3])
    texture_bytes = 0
    for im in doc['images']:
        v = doc['bufferViews'][im['bufferView']];w,h = struct.unpack_from('>II',buf,v.get('byteOffset',0)+16)
        texture_bytes += w*h*4
    assert texture_bytes < 128*1024*1024, texture_bytes
    plants = json.loads((root/'vegetation/manifest.json').read_text())['placements']
    for p in plants:
        radius = {'atriplex_b':2.15,'atriplex_a':1.5,'ephedra':1.05,'grass':.3}[p['species']]
        if p['species'] != 'grass':radius *= p['scale']
        assert clearance(p['position'][0],-p['position'][2]) > radius+.39, p
    return dict(passed=True,source_unchanged=True,original_ground_exact=True,
        controls_spawns_cameras_weather_preserved=True,relocated_collision_boxes=changes,
        road_triangles=road_triangles,detail_triangles=detail_triangles,decoded_texture_bytes=texture_bytes,plants=len(plants),
        geometry_identity=manifest['geometry_identity'])


def captures(root, export, groups=('day','rain-night','battle','crossing')):
    from verify_outskirt_encounter import compare, pixels
    from verify_sky_weather_clock import rows, log_text
    manifest = json.loads((export/'manifest.json').read_text())
    fixtures = json.loads((export/'fixtures.json').read_text())['fixtures']
    profile = json.loads((export/'profile.json').read_text())
    report = []
    for group in groups:
        reference = None
        for api in APIS:
            for host in ('runtime','editor'):
                hour = 'night' if group == 'rain-night' else 'noon'
                path = root/group/f'16x9-{hour}-{api}-{host}.json'
                state = json.loads(path.read_text(encoding='utf-8-sig'))
                assert state['imports'][0]['identity'] == manifest['geometry_identity'], path
                assert state['mode'] == ('battle' if group == 'battle' else 'overworld'), path
                assert state['surfaces']['shelters'] == len(profile['shelter_bounds']) and state['surfaces']['puddles'] == len(profile['puddles']), path
                assert state['surfaces']['rejected_puddles'] == 0, path
                lights = {f['id']:f for f in state['environment']['fixtures']}
                assert lights.keys() == {f['id'] for f in fixtures}, path
                for f in fixtures:
                    if f['condition'] == 'dead':assert lights[f['id']]['emission'] == [0,0,0], path
                assert not state['exploration']['camera']['obstructed'], path
                assert state['environment']['foliage']['plants'] > 1000, path
                trace = rows(path.with_suffix('.log'));log = log_text(path.with_suffix('.log'))
                assert trace and all(r['allocation_failures'] == 0 for r in trace), path
                assert not any(s in log for s in ('VUID-','Validation Error','DEVICE_REMOVED')), path
                if host == 'runtime':
                    released = [r for r in trace if r['phase'] == 'released']
                    assert len(released) == 1 and released[0]['pending_scopes'] == 0, path
                if group == 'rain-night':
                    assert state['environment']['rain_intensity'] > .9 and state['surfaces']['visible_amount'] > .1, path
                if group == 'crossing':
                    x,y,z = state['exploration']['player']
                    assert abs(x+5) < .05 and abs(y-.905) < .02 and -19.2 < z < -18.8, (path,[x,y,z])
                    assert state['exploration']['tick'] == 500, path
                view = state['battle'] if group == 'battle' else state['exploration']
                picture = pixels(path.with_suffix('.png'),view['viewport'])
                if reference is None:reference = picture
                difference = compare(reference,picture)
                assert difference['mae_8bit'] < 3.5 and difference['changed_over_8_ratio'] < .07, (path,difference)
                report.append(dict(path=str(path.relative_to(root)),parity=difference))
    return report


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('export',type=Path);p.add_argument('--baseline',type=Path,required=True);p.add_argument('--report',type=Path,required=True);p.add_argument('--captures',type=Path)
    p.add_argument('--groups',nargs='+',choices=('day','rain-night','battle','crossing'),default=('day','rain-night','battle','crossing'));a=p.parse_args()
    report=verify(a.export,a.baseline);a.report.parent.mkdir(parents=True,exist_ok=True)
    if a.captures:report['captures']=captures(a.captures,a.export,a.groups)
    a.report.write_text(json.dumps(report,indent=2)+'\n');print(json.dumps(report,indent=2))
