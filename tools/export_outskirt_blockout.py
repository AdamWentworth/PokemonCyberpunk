"""Run inside Blender. Export the approved blockout without changing its .blend."""
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path
import sys

import bpy
from mathutils import Vector

parser = argparse.ArgumentParser()
parser.add_argument('--output', required=True)
args = parser.parse_args(sys.argv[sys.argv.index('--') + 1:])
root = Path(args.output).resolve()
root.mkdir(parents=True, exist_ok=True)
source = Path(bpy.data.filepath)
allowed = {'00 Terrain', '10 Bar shell', '11 Openings and interior', '20 Canopy',
           '30 Pumps and islands', '40 Signs and fixtures', '50 Roof equipment'}
objects = [o for o in bpy.context.scene.objects if o.type in {'MESH','FONT','CURVE'}
           and any(c.name in allowed for c in o.users_collection)]
assert len(objects) > 50, 'Expected the authored station collections'
for o in bpy.context.scene.objects:
    o.select_set(False)
for o in objects:
    o.hide_set(False)
    o.hide_viewport = False
    o.hide_render = False
    o.select_set(True)
bpy.context.view_layer.objects.active = objects[0]
bpy.ops.object.convert(target='MESH')
objects = list(bpy.context.selected_objects)
for mat in bpy.data.materials:
    mat.use_backface_culling = True
    if mat.use_nodes:
        for node in mat.node_tree.nodes:
            if node.type == 'BSDF_PRINCIPLED':
                # Native glTF uses core emissiveFactor; local lights provide illumination.
                node.inputs['Emission Strength'].default_value = min(1, node.inputs['Emission Strength'].default_value)

# A small deterministic tangent-space normal texture proves the material path.
# This is a technical corrugation sample, not the final pump artwork.
pump = bpy.data.materials['Pump | muted blue gray']
shader = pump.node_tree.nodes.get('Principled BSDF')
shader.inputs['Roughness'].default_value = .32
shader.inputs['Metallic'].default_value = .4
image = bpy.data.images.new('blockout-pump-normal', width=32, height=32, alpha=False)
image.colorspace_settings.name = 'Non-Color'
pixels = []
for y in range(32):
    for x in range(32):
        nx = .18 * math.sin(x*math.tau/8)
        pixels.extend((nx*.5+.5, .5, math.sqrt(1-nx*nx)*.5+.5, 1))
image.pixels[:] = pixels
image.pack()
tex = pump.node_tree.nodes.new('ShaderNodeTexImage')
tex.image = image
normal = pump.node_tree.nodes.new('ShaderNodeNormalMap')
pump.node_tree.links.new(tex.outputs['Color'], normal.inputs['Color'])
pump.node_tree.links.new(normal.outputs['Normal'], shader.inputs['Normal'])

# Foot plane exactly at zero; Blender review terrain top is only 1 cm below it.
ground = next(o for o in objects if o.name == 'Terrain | flat isolated backdrop')
ground.location.z += .01
collision = [ground.name]
# The authored blockout obstacles are axis-aligned boxes. Use their dimensions,
# not decorative bevel triangles, for stable walk/step and doorway collision.
collision_boxes = []
for obj in objects:
    if not (obj.get('clearance_obstacle') or obj.name.startswith(('Entry | jamb', 'Old shop | window'))):
        continue
    corners = [obj.matrix_world @ Vector(corner) for corner in obj.bound_box]
    low = [min(p[i] for p in corners) for i in range(3)]
    high = [max(p[i] for p in corners) for i in range(3)]
    center = [(low[i]+high[i])/2 for i in range(3)]
    half = [(high[i]-low[i])/2 for i in range(3)]
    collision_boxes.append({'name': obj.name, 'center': [center[0],center[2],-center[1]],
                            'half_extents': [half[0],half[2],half[1]]})
temporary = root/'station.pending.glb'
bpy.ops.export_scene.gltf(filepath=str(temporary), export_format='GLB', use_selection=True,
    export_yup=True, export_apply=True, export_animations=False, export_cameras=False,
    export_lights=False, export_extras=False, export_materials='EXPORT', export_texcoords=True,
    export_normals=True, export_tangents=True)
