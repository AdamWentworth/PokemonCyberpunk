"""Save a packed derived Blender review and render the actual exported materials."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

import bpy
from mathutils import Vector

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', type=Path, required=True)
parser.add_argument('--rocks', action='store_true')
args = parser.parse_args(sys.argv[sys.argv.index('--')+1:])
root = args.output.resolve()
root.mkdir(parents=True, exist_ok=True)
scene = bpy.context.scene
scene.render.engine = 'BLENDER_EEVEE_NEXT'
scene.render.resolution_x = 1600
scene.render.resolution_y = 1000
scene.render.resolution_percentage = 100
scene.render.image_settings.file_format = 'PNG'
scene.eevee.taa_render_samples = 48
for name in ('61 Layout guides', '60 Battle proxies'):
    collection = bpy.data.collections.get(name)
    if collection:
        collection.hide_render = collection.hide_viewport = True
env = bpy.data.objects['SITE REVIEW | daylight 0 night / 1 day']
env['daylight'] = 1.
env.update_tag()
scene.frame_set(1)
scene.camera = bpy.data.objects['13 REVIEW | south frontage']
bpy.context.view_layer.update()
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == 'VIEW_3D':
            area.spaces.active.region_3d.view_perspective = 'CAMERA'
if args.rocks:
    camera = bpy.data.objects.new('14 REVIEW | rock detail', bpy.data.cameras.new('Rock detail'))
    scene.collection.objects.link(camera)
    camera.location = (-25, -15, 2.6)
    camera.rotation_euler = (Vector((-21, -10, .25))-camera.location).to_track_quat('-Z', 'Y').to_euler()
    camera.data.lens = 45
bpy.ops.file.pack_all()
path = root/('outskirt-stand-desert-rocks-v01.blend' if args.rocks else 'outskirt-stand-desert-ground-v01.blend')
bpy.ops.wm.save_as_mainfile(filepath=str(path))
views = [('01-daylight-site', '13 REVIEW | south frontage', 1),
         ('02-daylight-approach', '04 FIELD | approach', 1),
         ('03-night-site', '13 REVIEW | south frontage', 0)]
if args.rocks:
    views += [('05-rocks-overview', '02 SITE | arena and station', 1),
              ('06-rock-detail', '14 REVIEW | rock detail', 1)]
for filename, camera, day in views:
    scene.camera = bpy.data.objects[camera]
    env['daylight'] = day
    env.update_tag()
    scene.frame_set(1)
    bpy.context.view_layer.update()
    scene.render.filepath = str(root/(filename+'.png'))
    bpy.ops.render.render(write_still=True)
    print('DESERT_REVIEW', filename, flush=True)
(root/'review.json').write_text(json.dumps(dict(blend=str(path),
    sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
    renders=[name+'.png' for name, unused, day in views]), indent=2)+'\n')
