"""Author sparse static desert clusters from private meshes and portable PBR maps."""
import hashlib
import json
from pathlib import Path

import bpy
import bmesh
import numpy as np
from mathutils import Vector

from outskirt_desert_ground import read_image, save_map, sha
from outskirt_station_bake import bake, portable_material, principled, select
from outskirt_road_layout import box_clear


FILES = ('desert_rocks_set_a_small_a.glb', 'desert_rocks_set_a_w220_h110.glb',
         'sandstone_cluster.glb', 'cliff_rock_02_300_d.png', 'cliff_rock_02_300_n.png',
         'debris__color.png', 'debris__normal.png')
CENTERS = ((-21, -10), (22, -9), (-28, 0), (28, 22), (-29, 21), (13, 26),
           (-28, 40), (16, 40), (-9, 49), (35, 35), (-43, 24), (43, 3),
           (-42, -22), (38, -30), (-48, 56), (44, 62), (10, 72), (-30, 85))


def bounds(obj):
    points = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    return [min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]


def allowed(low, high):
    if not box_clear(low, high):
        return False
    nearest = [max(low[i], min(0, high[i])) for i in range(2)]
    if np.hypot(*nearest) < 18.5:
        return False
    for left, bottom, right, top in ((-24, 12, -8, 34), (-9, 18, 9, 32), (-4, 0, 9, 22)):
        if low[0] < right and high[0] > left and low[1] < top and high[1] > bottom:
            return False
    return True


def import_mesh(path, collection):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    imported = set(bpy.data.objects)-before
    meshes = [o for o in imported if o.type == 'MESH']
    assert len(meshes) == 1, f'Expected one highest-detail mesh in {path}'
    obj = meshes[0]
    matrix = obj.matrix_world.copy()
    obj.parent = None
    obj.matrix_world = matrix
    for owner in list(obj.users_collection):
        owner.objects.unlink(obj)
    collection.objects.link(obj)
    for other in imported-{obj}:
        bpy.data.objects.remove(other, do_unlink=True)
    select([obj])
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    while len(obj.data.uv_layers) > 1:
        obj.data.uv_layers.remove(obj.data.uv_layers[-1])
    for attr in list(obj.data.color_attributes):
        obj.data.color_attributes.remove(attr)
    return obj