payload = temporary.read_bytes()
assert payload[:4] == b'glTF'
# Phlosion owns mip generation/filtering. Blender emits a mip minFilter by default.
json_size = struct.unpack_from('<I', payload, 12)[0]
document = json.loads(payload[20:20+json_size])
for sampler in document.get('samplers', []):
    sampler['minFilter'] = 9729
json_bytes = json.dumps(document, separators=(',', ':')).encode('utf-8')
json_bytes += b' ' * (-len(json_bytes) % 4)
tail = payload[20+json_size:]
payload = struct.pack('<4sII', b'glTF', 2, 20+len(json_bytes)+len(tail)) + struct.pack('<I4s', len(json_bytes), b'JSON') + json_bytes + tail
temporary.write_bytes(payload)
digest = hashlib.sha256(payload).hexdigest()
source_identity = 1469598103934665603
for byte in payload:
    source_identity = ((source_identity ^ byte) * 1099511628211) & 0xffffffffffffffff
source_identity = f'{source_identity:016x}'
target = root/'station.glb'
if target.exists() and hashlib.sha256(target.read_bytes()).hexdigest() == digest:
    temporary.unlink()
else:
    temporary.replace(target)

profile = {
    'schema': 'cyberpunk-outdoor-profile-v1', 'id': 'outskirt-blockout-v01',
    'geometry_sha256': digest, 'geometry_identity': source_identity, 'daylight_light_gain': .3,
    'lights': [
        {'position': [-22,4.45,-21], 'radius': 7, 'intensity': [22,1.5,7]},
        {'position': [-16,4.45,-21], 'radius': 7, 'intensity': [2,7,24]},
        {'position': [0,3.7,-20.4], 'radius': 8, 'intensity': [20,11,3]}],
    'shelter_bounds': [[-24.7,-25.7,-7.3,-18.3],[-6.7,-28.7,6.7,-21.3]],
    'puddles': [[-18,-16,.9,.6],[-12,-16,1.1,.7],[3,-18.7,.8,.6],
                [0,3.8,1.2,.75],[-6,5,.9,.6],[5,2.5,.65,.5]],
    'acoustics': [
        {'roof': [-16,-22], 'eave': [-16,-18.2], 'ground': [-16,-17.3]},
        {'roof': [3,-25], 'eave': [3,-20.9], 'ground': [3,-19.1]}]
}
encounter = {
    'schema': 'pokemon-cyberpunk-outskirt-encounter-v4',
    'wes_spawn': [-7,.9,4], 'willie_spawn': [-9.25,.9,4], 'willie_yaw_degrees':90,
    'interaction_radius':2, 'exit_boundary': {'source':'Authored blockout review bounds in engine meters',
        'edges': [[[-35,-38],[25,-38]],[[25,-38],[25,25]],[[25,25],[-35,25]],[[-35,25],[-35,-38]]]},
    'willie_model':'willie/output/willie_engine.glb','willie_idle_animation':'rider_m_a1_1_Idle',
    'locomotion':{'walk_speed':2,'run_speed':4.5},
    'camera':{'pivot_offset':[0,.45,0],'distance':7,'pitch_radians':.32,'yaw_radians':0,
              'follow_half_life_seconds':.08,'far_plane':160},
    'collision':{'mesh_nodes':collision,'boxes':collision_boxes}
}
manifest = {'schema':'cyberpunk-blockout-export-v1','source':str(source),
    'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest(),
    'exporter_sha256':hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
    'blender':bpy.app.version_string,'geometry_sha256':digest,'geometry_identity':source_identity,'geometry_bytes':len(payload),
    'mesh_count':len(objects),'collision_nodes':len(collision),'collision_boxes':len(collision_boxes),'axis':'Blender (x,y,z) -> engine (x,z,-y)',
    'source_concept':'outskirt-stand-dusk-wide-v05','excluded':'review proxies, guides, cameras, references and Blender lights'}
for filename,data in [('profile.json',profile),('encounter.json',encounter),('manifest.json',manifest)]:
    (root/filename).write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
print('OUTSKIRT_EXPORT', json.dumps(manifest))
