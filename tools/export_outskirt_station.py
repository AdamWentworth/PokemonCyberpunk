"""Export the accepted detailed station from Blender, preserving its authoring file."""
import argparse
import hashlib
import functools
import json
import math
from pathlib import Path
import struct
import sys

import bpy
import bmesh
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from outskirt_station_bake import bake, principled, select
from outskirt_desert_ground import build as build_desert_ground
from outskirt_desert_rocks import build as build_desert_rocks
from outskirt_desert_road import build as build_desert_road
from outskirt_station_lighting import build as build_station_lighting


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def bounds(obj):
    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    return ([min(p[i] for p in corners) for i in range(3)],
            [max(p[i] for p in corners) for i in range(3)])


def xyz(v):
    return [v[0], v[2], -v[1]]


def solid(name, color, roughness=.65, metallic=0):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.use_backface_culling = True
    shader = principled(material)
    shader.inputs['Base Color'].default_value = (*color, 1)
    shader.inputs['Roughness'].default_value = roughness
    shader.inputs['Metallic'].default_value = metallic
    return material


def write_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2)+'\n', encoding='utf-8')


parser = argparse.ArgumentParser()
parser.add_argument('--output', required=True)
parser.add_argument('--ground-source', required=True)
parser.add_argument('--rock-source', required=True)
parser.add_argument('--road-source', required=True)
args = parser.parse_args(sys.argv[sys.argv.index('--')+1:])
root = Path(args.output).resolve()
root.mkdir(parents=True, exist_ok=True)
textures = root/'textures'
textures.mkdir(exist_ok=True)
source = Path(bpy.data.filepath)
source_hash = sha(source)
recipes = {p.name: sha(p) for p in [Path(__file__), Path(__file__).with_name('outskirt_station_bake.py'),
                                  Path(__file__).with_name('outskirt_desert_ground.py'),
                                  Path(__file__).with_name('outskirt_desert_rocks.py'),
                                  Path(__file__).with_name('outskirt_desert_road.py'),
                                  Path(__file__).with_name('outskirt_road_materials.py'),
                                  Path(__file__).with_name('outskirt_road_layout.py'),
                                  Path(__file__).with_name('outskirt_station_lighting.py')]}
# Cache only the expensive PBR bakes. Metadata/lighting changes still regenerate
# the GLB and profile; changes to source, baking helper or geometry recipe rebake.
code = Path(__file__).read_text()
section = code[code.index('\nscene = bpy.context.scene')+1:code.index('\nfixture_records = []')+1]
bake_key = hashlib.sha256((source_hash+recipes['outskirt_station_bake.py']+section).encode()).hexdigest()
cache_path = root/'bake-cache.json'
reuse_bakes = False
if cache_path.exists():
    cache = json.loads(cache_path.read_text())
    # Terrain maps have a separate recipe/cache; older manifests may include them.
    cache['images'] = {name: digest for name, digest in cache.get('images', {}).items()
                       if name.startswith(('Station ', 'Pump ', 'Bar '))}
    reuse_bakes = cache.get('key') == bake_key and len(cache.get('images',{})) == 12
    if reuse_bakes:
        reuse_bakes = all(Path(name).name==name and (textures/name).is_file() and sha(textures/name)==digest
                          for name,digest in cache['images'].items())
bake = functools.partial(bake,reuse=reuse_bakes)
print('BAKE_CACHE',reuse_bakes,flush=True)
scene = bpy.context.scene
scene.frame_set(1)
objects = [o for o in scene.objects if o.get('site_asset') and o.type in {'MESH','FONT','CURVE'}]
assert len(objects) == 141, 'Unexpected accepted source object count'
ground = bpy.data.objects['Terrain | flat isolated backdrop']
objects.append(ground)
ground.location.z += .01
select(objects)
bpy.ops.object.convert(target='MESH')
objects = list(bpy.context.selected_objects)
# Apply evaluated geometry but preserve parent/pivot transforms and named nodes.
shell = bpy.data.objects['Generated shell | preserved topology']
shell.data = shell.data.copy()
bm = bmesh.new()
bm.from_mesh(shell.data)
original_faces = len(bm.faces)
bmesh.ops.bisect_plane(bm, geom=list(bm.verts)+list(bm.edges)+list(bm.faces),
    dist=.00001, plane_co=(0,0,.18), plane_no=(0,0,1), clear_inner=True)
