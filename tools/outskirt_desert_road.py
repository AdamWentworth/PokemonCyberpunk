"""Opaque layered road shoulders, compacted forecourt and sparse small details."""
import json
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from outskirt_desert_ground import noise, read_image, sample, smooth, ATLAS_METERS
from outskirt_road_layout import world, HALF_WIDTH, COURT
from outskirt_road_materials import build as material_maps, linear, EDGE_WIDTH, PAD


def field(x, y):
    edge = (noise(x/2.8,y/2.8,1,92)-.5)*.65
    edge += (noise(x/.55,y/.55,1,18)-.5)*.24
    edge += (noise(x/.17,y/.17,1,83)-.5)*.08
    return HALF_WIDTH-np.abs(y)+edge


def court_field(x, y):
    left, right, bottom, top = COURT
    edge = (noise(x/1.4,y/1.4,1,56)-.5)*.38
    return np.minimum.reduce((x-left,right-x,y-bottom,top-y))+edge


def tyre_wear(x, y):
    path = -3+6*smooth(5,20,y)
    track = np.maximum(np.exp(-((x-path-.8)/.16)**2),np.exp(-((x-path+.8)/.16)**2))
    track += np.maximum(np.exp(-((x+13-.8)/.16)**2),np.exp(-((x+13+.8)/.16)**2))
    return np.clip(track,0,1)*smooth(4,6,y)*(1-smooth(19,20.4,y))*(.4+.6*noise(x/.4,y/.8,1,51))


class Floor:
    def __init__(self, ground, output):
        self.tree = BVHTree.FromPolygons([v.co for v in ground.data.vertices],[p.vertices[:] for p in ground.data.polygons])
        colors = ground.data.color_attributes['DesertTint'].data
        self.quads = []
        for p in ground.data.polygons:
            points = [ground.data.vertices[i].co for i in p.vertices]
            self.quads.append((points[0],points[2],np.array([colors[i].color[:3] for i in p.vertices])))
        self.base = linear(read_image(output/'desert-base.png'))
        self.cache = {}

    def at(self, x, y):
        x, y = world(x, y)
        key = (round(float(x),7),round(float(y),7))
        if key not in self.cache:
            hit,unused,index,distance = self.tree.ray_cast(Vector((x,y,5)),Vector((0,0,-1)),20)
            assert hit is not None,key
            low,high,c = self.quads[index]
            u,v = (x-low.x)/(high.x-low.x),(y-low.y)/(high.y-low.y)
            tint = c[0]+u*(c[1]-c[0])+v*(c[2]-c[1]) if u>=v else c[0]+u*(c[2]-c[3])+v*(c[3]-c[0])
            self.cache[key] = (hit.z,tint)
        return self.cache[key]

    def colors(self, xy):
        x,y = np.asarray(xy).T
        tint = np.array([self.at(a,b)[1] for a,b in xy])
        x,y=world(x,y)
        return sample(self.base,(x+40)/ATLAS_METERS,(y+20)/ATLAS_METERS)*tint


def clip(poly, level, above=True):
    result = []
    for a,b in zip(poly,poly[1:]+poly[:1]):
        fa,fb = (a[2]-level)*(1 if above else -1),(b[2]-level)*(1 if above else -1)
        if fa>=0:result.append(a)
        if (fa>=0)!=(fb>=0):result.append(a+(b-a)*(fa/(fa-fb)))
    return result


class Surface:
    def __init__(self, floor, offset):
        self.floor,self.offset = floor,offset
        self.vertices,self.depth,self.faces,self.lookup = [],[],[],{}

    def polygon(self, poly):
        ids = []
        for x,y,d in poly:
            key = (round(float(x),7),round(float(y),7))
            if key not in self.lookup:
                self.lookup[key] = len(self.vertices)
                self.vertices.append((x,y,self.floor.at(x,y)[0]+self.offset));self.depth.append(d)
            ids.append(self.lookup[key])
        for i in range(1,len(ids)-1):
            tri = (ids[0],ids[i],ids[i+1])
            if len(set(tri))==3:
                p = np.asarray([self.vertices[k][:2] for k in tri])
                if np.cross(p[1]-p[0],p[2]-p[0])>1e-10:self.faces.append(tri)


