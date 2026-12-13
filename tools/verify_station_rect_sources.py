"""Check the station assemblies, road alignment and visible diffuser geometry."""
import json,math,struct,sys
from pathlib import Path
import numpy as np
root=Path(sys.argv[1]);raw=(root/'station.glb').read_bytes();size=struct.unpack_from('<I',raw,12)[0]
gltf=json.loads(raw[20:20+size]);binary=raw[28+size:];profile=json.loads((root/'profile.json').read_text())
parents={c:i for i,n in enumerate(gltf['nodes']) for c in n.get('children',[])}
def matrix(i):
 n=gltf['nodes'][i]
 if 'matrix' in n:m=np.array(n['matrix']).reshape((4,4),order='F')
 else:
  x,y,z,w=n.get('rotation',[0,0,0,1]);m=np.eye(4)
  m[:3,:3]=np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])@np.diag(n.get('scale',[1,1,1]))
  m[:3,3]=n.get('translation',[0,0,0])
 return matrix(parents[i])@m if i in parents else m

def positions(accessor):
 a=gltf['accessors'][accessor];v=gltf['bufferViews'][a['bufferView']]
 assert a['componentType']==5126 and a['type']=='VEC3'
 return np.ndarray((a['count'],3),dtype='<f4',buffer=binary,offset=v.get('byteOffset',0)+a.get('byteOffset',0),strides=(v.get('byteStride',12),4))
def node_index(name):
 return next(i for i,n in enumerate(gltf['nodes']) if n['name']==name)

# Independent OutskirtStand.umap landmarks, in metres after export to X/Z.
site=matrix(node_index('SITE | Forecourt'))
stand=matrix(node_index('SITE | Bar'))
for transform,x,z,yaw in ((site,3.5,-16.75,20),(stand,13.5,0,0)):
 angle=math.radians(yaw)
 np.testing.assert_allclose(transform[[0,2],3],(x,z),atol=.001)
 np.testing.assert_allclose(transform[[0,2],0],(-math.sin(angle),math.cos(angle)),atol=1e-5)
for i,point_xz in enumerate(((-.977,-16.145),(.459,-20.091),(6.541,-13.409),(7.977,-17.355)),1):
 pump=matrix(node_index(f'Pump_P{i} | default idle - configurable'))
 np.testing.assert_allclose(pump[[0,2],3],point_xz,atol=.001)

def road_extent(name):
 i=node_index('Terrain | '+name)
 m=matrix(i)
 p=np.concatenate([positions(part['attributes']['POSITION']) for part in gltf['meshes'][gltf['nodes'][i]['mesh']]['primitives']])
 x,z=(p@m[:3,:3].T+m[:3,3])[:,[0,2]].T
 angle=math.radians(98)
 along=(x+13.5)*math.cos(angle)+(z+3.5)*math.sin(angle)
 across=(x+13.5)*math.sin(angle)-(z+3.5)*math.cos(angle)
 return along.min(),along.max(),np.max(np.abs(across))

start,end,half_width=road_extent('worn asphalt road')
first,last,paint=road_extent('faded road markings')
assert start-.001<=first<-30 and 30<last<=end+.001 and paint<.051
assert 3<half_width<4.55 and 4.55<=road_extent('layered sandy shoulders')[2]<5.35

# Evaluate fixture normals and coverage in the assembled fuel station frame.
rotation=site[:3,:3]
def point(x,y,z):
 return rotation@np.array((x,y,z))+site[:3,3]

beam_bottoms=[]
for i,node in enumerate(gltf['nodes']):
 if 'mesh' not in node or not node.get('name','').startswith('Beam |'):continue
 points=np.concatenate([positions(p['attributes']['POSITION']) for p in gltf['meshes'][node['mesh']]['primitives']])
 m=matrix(i);points=points@m[:3,:3].T+m[:3,3]
 beam_bottoms.append(float(points[:,1].min()))