bm.to_mesh(shell.data)
bm.free()
bpy.ops.mesh.primitive_cube_add(size=1, location=(0,25,.09))
foundation = bpy.context.object
foundation.name = 'Bar foundation | repaired continuous apron'
foundation.dimensions = (14.8,9.01,.18)
bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
foundation.data.materials.append(bpy.data.materials['Layout | aged concrete'])
bevel = foundation.modifiers.new('Worn apron edge', 'BEVEL')
bevel.width = .018
bevel.segments = 2
bpy.ops.object.convert(target='MESH')
objects.append(foundation)
frame = [o for o in objects if o.get('category') in {'column','beam','conduit','fascia','roof_panel','roof_part','soffit'}]
pumps = [o for o in objects if o.get('category') == 'detailed_pump']
lamps = sorted([o for o in objects if o.get('category') == 'canopy_fixture'], key=lambda o:o.name)
screens = [o for o in objects if o.get('category') == 'pump_display']
signs = [o for o in objects if any(o.name.startswith(p) for p in ('Main sign | separate','Booze sign | separate','Open sign | separate','Porch 1 | separate','Porch 2 | separate'))]
assert len(pumps)==4 and len(lamps)==11 and len(screens)==4 and len(signs)==5
excluded = set(frame+pumps+lamps+screens+signs+[shell,ground])
props = [o for o in objects if o not in excluded]
print('GROUPS', {k:len(v) for k,v in [('frame',frame),('pumps',pumps),('props',props)]}, flush=True)
bake(frame, 'Station frame weather', {'base':2048,'mr':1024,'normal':1024}, textures)
bake([shell], 'Bar shell repaired', {'base':2048,'mr':1024,'normal':1024}, textures, preserve_uv=True)
bake(props, 'Station fittings', {'base':1024,'mr':512,'normal':512}, textures)
# Body and hose had overlapping source UVs in separate materials. Pack all four
# housings before baking so the rubber cannot overwrite the painted body atlas.
bake(pumps, 'Pump worn housing', {'base':2048,'mr':512,'normal':1024}, textures)
# The authored casing is already UV/PBR. A shared 512px texture set avoids decoding
# the original 4K generation repeatedly for a two-metre ceiling prop.
casing = bpy.data.materials['Material_0']
for node in casing.node_tree.nodes:
    if node.type == 'TEX_IMAGE' and node.image:
        node.image = node.image.copy()
        node.image.scale(512,512)
        node.image.pack()
principled(casing).inputs['Emission Strength'].default_value = 0
fixture_records = []
write_json(cache_path,dict(key=bake_key,images={p.name:sha(p) for p in textures.glob('*.png')
    if p.name.startswith(('Station ', 'Pump ', 'Bar '))}))
def fixture(obj, old_material, identity, color, strength, group, condition='healthy', weight=1):
    material = solid('Station emission | '+identity, (.035,.035,.035), .42)
    shader = principled(material)
    shader.inputs['Emission Color'].default_value = (*color,1)
    shader.inputs['Emission Strength'].default_value = strength
    for slot in obj.material_slots:
        if slot.material == old_material:
            slot.material = material
    fixture_records.append(dict(id=identity,node=obj.name,material=material.name,
        color=list(color),emission=strength,group=group,condition=condition,weight=weight))
for obj in lamps:
    objects.remove(obj)
    bpy.data.objects.remove(obj,do_unlink=True)
rails,lamps = build_station_lighting(frame,solid,fixture,fixture_records,bounds,xyz)
objects.extend(rails)
for obj in signs:
    if obj.name.startswith('Main'): key,color,group,strength='main-sign',(1,.62,.12),2,1
    elif obj.name.startswith('Booze'): key,color,group,strength='booze-sign',(1,.04,.3),3,.9
    elif obj.name.startswith('Open'): key,color,group,strength='open-sign',(.08,.35,1),3,.85
    else: key,color,group,strength=obj.name.split(' | ')[0].lower().replace(' ','-'),(1,.7,.4),2,.55
    fixture(obj,obj.material_slots[0].material,key,color,strength,group)
for obj in screens:
    active = 'P1_' in obj.name
    fixture(obj,obj.material_slots[0].material,'screen-'+obj.name.split('_')[2].lower(),
        (.08,.3,.55), .12 if active else 0, 1, 'healthy' if active else 'dead', 0)
