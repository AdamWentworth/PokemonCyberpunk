"""Inspect the exported terrain, preserved station controls, and texture budget."""
import argparse
import hashlib
import json
from pathlib import Path
import struct

import numpy as np
from PIL import Image


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('export', type=Path)
parser.add_argument('--baseline', type=Path, required=True)
parser.add_argument('--report', type=Path, required=True)
args = parser.parse_args()
root = args.export
manifest = json.loads((root/'manifest.json').read_text())
before = json.loads((args.baseline/'manifest.json').read_text())
assert manifest['source_sha256'] == before['source_sha256']
assert hashlib.sha256(Path(manifest['source']).read_bytes()).hexdigest() == manifest['source_sha256']
assert json.loads((root/'fixtures.json').read_text()) == json.loads((args.baseline/'fixtures.json').read_text())
rocks = manifest.get('rocks')
extra_boxes = []
if rocks:
    for rock in rocks['solid_bounds']:
        low, high = np.array(rock['low']), np.array(rock['high'])
        center, half = (low+high)/2, (high-low)/2
        extra_boxes.append(dict(name=rock['name'], center=[center[0], center[2], -center[1]],
                                half_extents=[half[0], half[2], half[1]]))
encounter = json.loads((root/'encounter.json').read_text())
old_encounter = json.loads((args.baseline/'encounter.json').read_text())
if extra_boxes:
    old_encounter['collision']['boxes'] += extra_boxes
assert encounter == old_encounter, 'Encounter changed beyond new rock collision'
profile = json.loads((root/'profile.json').read_text())
old_profile = json.loads((args.baseline/'profile.json').read_text())
for key in profile:
    if key not in ('geometry_sha256', 'geometry_identity'):
        assert profile[key] == old_profile[key], key
payload = (root/'station.glb').read_bytes()
size = struct.unpack_from('<I', payload, 12)[0]
doc = json.loads(payload[20:20+size])
binary = payload[28+size:]
assert not doc.get('extensionsRequired')


def values(index, document=doc, buffer=binary):
    accessor = document['accessors'][index]
    view = document['bufferViews'][accessor['bufferView']]
    dtype = {5126: '<f4', 5125: '<u4', 5123: '<u2', 5121: 'u1'}[accessor['componentType']]
    width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[accessor['type']]
    offset = view.get('byteOffset', 0)+accessor.get('byteOffset', 0)
    stride = view.get('byteStride', np.dtype(dtype).itemsize*width)
    data = np.ndarray((accessor['count'], width), dtype=dtype, buffer=buffer, offset=offset,
                      strides=(stride, np.dtype(dtype).itemsize))
    if accessor.get('normalized'):
        data = data.astype(np.float32)/np.iinfo(dtype).max
    return data


terrain = next(n for n in doc['nodes'] if n.get('name') == 'Terrain | flat isolated backdrop')
primitives = doc['meshes'][terrain['mesh']]['primitives']
assert len(primitives) == 1, 'Collision floor must remain a single primitive'
primitive = primitives[0]
attrs = primitive['attributes']
assert set(attrs) == {'POSITION', 'NORMAL', 'TANGENT', 'TEXCOORD_0', 'COLOR_0'}, attrs
assert all(np.isfinite(values(index)).all() for index in attrs.values())
p, normals, colors = (values(attrs[key]) for key in ('POSITION', 'NORMAL', 'COLOR_0'))
# glTF is Y-up. The entire active rectangle must remain at the original height.
playable = (p[:, 0] >= -36) & (p[:, 0] <= 26) & (p[:, 2] >= -40) & (p[:, 2] <= 26)
assert playable.any() and np.max(np.abs(p[playable, 1])) < 1e-6
assert normals[:, 1].min() > .98
assert colors.min() >= 0 and colors.max() <= 1 and np.all(colors[:, 3] == 1)
indices = values(primitive['indices']).ravel().reshape(-1, 3)
triangles = p[indices]
cross = np.cross(triangles[:, 1]-triangles[:, 0], triangles[:, 2]-triangles[:, 0])
assert np.all(cross[:, 1] > 0), 'Reversed or degenerate ground triangle'
assert np.allclose(p[:, [0, 2]].min(axis=0), [-500, -500])
assert np.allclose(p[:, [0, 2]].max(axis=0), [500, 500])
assert np.allclose(values(attrs['TEXCOORD_0']), (p[:, [0, 2]]+[40, 44])/64)
material = doc['materials'][primitive['material']]
assert material.get('alphaMode', 'OPAQUE') == 'OPAQUE'
pbr = material['pbrMetallicRoughness']
assert pbr.get('baseColorTexture') and material.get('normalTexture')
for texture in (pbr['baseColorTexture'], pbr['metallicRoughnessTexture'], material['normalTexture']):
    sampler = doc['samplers'][doc['textures'][texture['index']]['sampler']]
    assert sampler.get('wrapS', 10497) == sampler.get('wrapT', 10497) == 10497, sampler