def mesh_object(ground, name, vertices, faces, material, uv, colors, color_name='RoadDust', smooth_faces=True):
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([(*world(x,y),z) for x,y,z in vertices],[],faces);mesh.update()
    obj = bpy.data.objects.new(name,mesh);ground.users_collection[0].objects.link(obj)
    mesh.materials.append(material)
    layer = mesh.uv_layers.new(name='UVMap')
    for loop in mesh.loops:layer.data[loop.index].uv=uv[loop.vertex_index]
    attr = mesh.color_attributes.new(name=color_name,type='FLOAT_COLOR',domain='POINT')
    rgba = np.column_stack((np.clip(colors,0,1),np.ones(len(vertices))))
    attr.data.foreach_set('color',rgba.astype(np.float32).ravel());mesh.color_attributes.active_color=attr
    for p in mesh.polygons:p.use_smooth=smooth_faces
    return obj


def build(ground, source, output, ground_source):
    source,output = Path(source).resolve(),Path(output).resolve()
    materials,maps,stats = material_maps(source,ground_source,output)
    floor = Floor(ground,output)
    core,edge,court = Surface(floor,.006),Surface(floor,.006),Surface(floor,.004)

    def triangle(points, refine=True):
        if refine and -21 < points[:,0].mean() < 14:
            a,b,c = points[:,:2];ab,bc,ca=(a+b)/2,(b+c)/2,(c+a)/2
            for sub in ((a,ab,ca),(ab,b,bc),(ca,bc,c),(ab,bc,ca)):
                xy=np.array(sub);triangle(np.column_stack((xy,field(xy[:,0],xy[:,1]))),False)
            return
        poly=list(points)
        core.polygon(clip(poly,EDGE_WIDTH))
        edge.polygon(clip(clip(poly,0),EDGE_WIDTH,False))
        if points[:,0].max()>COURT[0]-.5 and points[:,0].min()<COURT[1]+.5 and points[:,1].max()>COURT[2]-.5:
            outside=clip(poly,0,False)
            if outside:
                xy=np.asarray(outside)[:,:2]
                court.polygon(clip(list(np.column_stack((xy,court_field(xy[:,0],xy[:,1])))),0))

    # Keep close spacing through the turn-in. The distant road runs straight.
    xs=np.concatenate((np.arange(-499,-40,3),np.arange(-40,40,.5),np.arange(40,498,3),[498.]))
    ys=np.arange(-6,COURT[3]+.81,.4)
    x,y=np.meshgrid(xs,ys);grid=np.dstack((x,y,field(x,y)))
    for j in range(len(ys)-1):
        for i in range(len(xs)-1):
            a,b,c,d=grid[j,i],grid[j,i+1],grid[j+1,i+1],grid[j+1,i]
            triangle(np.array([a,b,c]));triangle(np.array([a,c,d]))

    def court_color(xy):
        x,y=np.asarray(xy).T
        sand=floor.colors(xy)
        compacted=sample(maps['forecourt']['base'],x/3,y/1.5)*.5
        compacted*= (1-.13*tyre_wear(x,y))[:,None]
        amount=smooth(0,.9,court_field(x,y))[:,None]
        return sand*(1-amount)+compacted*amount

    objects=[]
    xy=np.asarray(core.vertices)[:,:2]
    uv=xy/3
    objects.append(mesh_object(ground,'Terrain | worn asphalt road',core.vertices,core.faces,materials['asphalt'],uv,
        np.tile(np.array([.40,.39,.37])/3,(len(xy),1))))
    xy=np.asarray(edge.vertices)[:,:2];depth=np.clip(np.asarray(edge.depth)/EDGE_WIDTH,0,1)
    uv=np.column_stack((xy[:,0]/3,PAD+depth*(1-2*PAD)))
    outer=sample(maps['shoulder']['base'],uv[:,0],np.full(len(xy),PAD))*.5
    correction=court_color(xy)/np.maximum(outer,.001)
    colors=.5*(depth[:,None]+(1-depth[:,None])*correction)
    objects.append(mesh_object(ground,'Terrain | layered sandy shoulders',edge.vertices,edge.faces,materials['shoulder'],uv,colors))
    xy=np.asarray(court.vertices)[:,:2];uv=xy/[3,1.5]
    colors=court_color(xy)/np.maximum(sample(maps['forecourt']['base'],uv[:,0],uv[:,1]),.001)
    objects.append(mesh_object(ground,'Terrain | worn compacted forecourt',court.vertices,court.faces,materials['forecourt'],uv,colors))

    paint_vertices,paint_faces=[],[]
    for x in np.arange(-498,498,.16):
        if x%9>3.6:continue
        y=0.
        if field(x,y)<.5 or noise(x/.6,y/.6,1,102)<.35:continue
        width=.055+.045*float(noise(x/.9,y/.9,1,73));k=len(paint_vertices)
        for xx,yy in ((x,y-width/2),(x+.16,y-width/2),(x+.16,y+width/2),(x,y+width/2)):
            paint_vertices.append((xx,yy,floor.at(xx,yy)[0]+.009))
        paint_faces.extend(((k,k+1,k+2),(k,k+2,k+3)))
    xy=np.asarray(paint_vertices)[:,:2]
    uv=xy/3
    objects.append(mesh_object(ground,'Terrain | faded road markings',paint_vertices,paint_faces,materials['asphalt'],uv,
        np.tile(np.array([.95,.79,.43])/3,(len(xy),1))))

    # Shallow sand accumulation at the shoulders, clear of the compacted approaches.
    rng=np.random.default_rng(831);drifts_v,drifts_f=[],[];records=[]
    for k in range(20):
        x=float(rng.uniform(-34,23));side=-1 if k%2 else 1
        y=0.+side*float(rng.uniform(HALF_WIDTH-.2,HALF_WIDTH+.7))
        if court_field(x,y)>.3 or field(x,y)>1:continue
        # One continuous shallow mound, using the exact terrain UV/material.
        x+=.3;y+=side*.25;start=len(drifts_v);height=float(rng.uniform(.012,.03))
        drifts_v.append((x,y,floor.at(x,y)[0]+height))
        for i in range(12):
            angle=i*np.pi/6;xx=x+np.cos(angle)*.65;yy=y+np.sin(angle)*.24
            drifts_v.append((xx,yy,floor.at(xx,yy)[0]+.001))
        drifts_f.extend((start,start+1+i,start+1+(i+1)%12) for i in range(12))
        records.append(dict(kind='sand_drift',position=[*world(x,y),floor.at(x,y)[0]],radius=.65,height=height))
    xy=np.asarray(drifts_v)[:,:2]
    drifts=mesh_object(ground,'Terrain | shallow shoulder drifts',drifts_v,drifts_f,ground.data.materials[0],
        (np.column_stack(world(*xy.T))+[40,20])/ATLAS_METERS,np.array([floor.at(x,y)[1] for x,y in xy]),'DesertTint')
    objects.append(drifts)
    stats.update(render_meshes=[o.name for o in objects[:4]],detail_meshes=[drifts.name],details=records,
        triangles=sum(len(s.faces) for s in (core,edge,court)),marking_triangles=len(paint_faces),
        detail_triangles=len(drifts_f),length_meters=float(xs[-1]-xs[0]),carriageway_width=HALF_WIDTH*2,
        surface_offsets={'road':.006,'forecourt':.004,'paint':.009},shoulder_width=EDGE_WIDTH,material_tile_meters=3,
        sand_transition='Baked shared coverage across albedo, normal and roughness; vertex tint matches surrounding terrain/forecourt.',
        note='Authored CP2077-map blend and geometry; no retail road reconstruction. Original collision floor retained.')
    return objects,stats