ground_objects, ground_manifest = build_desert_ground(ground, args.ground_source, textures)
objects.extend(ground_objects)
rock_objects, rock_manifest = build_desert_rocks(ground, args.rock_source, textures)
objects.extend(rock_objects)
road_objects, road_manifest = build_desert_road(ground, args.road_source, textures, args.ground_source)
objects.extend(road_objects)
for obj in objects:
    for slot in obj.material_slots:
        slot.material.use_backface_culling = True
        shader = principled(slot.material)
        # Core glTF stores normalized factors. The profile supplies HDR emission
        # at runtime; restore it for the derived Blender review after export.
        shader.inputs['Emission Strength'].default_value = min(1, shader.inputs['Emission Strength'].default_value)
        shader.inputs['Alpha'].default_value = 1
    while len(obj.data.uv_layers)>1:
        obj.data.uv_layers.remove(obj.data.uv_layers[-1])
    if not obj.data.uv_layers:
        obj.data.uv_layers.new(name='UVMap')
    # glTF tangent export cannot process n-gons (letters and clipped apron edges).
    mesh = bmesh.new()
    mesh.from_mesh(obj.data)
    bmesh.ops.triangulate(mesh,faces=[f for f in mesh.faces if len(f.verts)>4])
    mesh.to_mesh(obj.data)
    mesh.free()

# Clear the raised remnant behind the front leaf after baking the shell UVs.
# Only the doorway spans this range of the original kit's front wall.
bm = bmesh.new()
bm.from_mesh(shell.data)
for x in (3.495, 4.605):
    bmesh.ops.bisect_plane(bm, geom=list(bm.verts)+list(bm.edges)+list(bm.faces),
        dist=.00001, plane_co=shell.matrix_world.inverted() @ Vector((x,0,0)),
        plane_no=shell.matrix_world.to_3x3().transposed() @ Vector((1,0,0)))
lip = [face for face in bm.faces if 3.495 < (p := shell.matrix_world @ face.calc_center_median()).x < 4.605
       and 20.95 < p.y < 22.0 and p.z < .65]
assert lip, 'Check the front door clearance on the new shell'
bmesh.ops.delete(bm, geom=lip, context='FACES')
bmesh.ops.triangulate(bm, faces=[f for f in bm.faces if len(f.verts)>4])
bm.to_mesh(shell.data)
bm.free()

collision_boxes = []
def collision(name, low, high):
    center = [(a+b)/2 for a,b in zip(low,high)]
    half = [(b-a)/2 for a,b in zip(low,high)]
    collision_boxes.append(dict(name=name,center=xyz(center),half_extents=[half[0],half[2],half[1]]))
for obj in objects:
    if obj.get('category') in {'column','detailed_pump','island'} or obj==foundation:
        collision(obj.name,*bounds(obj))
# Keep the existing apron as the step. Split the walls at the real jambs.
# Door leaves and furniture get individual colliders from the scene layout.
for side, y0, y1, left, right, top in (
        ('front', 20.7, 21.34, 3.495, 4.605, 2.60),
        ('rear', 29.10, 29.30, 3.825, 4.715, 2.41)):
    collision(f'Bar | {side} north', [-7.05,y0,.18], [left,y1,4.2])
    collision(f'Bar | {side} south', [right,y0,.18], [7.05,y1,4.2])
    collision(f'Bar | {side} lintel', [left,y0,top], [right,y1,4.2])
collision('Bar | north wall', [-7.05,20.7,.18], [-6.91,29.30,4.2])
collision('Bar | south wall', [6.91,20.7,.18], [7.05,29.30,4.2])
collision('Bar | ceiling', [-7.05,20.7,3.05], [7.05,29.30,4.2])
# Rain uses rendered triangles; the exploration camera uses these simple solids.
# Include the continuous roof so steep camera orbits stop below the soffit.
collision('Canopy | continuous roof',[-22,16,4.75],[-10,32,5.4])
# The Blender kit faces along -Y. The Unreal kit faces west. Move only
# the assembled roots, keeping the baked local geometry and hinge pivots.
def site_transform(x, y, old_x, old_y, angle):
    return (Matrix.Translation((x, y, 0)) @ Matrix.Rotation(math.radians(-angle), 4, 'Z')
            @ Matrix.Translation((-old_x, -old_y, 0)))