assert beam_bottoms,'Missing canopy structure'
rows=[]
sources=[]
pink_ends=[]
for fixture in profile['fixtures']:
 if 'rectangle' not in fixture:continue
 i=next(i for i,n in enumerate(gltf['nodes']) if n.get('name')==fixture['node']);n=gltf['nodes'][i];m=matrix(i)
 prims=[p for p in gltf['meshes'][n['mesh']]['primitives'] if gltf['materials'][p['material']].get('name')==fixture['material']]
 points=np.concatenate([positions(p['attributes']['POSITION']) for p in prims]);points=points@m[:3,:3].T+m[:3,3]
 rect=fixture['rectangle'];center=np.array(rect['position']);u=np.array(rect['half_u']);v=np.array(rect['half_v']);normal=np.cross(u,v);normal/=np.linalg.norm(normal)
 if 'source' in rect:
  source=rect['source'];axis=np.array(source['axis']);radius=source['radius'];length=source['length']
  hu,hv=np.linalg.norm(u),np.linalg.norm(v)
  assert abs(np.linalg.norm(axis)-1)<.001 and abs(axis@normal)<.001,(fixture['id'],'invalid capsule axis')
  assert abs(axis@u/hu)*length*.5+radius<=hu*1.01 and abs(axis@v/hv)*length*.5+radius<=hv*1.01,(fixture['id'],'capsule exceeds luminous face')
  assert abs(source['intensity_scale']-4*hu*hv)<1e-5,(fixture['id'],'radiance conversion mismatch')
 expected_normal = {'south':(0,0,1),'north':(0,0,-1),'west':(-1,0,0),'east':(1,0,0)}
 expected = np.array((0,-1,0)) if fixture['group']==1 else np.array(expected_normal[fixture['id'].split('-')[-1]])*.5 + np.array((0,-math.sqrt(3)/2,0))
 assert np.allclose(normal,rotation@expected,atol=.001),fixture['id']
 normals=np.concatenate([positions(p['attributes']['NORMAL']) for p in prims])@np.linalg.inv(m[:3,:3])
 normals/=np.linalg.norm(normals,axis=1)[:,None]
 assert np.allclose(normals,normal,atol=.001),(fixture['id'],'visible face winding differs from source')
 if fixture['group']==1:
  assert points[:,1].max()<min(beam_bottoms)-.09,(fixture['id'],'diffuser intersects canopy beams')
 # Source is 1 mm in front of the actual outward/downward luminous plane.
 assert np.max(np.abs((points-center)@normal+.001))<.002,(fixture['id'],'plane mismatch')
 for axis in [u,v]:
  extent=(points-center)@axis/(axis@axis)
  assert extent.min()<=-1+.002 and extent.max()>=1-.002,(fixture['id'],'emitter exceeds luminous face')
  assert abs(extent.max()+extent.min())<.02,(fixture['id'],'emitter not centered')
 rows.append({'id':fixture['id'],'position':rect['position'],'size_metres':[float(np.linalg.norm(u)*2),float(np.linalg.norm(v)*2)]})
 sources.append((fixture['group'],center,u,v,normal,np.array(rect['radiance']),rect['range']))
 if fixture['group']==0:
  pink_ends.extend((center-normal*.001-u,center-normal*.001+u))
assert len(rows)==6
assert not any(n.get('name','').startswith('Canopy_Light_') for n in gltf['nodes'])
assert profile['lights'][0]['intensity']==profile['lights'][1]['intensity']==[0,0,0]
ends=np.array(pink_ends)
distances=np.linalg.norm(ends[:,None,:]-ends[None,:,:],axis=-1)
np.fill_diagonal(distances,np.inf)
assert np.all(distances.min(axis=1)<.003),'Pink rail centrelines do not meet at the corners'

# Independent area integral, not the runtime LTC approximation. This guards the
# intended coverage of the interior and the exterior without relying on color
# grading, an existing screenshot, or camera-specific illumination.
def irradiance(position, receiver):
 result=np.zeros((2,3));count=120
 grid=(np.arange(count)+.5)/count*2-1
 a,b=np.meshgrid(grid,grid)
 for group,center,u,v,normal,radiance,reach in sources:
  delta=center+a[...,None]*u+b[...,None]*v-position
  squared=(delta*delta).sum(axis=-1)
  direction=delta/np.sqrt(squared)[...,None]
  weight=np.maximum(direction@receiver,0)*np.maximum(-direction@normal,0)/squared
  distance=np.linalg.norm(center-position)
  attenuation=max(1-(distance/reach)**4,0)**2
  result[group]+=radiance*weight.mean()*4*np.linalg.norm(np.cross(u,v))*attenuation/math.pi
 return result

coverage=[]
for x in (-2,0,2):
 for z in (4,0,-4):
  for height in (.1,1.2):
   p=point(x,height,z);rgb=irradiance(p,np.array((0,1,0)))
   assert rgb[0,0]>.001 and rgb[1,2]>.001,(p.tolist(),'missing interior overlap',rgb.tolist())
   coverage.append({'position':p.tolist(),'pink':rgb[0].tolist(),'blue':rgb[1].tolist()})
for receiver in ((0,1,0),(0,0,-1),(1,0,0)):
 rgb=irradiance(point(0,1.2,10),rotation@np.array(receiver))
 assert rgb[0,0]>.001 and rgb[1,2]>.001,('missing exterior overlap',receiver,rgb.tolist())
back=irradiance(point(0,1.2,10),rotation@np.array((0,0,1)))
assert np.max(np.abs(back))<1e-10,'A receiver facing away from all strips received direct light'
print(json.dumps({'status':'pass','emitters':rows,'interior_overlap':coverage,
 'external_up_front_side_overlap':True,'external_back_direct_radiance':back.tolist(),
 'corner_join_error_metres':float(distances.min(axis=1).max())},indent=2))