# No flat edge ring: texture detail reaches every border of the repeating atlas.
for role in ('base', 'normal'):
    pixels = np.asarray(Image.open(root/f'textures/desert-{role}.png').convert('RGB'))
    for edge in (pixels[0], pixels[-1], pixels[:, 0], pixels[:, -1]):
        assert float(edge[:, 0].std()) > 3, (role, 'Texture border flattened')

if rocks:
    assert len(rocks['placements']) == 108 and rocks['cluster_count'] == 18
    assert len(rocks['solid_bounds']) == 36 and rocks['triangles'] <= 125000
    for name, digest in rocks['inputs'].items():
        assert hashlib.sha256((Path(rocks['source'])/name).read_bytes()).hexdigest() == digest
    for piece in rocks['placements']:
        low, high = np.array(piece['low']), np.array(piece['high'])
        assert np.isfinite(low).all() and np.all(high > low)
        nearest = np.maximum(low[:2], np.minimum(0, high[:2]))
        assert np.linalg.norm(nearest) >= 18.5, piece['name']
        assert high[2]-low[2] < 1.1, piece['name']
        for left, bottom, right, top in ((-24, 12, -8, 34), (-9, 18, 9, 32), (-4, 0, 9, 22)):
            assert not (low[0] < right and high[0] > left and low[1] < top and high[1] > bottom), piece['name']
    rock_triangles = 0
    for name in rocks['render_meshes']:
        node = next(n for n in doc['nodes'] if n.get('name') == name)
        parts = doc['meshes'][node['mesh']]['primitives']
        assert len(parts) == 1
        part = parts[0]
        assert set(part['attributes']) == {'POSITION', 'NORMAL', 'TANGENT', 'TEXCOORD_0'}
        assert all(np.isfinite(values(index)).all() for index in part['attributes'].values())
        rock_triangles += len(values(part['indices']))//3
        mat = doc['materials'][part['material']]
        assert mat.get('alphaMode', 'OPAQUE') == 'OPAQUE' and mat.get('normalTexture')
        assert mat['pbrMetallicRoughness'].get('baseColorTexture')
    assert rock_triangles == rocks['triangles']
    # The accepted horizon ground must not change when adding the rock set.
    previous = (args.baseline/'station.glb').read_bytes()
    previous_size = struct.unpack_from('<I', previous, 12)[0]
    previous_doc = json.loads(previous[20:20+previous_size])
    previous_binary = previous[28+previous_size:]
    previous_node = next(n for n in previous_doc['nodes'] if n.get('name') == terrain['name'])
    previous_primitive = previous_doc['meshes'][previous_node['mesh']]['primitives'][0]
    for attribute, index in attrs.items():
        assert np.array_equal(values(index), values(previous_primitive['attributes'][attribute], previous_doc, previous_binary))
    assert np.array_equal(values(primitive['indices']), values(previous_primitive['indices'], previous_doc, previous_binary))

texture_bytes = 0
for image in doc['images']:
    view = doc['bufferViews'][image['bufferView']]
    offset = view.get('byteOffset', 0)
    assert binary[offset:offset+8] == b'\x89PNG\r\n\x1a\n'
    width, height = struct.unpack_from('>II', binary, offset+16)
    texture_bytes += width*height*4
assert texture_bytes < 128*1024*1024, texture_bytes
report = dict(status='pass', source_unchanged=True, gameplay_floor_at_zero=True,
              controls_existing_collision_and_weather_anchors_unchanged=True,
              rock_collision_boxes_added=len(extra_boxes),
              rock_clusters=rocks['cluster_count'] if rocks else 0,
              rock_triangles=rocks['triangles'] if rocks else 0,
              ground_triangles=len(indices), ground_vertices=len(p),
              full_pbr_coverage_meters=1000, texture_wrap='repeat',
              total_decoded_texture_bytes=texture_bytes, texture_budget_bytes=128*1024*1024,
              geometry_sha256=hashlib.sha256(payload).hexdigest())
args.report.parent.mkdir(parents=True, exist_ok=True)
args.report.write_text(json.dumps(report, indent=2)+'\n')
print(json.dumps(report, indent=2))