def moved(transform, position, direction=False):
    x, height, z = position
    basis = transform.to_3x3() if direction else transform
    return xyz(basis @ Vector((x, -z, height)))


fuel = site_transform(3.5, 16.75, -16, 24, 110)
stand = site_transform(13.5, 0, 0, 25, 90)
for obj in [bpy.data.objects['SITE | Forecourt'], *rails]:
    obj.matrix_world = fuel @ obj.matrix_world
for obj in [bpy.data.objects['SITE | Bar'], foundation]:
    obj.matrix_world = stand @ obj.matrix_world
bpy.context.view_layer.update()
for box in collision_boxes:
    is_bar = box['name'].startswith('Bar ')
    box['center'] = moved(stand if is_bar else fuel, box['center'])
    box['yaw_degrees'] = -90 if is_bar else -110
for record in fixture_records:
    if 'rectangle' in record:
        rect = record['rectangle']
        rect['position'] = moved(fuel, rect['position'])
        for key in ('half_u', 'half_v'):
            rect[key] = moved(fuel, rect[key], True)
        rect['source']['axis'] = moved(fuel, rect['source']['axis'], True)

for rock in rock_manifest['solid_bounds']:
    collision(rock['name'], rock['low'], rock['high'])

controls = {'front_door':'Front door | HINGE','rear_door':'Rear door | HINGE',
            'nozzle':'P1_NOZZLE_GRIP | move and rotate this',
            'hose':next(o.name for o in objects if o.get('category')=='pump_hose')}
parents = set()
for obj in objects:
    parent = obj.parent
    while parent:
        parents.add(parent)
        parent = parent.parent
select(objects+list(parents))
temporary = root/'station.pending.glb'
bpy.ops.export_scene.gltf(filepath=str(temporary),export_format='GLB',use_selection=True,
    export_yup=True,export_apply=True,export_animations=False,export_cameras=False,
    export_lights=False,export_extras=False,export_materials='EXPORT',export_texcoords=True,
    export_normals=True,export_tangents=True,export_vertex_color='ACTIVE',export_all_vertex_colors=False)
payload = temporary.read_bytes()
size = struct.unpack_from('<I',payload,12)[0]
doc = json.loads(payload[20:20+size])
for sampler in doc.get('samplers',[]):
    # Omitted minification delegates mip generation to the native renderer.
    # Explicit LINEAR suppresses mips and aliases badly on detailed worn paint.
    sampler.pop('minFilter',None)
# A shoulder repeats along the road, but its sand/asphalt ends must not wrap
# into each other through mip/aniso filtering.
shoulder = next(m for m in doc['materials'] if m['name']=='Road | shoulder')
sampler_index = len(doc['samplers'])
doc['samplers'].append(dict(wrapS=10497,wrapT=33071,magFilter=9729))
for texture in (shoulder['pbrMetallicRoughness']['baseColorTexture'],
                shoulder['pbrMetallicRoughness']['metallicRoughnessTexture'],shoulder['normalTexture']):
    doc['textures'][texture['index']]['sampler'] = sampler_index
assert not doc.get('extensionsRequired'), doc.get('extensionsRequired')
for material in doc.get('materials',[]):
    assert not material.get('doubleSided'), material['name']
    assert not material.get('extensions'), (material['name'],material.get('extensions'))
encoded = json.dumps(doc,separators=(',',':')).encode()
encoded += b' '*(-len(encoded)%4)
tail = payload[20+size:]
payload = struct.pack('<4sII',b'glTF',2,20+len(encoded)+len(tail))+struct.pack('<I4s',len(encoded),b'JSON')+encoded+tail
temporary.write_bytes(payload)
temporary.replace(root/'station.glb')
digest = sha(root/'station.glb')
native = 1469598103934665603
for byte in payload:
    native = ((native^byte)*1099511628211)&0xffffffffffffffff