def converted_map(source, output, size, normal=False, tint=None):
    data = read_image(source)
    if normal:
        xy = data[:, :, :2]*2-1
        xy[:, :, 1] *= -1
        z = np.sqrt(np.maximum(.001, 1-np.square(xy).sum(axis=2)))
        data = np.dstack((xy, z))
        data /= np.linalg.norm(data, axis=2)[..., None]
        data = data*.5+.5
    elif tint is not None:
        detail = np.clip(data.mean(axis=2)/data.mean(), .35, 1.7)**.8
        data = detail[..., None]*np.array(tint)
    while data.shape[0] > size:
        h, w = data.shape[:2]
        data = data.reshape(h//2, 2, w//2, 2, 3).mean(axis=(1, 3))
    save_map(output, np.clip(data, 0, 1))
    image = bpy.data.images.load(str(output), check_existing=False)
    image.colorspace_settings.name = 'Non-Color' if normal else 'sRGB'
    return image


def build(ground, source, output):
    source, output = Path(source).resolve(), Path(output).resolve()
    missing = [name for name in FILES if not (source/name).is_file()]
    if missing:
        raise FileNotFoundError(f'Desert rock sources missing: {missing}')
    inputs = {name: sha(source/name) for name in FILES}
    key = hashlib.sha256((sha(__file__)+sha(Path(__file__).with_name('outskirt_station_bake.py'))+
                          json.dumps(inputs, sort_keys=True)).encode()).hexdigest()
    cache_path = output/'rocks-cache.json'
    cache = json.loads(cache_path.read_text()) if cache_path.exists() else {}
    reuse = cache.get('key') == key and all((output/name).is_file() and sha(output/name) == digest
                                           for name, digest in cache.get('images', {}).items())
    reuse = reuse and len(cache.get('images', {})) == 3
    collection = bpy.data.collections.new('30 Desert rock clusters')
    bpy.context.scene.collection.children.link(collection)
    templates = [import_mesh(source/name, collection) for name in FILES[:3]]
    # The source rubble is a group of loose fragments at different local heights.
    # Seat each connected fragment before placing the cluster on our flat sand.
    rubble = bmesh.new()
    rubble.from_mesh(templates[2].data)
    bmesh.ops.remove_doubles(rubble, verts=list(rubble.verts), dist=.00001)
    unseen = set(rubble.verts)
    while unseen:
        pending, island = [unseen.pop()], []
        while pending:
            vertex = pending.pop()
            island.append(vertex)
            for edge in vertex.link_edges:
                other = edge.other_vert(vertex)
                if other in unseen:
                    unseen.remove(other)
                    pending.append(other)
        bottom = min(v.co.z for v in island)
        for vertex in island:
            vertex.co.z -= bottom
    rubble.to_mesh(templates[2].data)
    rubble.free()
    cliff_base = converted_map(source/'cliff_rock_02_300_d.png', output/'rock-source-base.png', 1024,
                               tint=(.59, .46, .33))
    cliff_normal = converted_map(source/'cliff_rock_02_300_n.png', output/'rock-source-normal.png', 512, normal=True)
    authored = bpy.data.materials.new('Rock | authored warm cliff stone')
    authored.use_nodes = True
    shader = principled(authored)
    shader.inputs['Roughness'].default_value = .93
    nodes, links = authored.node_tree.nodes, authored.node_tree.links
    uv = nodes.new('ShaderNodeTexCoord')
    scale = nodes.new('ShaderNodeVectorMath')
    scale.operation = 'SCALE'
    scale.inputs[3].default_value = 3
    links.new(uv.outputs['UV'], scale.inputs[0])
    for role, image in (('base', cliff_base), ('normal', cliff_normal)):
        texture = nodes.new('ShaderNodeTexImage')
        texture.image = image
        links.new(scale.outputs[0], texture.inputs['Vector'])
        if role == 'base':
            links.new(texture.outputs['Color'], shader.inputs['Base Color'])
        else:
            normal = nodes.new('ShaderNodeNormalMap')
            normal.inputs['Strength'].default_value = .5
            links.new(texture.outputs['Color'], normal.inputs['Color'])
            links.new(normal.outputs['Normal'], shader.inputs['Normal'])
    for obj in templates[:2]:
        obj.data.materials.clear()
        obj.data.materials.append(authored)
    bake(templates[:2], 'Desert rock', {'base': 512, 'normal': 512, 'mr': 64}, output, reuse=reuse)
    cache_images = [output/('Desert rock-'+role+'.png') for role in ('base', 'normal', 'mr')]
    cache_path.write_text(json.dumps(dict(key=key, images={p.name: sha(p) for p in cache_images}), indent=2)+'\n')
    rubble_images = dict(base=converted_map(source/'debris__color.png', output/'rock-rubble-base.png', 512,
                                           tint=(.56, .44, .32)),
                         normal=converted_map(source/'debris__normal.png', output/'rock-rubble-normal.png', 256, normal=True))
    save_map(output/'rock-rubble-mr.png', np.tile([1, .95, 0], (16, 16, 1)))
    rubble_images['mr'] = bpy.data.images.load(str(output/'rock-rubble-mr.png'), check_existing=False)
    rubble_images['mr'].colorspace_settings.name = 'Non-Color'
    templates[2].data.materials.clear()
    templates[2].data.materials.append(portable_material('Rock | sandstone rubble', rubble_images))

    rng = np.random.default_rng(714)
    groups, placements, solids = [[], []], [], []
    for cluster, center in enumerate(CENTERS):
        for part in range(6):
            solid = part < 2
            template = templates[(cluster+part) % 2] if solid else templates[2]
            obj = template.copy()
            obj.name = f'Desert rock | cluster {cluster+1:02d} piece {part+1:02d}'
            collection.objects.link(obj)
            scale = rng.uniform(.38, .72) if solid else rng.uniform(.8, 1.5)
            if solid and part == 1:
                scale *= .62
            obj.scale = (scale, scale*rng.uniform(.82, 1.12), scale*rng.uniform(.72, .96))
            obj.rotation_euler.z = rng.uniform(0, np.pi*2)
            x, y = np.array(center)+rng.uniform(-1.6, 1.6, 2)
            obj.location = (x, y, 0)
            bpy.context.view_layer.update()
            low, high = bounds(obj)
            if not allowed(low, high):
                bpy.data.objects.remove(obj, do_unlink=True)
                continue
            hit, point, normal, face = ground.ray_cast(Vector((x, y, 5)), Vector((0, 0, -1)))
            assert hit
            obj.location.z += point.z-low[2]-(.09 if solid else .025)
            bpy.context.view_layer.update()
            low, high = bounds(obj)
            record = dict(name=obj.name, cluster=cluster+1, kind='rock' if solid else 'rubble',
                          source=FILES[templates.index(template)], matrix=[list(row) for row in obj.matrix_world],
                          low=low, high=high, triangles=len(obj.data.polygons))
            placements.append(record)
            groups[0 if solid else 1].append(obj)
            if solid:
                solids.append(dict(name=obj.name, low=low, high=high))
    for obj in templates:
        bpy.data.objects.remove(obj, do_unlink=True)
    objects = []
    for name, group in zip(('Terrain | desert rock clusters', 'Terrain | sandstone rubble clusters'), groups):
        select(group)
        bpy.ops.object.join()
        obj = bpy.context.object
        obj.name = name
        obj['desert_rock_clusters'] = True
        objects.append(obj)
    return objects, dict(source=str(source), inputs=inputs, placements=placements, solid_bounds=solids,
                         cluster_count=len(CENTERS), render_meshes=[o.name for o in objects],
                         triangles=sum(len(o.data.polygons) for o in objects), battle_clear_radius=18.5,
                         material_note='Source geometry and texture detail; authored tint, PBR bake and placement. No retail multilayer reconstruction.')
