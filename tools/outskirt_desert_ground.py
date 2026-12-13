"""Blender ground authoring from private terrain samples; standard glTF PBR only."""
import hashlib
import json
from pathlib import Path

import bpy
import numpy as np
from mathutils import Matrix

from outskirt_station_bake import portable_material
from outskirt_road_layout import clearance


SOURCES = ('sand_loose_01_300', 'sand_dry_cracked_01_300',
           'gravel_01_300', 'soil_generic_sandy_01_300')
FILES = [name + suffix + '.png' for name in SOURCES for suffix in ('_d', '_n')]
ATLAS_METERS = 64.0


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def smooth(a, b, x):
    t = np.clip((x-a)/(b-a), 0, 1)
    return t*t*(3-2*t)


def noise(x, y, cells, seed=0, periodic=False):
    """Smooth deterministic value noise, periodic for the material tile."""
    x, y = x*cells, y*cells
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x-ix, y-iy
    fx, fy = fx*fx*(3-2*fx), fy*fy*(3-2*fy)
    def corner(dx, dy):
        a, b = ix+dx, iy+dy
        if periodic:
            a, b = a % cells, b % cells
        h = np.sin(a*127.1+b*311.7+seed*74.7)*43758.5453
        return h-np.floor(h)
    return ((1-fx)*corner(0, 0)+fx*corner(1, 0))*(1-fy) + ((1-fx)*corner(0, 1)+fx*corner(1, 1))*fy


def read_image(path):
    img = bpy.data.images.load(str(path), check_existing=False)
    img.colorspace_settings.name = 'Non-Color'
    values = np.empty(img.size[0]*img.size[1]*4, dtype=np.float32)
    img.pixels.foreach_get(values)
    result = values.reshape(img.size[1], img.size[0], 4)[:, :, :3].copy()
    bpy.data.images.remove(img)
    return result


def sample(image, u, v):
    h, w = image.shape[:2]
    x, y = (u % 1)*w, (v % 1)*h
    ix, iy = x.astype(int), y.astype(int)
    fx, fy = (x-ix)[..., None], (y-iy)[..., None]
    return ((1-fx)*image[iy % h, ix % w]+fx*image[iy % h, (ix+1) % w])*(1-fy) + ((1-fx)*image[(iy+1) % h, ix % w]+fx*image[(iy+1) % h, (ix+1) % w])*fy


