"""Continuous, independently emissive canopy rails for the derived station."""
import math
import bpy
from mathutils import Matrix, Vector


def build(frame, solid, fixture, records, bounds, xyz):
    fascia = [o for o in frame if o.name.startswith('Fascia_')]
    boxes = [bounds(o) for o in fascia]
    low = Vector([min(b[0][i] for b in boxes) for i in range(3)])
    high = Vector([max(b[1][i] for b in boxes) for i in range(3)])
    middle = (low + high) * .5
    # Fit a downward-facing bevel beneath the fascia instead of emitting only
    # away from the forecourt. Keep the lens's upper edge clear of the fascia.
    height = low.z - .055
    metal = solid('Canopy rails | aged graphite channel', (.055,.065,.075), .64, .55)
    trim = solid('Canopy rails | mounting clips', (.12,.13,.14), .7, .65)
    placeholder = solid('Canopy rails | diffuser placeholder', (.08,.08,.08))
    objects, lenses = [], []

    def box(name, center, u, v, n, length, width, depth, material):
        bpy.ops.mesh.primitive_cube_add(size=1, location=center)
        obj = bpy.context.object
        obj.name = name
        obj.dimensions = (length, width, depth)
        obj.rotation_mode = 'QUATERNION'
        obj.rotation_quaternion = Matrix((u, v, n)).transposed().to_quaternion()
        bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
        obj.data.materials.append(material)
        bevel = obj.modifiers.new('Channel edge', 'BEVEL')
        bevel.width = .008
        bevel.segments = 2
        bpy.ops.object.convert(target='MESH')
        objects.append(obj)

    def rail(identity, center, u, v, length, width, pink):
        center,u,v = Vector(center),Vector(u),Vector(v)
        normal = u.cross(v)
        box(identity+' | channel', center-normal*.035, u,v,normal,
            length,width+.065,.065,metal)
        # Clips hold the back/sides; none interrupts the luminous run.
        count = max(2,round(length/2))
        for i in range(count+1):
            p = center+u*((i/count-.5)*(length-.12))-normal*.068
            box(identity+f' | mounting clip {i:02}',p,u,v,normal,.055,width+.11,.035,trim)
        mesh = bpy.data.meshes.new(identity+' | luminous plane')
        mesh.from_pydata([center+u*(x*length*.5)+v*(y*width*.5)
                         for x,y in [(-1,-1),(1,-1),(1,1),(-1,1)]],[],[(0,1,2,3)])
        mesh.update()
        obj = bpy.data.objects.new(identity+' | diffuser',mesh)
        bpy.context.collection.objects.link(obj)
        obj.data.materials.append(placeholder)
        color = (1,.015,.20) if pink else (.012,.16,1)
        fixture(obj,placeholder,identity,color,5,0 if pink else 1)
        records[-1]['rectangle'] = dict(position=xyz(center+normal*.001),
            half_u=xyz(u*(length*.5)),half_v=xyz(v*(width*.5)),range=22,
            radiance=[c*(72 if pink else 48) for c in color],
            source=dict(axis=xyz(u),radius=width*.5,length=length-width,
                intensity_scale=length*width,cone=True,inner_angle=0,outer_angle=180,
                softness=1,inverse_square=True,roughness_bias=1))
        objects.append(obj)
        lenses.append(obj)

    # Four continuous bevels emit outwards and down into the forecourt. A
    # 60-degree downward normal reaches its centre at player/ground height.
    west,east,south,north = low.x-.025,high.x+.025,low.y-.025,high.y+.025
    down = math.sin(math.radians(60))
    out = math.cos(math.radians(60))
    rail('canopy-pink-south',(middle.x,south,height),(1,0,0),(0,-down,out),east-west,.12,True)
    rail('canopy-pink-north',(middle.x,north,height),(-1,0,0),(0,down,out),east-west,.12,True)
    rail('canopy-pink-west',(west,middle.y,height),(0,-1,0),(-down,0,out),north-south,.12,True)
    rail('canopy-pink-east',(east,middle.y,height),(0,1,0),(down,0,out),north-south,.12,True)
    # Mount below the lowest beam, with a broad lens that remains readable at
    # grazing gameplay angles instead of rasterizing into subpixel dashes.
    ceiling = min(bounds(o)[0][2] for o in frame if o.get('category')=='beam')-.10
    for name,y in [('front',middle.y-3),('rear',middle.y+3)]:
        rail('canopy-blue-'+name,(middle.x,y,ceiling),(1,0,0),(0,-1,0),east-west-1.2,.60,False)
    return objects,lenses
