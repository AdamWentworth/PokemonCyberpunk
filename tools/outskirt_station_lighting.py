"""Continuous, independently emissive canopy rails for the derived station."""
import bpy
from mathutils import Vector


def build(frame, solid, fixture, records, bounds, xyz):
    fascia = [o for o in frame if o.name.startswith('Fascia_')]
    boxes = [bounds(o) for o in fascia]
    low = Vector([min(b[0][i] for b in boxes) for i in range(3)])
    high = Vector([max(b[1][i] for b in boxes) for i in range(3)])
    middle = (low + high) * .5
    height = low.z + (high.z-low.z)*.65
    metal = solid('Canopy rails | aged graphite channel', (.055,.065,.075), .64, .55)
    trim = solid('Canopy rails | mounting clips', (.12,.13,.14), .7, .65)
    placeholder = solid('Canopy rails | diffuser placeholder', (.08,.08,.08))
    objects, lenses = [], []

    def box(name, center, u, v, n, length, width, depth, material):
        # All rail axes are aligned with the existing rectangular canopy.
        bpy.ops.mesh.primitive_cube_add(size=1, location=center)
        obj = bpy.context.object
        obj.name = name
        obj.dimensions = [abs(u[i])*length+abs(v[i])*width+abs(n[i])*depth for i in range(3)]
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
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
            radiance=[c*(72 if pink else 48) for c in color])
        objects.append(obj)
        lenses.append(obj)

    # Outward emitting fascia planes meet at the canopy corners.
    west,east,south,north = low.x-.025,high.x+.025,low.y-.025,high.y+.025
    rail('canopy-pink-south',(middle.x,south,height),(1,0,0),(0,0,1),east-west,.12,True)
    rail('canopy-pink-north',(middle.x,north,height),(-1,0,0),(0,0,1),east-west,.12,True)
    rail('canopy-pink-west',(west,middle.y,height),(0,-1,0),(0,0,1),north-south,.12,True)
    rail('canopy-pink-east',(east,middle.y,height),(0,1,0),(0,0,1),north-south,.12,True)
    # Mount below the lowest beam, with a broad lens that remains readable at
    # grazing gameplay angles instead of rasterizing into subpixel dashes.
    ceiling = min(bounds(o)[0][2] for o in frame if o.get('category')=='beam')-.10
    for name,y in [('front',middle.y-3),('rear',middle.y+3)]:
        rail('canopy-blue-'+name,(middle.x,y,ceiling),(1,0,0),(0,-1,0),east-west-1.2,.60,False)
    return objects,lenses