def prefilter(image, pixels_per_tile):
    # Area-filter the source before resampling into the atlas: bilinear sampling
    # alone aliases sub-texel cracks and gravel into isolated bright/dark dots.
    while image.shape[0]/2 >= pixels_per_tile:
        h, w = image.shape[:2]
        image = image.reshape(h//2, 2, w//2, 2, 3).mean(axis=(1, 3))
    return image


def save_map(path, data):
    h, w = data.shape[:2]
    image = bpy.data.images.new(path.stem, width=w, height=h, alpha=False)
    image.colorspace_settings.name = 'Non-Color'
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[:, :, :3] = data
    image.pixels.foreach_set(rgba.ravel())
    image.file_format, image.filepath_raw = 'PNG', str(path)
    image.save()
    bpy.data.images.remove(image)


def material_maps(source, output):
    inputs = {name: sha(source/name) for name in FILES}
    key = sha(__file__) + json.dumps(inputs, sort_keys=True)
    key = hashlib.sha256(key.encode()).hexdigest()
    cache_path = output/'ground-cache.json'
    cache = json.loads(cache_path.read_text()) if cache_path.exists() else {}
    paths = {role: output/f'desert-{role}.png' for role in ('base', 'normal', 'mr')}
    cached = cache.get('key') == key and all(p.exists() and sha(p) == cache.get('images', {}).get(p.name) for p in paths.values())
    if not cached:
        diffuse = [read_image(source/(name+'_d.png')) for name in SOURCES]
        normals = [read_image(source/(name+'_n.png')) for name in SOURCES]
        # Albedo inputs are neutral masks in the original multilayer terrain.
        # Tint and placement here are authored, not recovered world-layer weights.
        colors = np.array([[.625, .50, .37], [.55, .38, .25],
                           [.50, .42, .32], [.60, .45, .31]], dtype=np.float32)
        means = [float(im.mean()) for im in diffuse]
        for role, size in (('base', 3072), ('normal', 1536), ('mr', 512)):
            result = np.zeros((size, size, 3), dtype=np.float32)
            # Whole source repeats and periodic blend weights make the atlas
            # seamless. Use this same full PBR material across the entire site.
            tiles = round(ATLAS_METERS/3)
            detail_maps = [prefilter(im, size/tiles) for im in (normals if role == 'normal' else diffuse)]
            for first in range(0, size, 64):
                u, v = np.meshgrid((np.arange(size)+.5)/size, (np.arange(first, min(first+64, size))+.5)/size)
                large = noise(u, v, 13, 7, True)*.55+noise(u, v, 35, 13, True)*.30+noise(u, v, 121, 3, True)*.15
                fine = noise(u, v, 79, 3, True)
                hard = smooth(.42, .57, large)
                gravel = smooth(.57, .76, noise(u, v, 19, 31, True))*.55
                soil = smooth(.52, .75, fine)*.23
                weights = [(1-hard)*(1-gravel)*(1-soil), hard*(1-gravel)*(1-soil), gravel, soil*(1-gravel)]
                value = np.zeros((*u.shape, 3), dtype=np.float32)
                for i, weight in enumerate(weights):
                    # 3 m source tiles inside a unique site-wide blend atlas.
                    su = u*tiles+i*.173 + .11*np.sin(v*np.pi*18)
                    sv = v*tiles+i*.319 + .11*np.sin(u*np.pi*12)
                    if role == 'base':
                        d = sample(detail_maps[i], su, sv).mean(axis=2)
                        detail = np.clip(d/means[i], .3, 1.6)**.83
                        value += weight[..., None]*colors[i]*detail[..., None]
                    elif role == 'normal':
                        xy = sample(detail_maps[i], su, sv)[:, :, :2]*2-1
                        # Reconstruct Z: several WolvenKit BC5 exports store zero B.
                        # Convert the source tangent-Y convention to glTF/OpenGL.
                        xy[:, :, 1] *= -1
                        xy *= (.42, .85, .65, .48)[i]
                        z = np.sqrt(np.maximum(.01, 1-(xy*xy).sum(axis=2)))
                        value += weight[..., None]*np.dstack((xy, z))
                    else:
                        rough = (.94, .91, .88, .93)[i]
                        value += weight[..., None]*np.array([1, rough, 0])
                if role == 'base':
                    value *= (.94+.10*fine)[..., None]
                elif role == 'normal':
                    value /= np.linalg.norm(value, axis=2)[..., None]
                    value = value*.5+.5
                result[first:first+len(u)] = np.clip(value, 0, 1)
            save_map(paths[role], result)
        cache_path.write_text(json.dumps(dict(key=key, images={p.name: sha(p) for p in paths.values()}), indent=2)+'\n')
    images = {}
    for role, path in paths.items():
        image = bpy.data.images.load(str(path), check_existing=False)
        image.colorspace_settings.name = 'sRGB' if role == 'base' else 'Non-Color'
        images[role] = image
    return images, inputs


def build(ground, source, output):
    source, output = Path(source).resolve(), Path(output).resolve()
    missing = [name for name in FILES if not (source/name).is_file()]
    if missing:
        raise FileNotFoundError(f'Desert source maps missing in {source}: {missing}')
    output.mkdir(parents=True, exist_ok=True)
    images, inputs = material_maps(source, output)
    material = portable_material('Ground | ochre hardpan sand and gravel', images)
    nodes, links = material.node_tree.nodes, material.node_tree.links
    for node in nodes:
        if node.type == 'TEX_IMAGE':
            node.extension = 'REPEAT'
    shader = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
    base = shader.inputs['Base Color'].links[0].from_socket
    tint = nodes.new('ShaderNodeVertexColor')
    tint.layer_name = 'DesertTint'
    multiply = nodes.new('ShaderNodeMixRGB')
    multiply.blend_type = 'MULTIPLY'
    multiply.inputs[0].default_value = 1
    links.new(base, multiply.inputs[1])
    links.new(tint.outputs['Color'], multiply.inputs[2])
    links.new(multiply.outputs[0], shader.inputs['Base Color'])

    # Dense only near the site. Shared rows avoid cracks at the far-field joins.
    outer = [45, 52, 62, 76, 96, 125, 170, 250, 360, 500]
    axis = np.array([-p for p in reversed(outer)]+list(range(-40, 41))+outer, dtype=float)
    x, y = np.meshgrid(axis, axis)
    outside = np.maximum.reduce((-36-x, x-26, -26-y, y-40, np.zeros_like(x)))
    macro = noise(x/42, y/42, 1, 19)*.7+noise(x/13, y/13, 1, 17)*.3
    heights = smooth(1, 16, outside)*(.10+.32*(macro-.5))
    # Flat foreground, buildings, puddles and encounter remain exactly at z=0.
    vertices = np.stack((x, y, heights), axis=-1).reshape(-1, 3)
    n = len(axis)
    faces = [(j*n+i, j*n+i+1, (j+1)*n+i+1, (j+1)*n+i) for j in range(n-1) for i in range(n-1)]
    mesh = bpy.data.meshes.new('Desert ground | continuous textured sand')
    mesh.from_pydata(vertices.tolist(), [], faces)
    mesh.update()
    ground.data = mesh
    ground.matrix_world = Matrix.Identity(4)
    ground.modifiers.clear()
    ground.data.materials.append(material)
    ground['desert_ground_version'] = 2
    uv = mesh.uv_layers.new(name='UVMap')
    indices = np.array([loop.vertex_index for loop in mesh.loops])
    # World-scale UVs continue the same sand, hardpan and gravel to every edge.
    coords = vertices[:, :2].copy()
    coords += [40, 20]
    uv.data.foreach_set('uv', (coords[indices]/ATLAS_METERS).astype(np.float32).ravel())
    colors = np.ones((len(vertices), 4), dtype=np.float32)
    shade = .74+.25*macro.ravel()
    colors[:, :3] = shade[:, None]*[1, .96, .90]
    attr = mesh.color_attributes.new(name='DesertTint', type='FLOAT_COLOR', domain='POINT')
    attr.data.foreach_set('color', colors.ravel())
    mesh.color_attributes.active_color = attr
    for polygon in mesh.polygons:
        polygon.use_smooth = True
    assert float(np.abs(heights[outside <= 1]).max()) == 0
    assert all(p.normal.z > .98 for p in mesh.polygons)
    stats = dict(vertices=len(vertices), triangles=len(faces)*2,
                 height_min=float(heights.min()), height_max=float(heights.max()),
                 flat_playable_bounds=[-36, -26, 26, 40], texture_atlas_meters=ATLAS_METERS,
                 textured_ground_meters=1000.0, texture_wrap='repeat',
                 decoded_texture_bytes=sum(im.size[0]*im.size[1]*4 for im in images.values()))
    stones = build_stones(ground.users_collection[0])
    return [stones], dict(source=str(source), inputs=inputs, stats=stats,
                         source_kind='CP2077 2.31 terrain maps; authored blend and geometry')


def build_stones(collection):
    """One cheap mesh of ankle-small gravel, outside the battle footprint."""
    rng = np.random.default_rng(417)
    vertices, faces = [], []
    for unused in range(1900):
        x, y = rng.uniform([-35, -25], [25, 39])
        if x*x+y*y < 13*13 or (-8<x<15 and 7<y<27) or (8<x<20 and -9<y<9):
            continue
        if clearance(x, y)<0:
            continue
        if noise(x/8, y/8, 1, 21) < .43:
            continue
        radius = rng.uniform(.018, .09)
        angle = rng.uniform(0, np.pi*2)
        start = len(vertices)
        vertices.append((x, y, radius*.7))
        for k in range(5):
            a = angle+k*np.pi*2/5
            r = radius*rng.uniform(.8, 1.25)
            vertices.append((x+np.cos(a)*r, y+np.sin(a)*r*.7, .001))
        faces.extend((start, start+1+k, start+1+(k+1)%5) for k in range(5))
    mesh = bpy.data.meshes.new('Desert gravel | small scattered chips')
    mesh.from_pydata(vertices, [], faces)
    mesh.update()
    obj = bpy.data.objects.new('Terrain | scattered ground gravel', mesh)
    collection.objects.link(obj)
    material = bpy.data.materials.new('Ground | dull sandstone chips')
    material.use_nodes = True
    shader = next(n for n in material.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    shader.inputs['Base Color'].default_value = (.21, .15, .095, 1)
    shader.inputs['Roughness'].default_value = .93
    mesh.materials.append(material)
    return obj
