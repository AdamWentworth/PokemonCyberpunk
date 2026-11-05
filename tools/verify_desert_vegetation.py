"""Validate private vegetation source payloads, planting clearances and captures."""
from project_renderers import APIS, REFERENCE_API
import argparse
import hashlib
import json
from pathlib import Path
import numpy as np
from PIL import Image


def package(root):
    j=json.loads((root/'manifest.json').read_text());assert j['schema']=='cyberpunk-vegetation-v2'
    for name,h in j['files'].items():assert hashlib.sha256((root/name).read_bytes()).hexdigest()==h,name
    counts={s['id']:0 for s in j['species']};assert set(counts)=={'atriplex_a','atriplex_b','ephedra','grass'}
    radii={}
    for s in j['species']:
        vertices=np.fromfile(root/(s['lods'][0]['prefix']+'.f32'),'<f4').reshape(-1,28)
        radii[s['id']]=float(np.linalg.norm(vertices[:,:2],axis=1).max())+(.1 if s['id']=='grass' else .3)
    boxes=json.loads((root.parent/'encounter.json').read_text())['collision']['boxes']
    for index,p in enumerate(j['placements']):
        x,_,z=p['position'];counts[p['species']]+=1
        radius=radii[p['species']]*p['scale']
        assert np.hypot(x,z)>18+radius,'Battle reserve occupied'
        if index==0:continue  # Accepted existing close-review shrub.
        assert not (-24<x<-8 and -34<z<-12),'Forecourt occupied'
        assert not (-9<x<9 and -32<z<-18),'Bar occupied'
        assert not (-4<x<9 and -22<z<0),'Door approach occupied'
        for box in boxes:
            cx,cy,cz=box['center'];hx,hy,hz=box['half_extents']
            if cy-hy>.8:continue
            assert np.hypot(max(abs(x-cx)-hx,0),max(abs(z-cz)-hz,0))>radius,(p,box['name'])
    assert all(n>40 for n in counts.values()) and len(j['placements'])<2048
    mesh_report={}
    for s in j['species']:
        triangles=[]
        for l in s['lods']:
            v=np.fromfile(root/(l['prefix']+'.f32'),'<f4').reshape(-1,28)
            i=np.fromfile(root/(l['prefix']+'.u32'),'<u4')
            assert len(v)==l['vertices'] and len(i)==l['indices'] and np.isfinite(v).all() and i.max()<len(v)
            assert np.linalg.norm(v[:,3:6],axis=1).min()>.99
            assert np.all(np.abs(v[:,23])==1),'Mirrored leaf tangent sign lost'
            triangles.append(len(i)//3)
        assert all(a>b for a,b in zip(triangles,triangles[1:]));mesh_report[s['id']]=triangles
        assert all(0<=x<=1 for x in v[:,24:28].ravel()),'Authored vertex color range'
        assert len(s['lods'])==(4 if s['id'].startswith('atriplex') else 3 if s['id']=='ephedra' else 1)
        if s['id'].startswith('atriplex'):
            assert s['lods'][-1]['billboard'] and s['appearance']['billboard_views']==8
            assert s['appearance']['crown_radius']>0 and s['appearance']['billboardDepthScale']>0
        assert not s['appearance']['flip_normal'],'Audited source uses unflipped back-face normals'
    for atlas in j['textures']:
        normals=np.fromfile(root/(atlas+'-normal.rgba'),np.uint8).reshape(1024,512,4)
        reference=np.fromfile(root/'atriplex-normal.rgba',np.uint8).reshape(1024,512,4)[:512]
        assert np.array_equal(normals[:512],reference),'Wind-noise binding differs across LOD atlases'
    return dict(plants=len(j['placements']),species=counts,lod_triangles=mesh_report,payload_bytes=sum((root/n).stat().st_size for n in j['files']),passed=True)


def captures(root):
    from verify_sky_weather_clock import log_text,rows
    report=[]
    for path in sorted(root.rglob('16x9-*.json')):
        j=json.loads(path.read_text(encoding='utf-8-sig'))
        if 'api' not in j:continue
        log=log_text(path.with_suffix('.log'));trace=rows(path.with_suffix('.log'))
        assert trace and all(r['allocation_failures']==0 for r in trace),path
        assert not any(x in log for x in ('VUID-','Validation Error','DEVICE_REMOVED','FAILED')),path
        state=j.get('environment',{}).get('foliage')
        assert state,path
        if state['enabled']:
            assert state['visible_pose_checksum']==state['shadow_pose_checksum'],path
            assert state['draws']<=22 and state['texture_payload_bytes']<32*1024*1024,path
        if j['host']=='runtime':
            released=[r for r in trace if r['phase']=='released'];assert len(released)==1 and released[0]['pending_scopes']==0,path
        report.append(dict(path=str(path.relative_to(root)),plants=state['plants'],draws=state['draws'],passed=True))
    assert report,'No captures found'
    return report


def image_data(path):
    j=json.loads(path.read_text(encoding='utf-8-sig'));x,y,w,h=j['exploration']['viewport']
    return np.asarray(Image.open(path.with_suffix('.png')).convert('RGB').crop((x,y,x+w,y+h)),dtype=float)


def oracle(root):
    report=[]
    for api in APIS:
        for time in (0,6):
            name=f'16x9-noon-{api}-runtime.json';gpu=root/f'gpu-{time}'/name;cpu=root/f'cpu-{time}'/name
            if not gpu.exists() or not cpu.exists():continue
            a,b=image_data(gpu),image_data(cpu);error=np.abs(a-b)
            item=dict(api=api,time=time,mae=float(error.mean()),pixels_over_10=int((error.max(2)>10).sum()))
            assert item['mae']<.6 and item['pixels_over_10']<1800,(item,'GPU wind deviates from independent CPU pose')
            editor=root/f'gpu-{time}'/f'16x9-noon-{api}-editor.json'
            if editor.exists():
                item['host_mae']=float(np.abs(a-image_data(editor)).mean());assert item['host_mae']<.01,item
            report.append(item)
    assert len(report)==6,'Incomplete native CPU/GPU pose comparison'
    return report


def performance(root):
    from verify_sky_weather_clock import rows
    from verify_sky_weather_performance import summarize
    def measure(path):
        state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'));trace=rows(path)
        start,end=(300,900) if max(r['frame'] for r in trace if 'frame' in r)>=900 else (30,230)
        cpu=[r['ms'] for r in rows(path,'[BattlePerformance] ') if r['stage']=='host-frame' and start<=r['tick']<end]
        gpu=[r['gpu_ms'] for r in trace if r.get('gpu_valid') and start<=r.get('frame',-1)<end]
        assert len(gpu)==end-start and len(cpu)==end-start,path
        return state,dict(gpu=summarize(gpu),cpu=summarize(cpu),warm_frames=[start,end-1])
    result={}
    for api in APIS:
        paths=[root/f'performance-{mode}'/f'16x9-noon-{api}-runtime.log' for mode in ('off','on')]
        (off_state,off),(on_state,on)=[measure(p) for p in paths]
        assert off_state['exploration']['camera']==on_state['exploration']['camera']
        assert not off_state['environment']['foliage']['enabled'] and on_state['environment']['foliage']['plants']>1000
        for key in ('imports','precipitation','surfaces'):assert off_state[key]==on_state[key],(api,key)
        gpu=on['gpu']['median_ms']-off['gpu']['median_ms'];cpu=on['cpu']['median_ms']-off['cpu']['median_ms']
        result[api]=dict(off=off,on=on,gpu_delta_ms=gpu,cpu_delta_ms=cpu,within_review_limit=gpu<1.5 and cpu<2)
    return result


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--package',type=Path,required=True);p.add_argument('--captures',type=Path);p.add_argument('--oracle',type=Path);p.add_argument('--performance',type=Path);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
    result=package(a.package)
    if a.captures:result['captures']=captures(a.captures)
    if a.oracle:result['gpu_oracle']=oracle(a.oracle)
    if a.performance:
        result['performance']=performance(a.performance)
        result['passed']=all(r['within_review_limit'] for r in result['performance'].values())
    a.out.parent.mkdir(parents=True,exist_ok=True);a.out.write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result))
    if not result['passed']:raise SystemExit('Performance review limit exceeded; results retained')


if __name__=='__main__':main()