identity = f'{native:016x}'
profile = dict(schema='cyberpunk-outdoor-profile-v1',id='outskirt-station-v01',
    geometry_sha256=digest,geometry_identity=identity,daylight_light_gain=.25,
    lights=[dict(position=moved(fuel,[-16,4.35,-24]),radius=9,intensity=[0,0,0]),
            dict(position=moved(fuel,[-16,4.35,-20]),radius=10,intensity=[0,0,0]),
            dict(position=moved(stand,[-2,3.4,-20]),radius=8,intensity=[22,12,4]),
            dict(position=moved(stand,[4.1,3.2,-20.1]),radius=5,intensity=[9,4,10])],
    shelter_bounds=[[-2,-20.8,9,-12.7],[10,-6.5,17.3,6.5]],
    puddles=[[-2.65,-7.55,3,1.575],[-6.75,-11.6,1.65,1.1],[4,-8,1.6,1.2],
             [-11,-5,1.6,3.3],[-16,-1.6,3.2,1.4],
             [12.4,-9,1.65,.7],[7,-2.5,1.6,.9],
             [0,3.8,1.2,.75],[-6,5,.9,.6],[5,2.5,.65,.5]],
    acoustics=[dict(roof=[3.5,-16.75],eave=[1.58,-11.49],ground=[1.1,-10.1]),
               dict(roof=[13.5,0],eave=[9.4,0],ground=[8.2,0])],
    fixtures=fixture_records,rain_cover_min_altitude=.001,
    rain_cover_excluded_nodes=[o.name for o in signs if 'separate letters' in o.name])
encounter = dict(schema='pokemon-cyberpunk-outskirt-encounter-v4',
    layout='../../../config/scenes/outskirt_station_layout.json',wes_spawn=[1,.9,-2],
    willie_spawn=[-1.25,.9,-2],willie_yaw_degrees=90,interaction_radius=2,
    exit_boundary=dict(source='Detailed station review bounds, engine meters',
        edges=[[[-24,-29],[23,-29]],[[23,-29],[23,16]],[[23,16],[-24,16]],[[-24,16],[-24,-29]]]),
    willie_model='willie/output/willie_engine.glb',willie_idle_animation='rider_m_a1_1_Idle',
    locomotion=dict(walk_speed=2,run_speed=4.5),
    camera=dict(pivot_offset=[0,.45,0],distance=7,pitch_radians=.32,yaw_radians=0,
                follow_half_life_seconds=.08,far_plane=160),
    collision=dict(mesh_nodes=[ground.name],boxes=collision_boxes))
for filename,value in [('profile.json',profile),('encounter.json',encounter),
                       ('fixtures.json',dict(schema='cyberpunk-station-controls-v1',fixtures=fixture_records,controls=controls))]:
    write_json(root/filename,value)
manifest = dict(schema='cyberpunk-station-export-v1',source=str(source),source_sha256=source_hash,
    recipes=recipes,blender=bpy.app.version_string,geometry_sha256=digest,geometry_identity=identity,
    geometry_bytes=len(payload),mesh_count=len(objects),collision_boxes=len(collision_boxes),
    fixture_count=len(lamps),pump_count=len(pumps),column_count=len([o for o in frame if o.get('category')=='column']),
    foundation_repair=dict(original_faces=original_faces,export_faces=len(shell.data.polygons),replacement=foundation.name),
    axis='Blender (x,y,z) -> engine (x,z,-y)',controls=controls,ground=ground_manifest,rocks=rock_manifest,road=road_manifest,
    outputs={f:sha(root/f) for f in ['station.glb','profile.json','encounter.json','fixtures.json']})
assert sha(source)==source_hash
write_json(root/'manifest.json',manifest)
# Match the independent native wrap axes in the derived Blender review.
material = bpy.data.materials['Road | shoulder']
nodes, links = material.node_tree.nodes, material.node_tree.links
uv = nodes.new('ShaderNodeTexCoord')
split = nodes.new('ShaderNodeSeparateXYZ');links.new(uv.outputs['UV'],split.inputs[0])
repeat = nodes.new('ShaderNodeMath');repeat.operation='FRACT';links.new(split.outputs['X'],repeat.inputs[0])
combine = nodes.new('ShaderNodeCombineXYZ')
links.new(repeat.outputs[0],combine.inputs['X']);links.new(split.outputs['Y'],combine.inputs['Y'])
for node in nodes:
    if node.type=='TEX_IMAGE':
        node.extension='EXTEND';links.new(combine.outputs[0],node.inputs['Vector'])
# Retain a derived portable authoring copy for visual comparison and export debugging.
for record in fixture_records:
    principled(bpy.data.materials[record['material']]).inputs['Emission Strength'].default_value = record['emission']
bpy.ops.wm.save_as_mainfile(filepath=str(root/'station-portable.blend'))
print('OUTSKIRT_STATION_EXPORT', json.dumps(manifest), flush=True)
