"""Bind hair guides to the two prepared detail levels of a Wes model."""
import argparse
from hashlib import file_digest
import json
from pathlib import Path
import re
import struct

parser = argparse.ArgumentParser(description=__doc__, epilog="Cooking requires NumPy.")
parser.add_argument('model', type=Path, help='prepared compact GLB with head-skinned feathers')
parser.add_argument('lod', type=Path, help='LOD map for the prepared compact GLB')
parser.add_argument('cloth', type=Path, help='cloth profile matching the prepared GLB')
parser.add_argument('guides', type=Path, help='authored head-space guide and collider profile')
parser.add_argument('output', type=Path, help='folder for the cooked model and sidecars')
parser.add_argument('--fit', type=Path,
                    default=Path(__file__).resolve().parents[1] / 'config/characters/wes_hair_fit.json',
                    help='model-specific scalp, temple mesh and output naming settings')
args = parser.parse_args()
try:
    import numpy as np
except ImportError as error:
    parser.error(f"Cooking requires NumPy in this Python environment ({error}).")

base, lod, work = (args.model, args.lod, args.output)
profile = json.loads(args.guides.read_text(encoding='utf-8-sig'))
model_fit = json.loads(args.fit.read_text(encoding='utf-8-sig'))
stems = model_fit['output_stem']
if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_-]*', stems):
    parser.error('The output stem must be a single name using letters, digits, hyphens and underscores.')
sources = {p.resolve() for p in (base, lod, args.cloth, args.guides, args.fit)}
if any((work / name).resolve() in sources for name in (
        f'{stems}.glb', f'{stems}.lod.json', f'{stems}.hair.json', f'{stems}.cloth.json', 'cook-receipt.json')):
    parser.error('Use a separate output path to preserve all inputs.')
coat = json.loads(args.cloth.read_text(encoding='utf-8-sig'))
with base.open('rb') as f:
    size = struct.unpack('<4sIII4s', f.read(20))[3]
    doc = json.loads(f.read(size))
    f.read(8)
    body = bytearray(f.read())

def array(accessor):
    a = doc['accessors'][accessor]
    v = doc['bufferViews'][a['bufferView']]
    dt = np.dtype({5121: 'u1', 5123: '<u2', 5125: '<u4', 5126: '<f4'}[a['componentType']])
    n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]
    return np.ndarray((a['count'], n), dtype=dt, buffer=body, offset=a.get('byteOffset', 0) + v.get('byteOffset', 0), strides=(v.get('byteStride', n * dt.itemsize), dt.itemsize))

def components(edges, count):
    p = np.arange(count, dtype='i4')
    x = edges[:, 0]
    y = edges[:, 1]
    while True:
        a = p[x]
        b = p[y]
        diff = a != b
        if not diff.any():
            break
        np.minimum.at(p, np.maximum(a[diff], b[diff]), np.minimum(a[diff], b[diff]))
        while not np.array_equal(p, p[p]):
            p = p[p]
    return np.unique(p, return_inverse=True, return_counts=True)

def sha(file):
    with file.open('rb') as src:
        return file_digest(src, 'sha256').hexdigest()

def named_points(p):
    a = p['attributes']
    keys = np.concatenate((array(a['POSITION']), array(a['TEXCOORD_0'])), axis=1)
    # Canonicalize signed zero before matching the two LODs by position and UV.
    keys[keys == 0] = 0
    return keys

def analyze(p):
    points = named_points(p)
    tri = array(p['indices']).reshape((-1, 3)).astype('i4')
    keys, mapped = np.unique(points, return_inverse=True, axis=0)
    tri = mapped[tri]
    e = np.concatenate((tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]))
    _, labels, counts = components(e, len(keys))
    return (keys, labels, mapped)

def write_chunk(out):
    doc['buffers'][0]['byteLength'] = len(body)
    chunk = json.dumps(doc, separators=(',', ':')).encode()
    chunk += b' ' * (-len(chunk) % 4)
    with out.open('wb') as f:
        f.write(struct.pack('<4sIII4s', b'glTF', 2, 28 + len(chunk) + len(body), len(chunk), b'JSON'))
        f.write(chunk)
        f.write(struct.pack('<I4s', len(body), b'BIN\x00'))
        f.write(body)
materials = json.dumps(doc['materials'])
animations = json.dumps(doc['animations'])
if coat.get('schema') != 'phlosion-field-cloth-v1' or coat.get('model_sha256') != sha(base):
    parser.error('The input cloth profile must match the prepared GLB before binding hair.')
lods = json.loads(lod.read_text(encoding='utf-8-sig'))
groups = lods['groups']
if lods.get('schema') != 'phlosion-gltf-lod-v1' or not groups or any(
        len(group['nodes']) != 2 or len(group['distances']) != 1 for group in groups):
    parser.error('Expected pairs of close and gameplay nodes in the prepared hair LOD map.')
anchor = groups[0].get('anchor')
if not anchor or any(group.get('anchor') != anchor for group in groups):
    parser.error('All hair groups must share one named head anchor.')
draws = [name for group in groups for name in group['nodes']]
required = {anchor, model_fit['temple_surface'], *draws}
if len(required) != len(draws) + 2:
    parser.error('Head, temple mesh and hair draw names must be distinct.')
garment = {sphere['draw'] for sphere in profile.get('garment_contact', {}).get('spheres', [])}
cloth_nodes = {b[k] for b in coat['bindings'] for k in ('node', 'joint')}
if set(draws) & (garment | cloth_nodes):
    parser.error('Hair draws cannot also be garment or cloth bindings.')
required.update(garment, cloth_nodes)
old_nodes = {}
for index, node in enumerate(doc['nodes']):
    name = node.get('name')
    if name in required:
        if name in old_nodes:
            parser.error(f'Ambiguous binding: {name}')
        old_nodes[name] = index
if required - old_nodes.keys():
    parser.error(f'Missing bindings: {sorted(required - old_nodes.keys())}')
parents = {child: i for i, node in enumerate(doc['nodes']) for child in node.get('children', [])}
head_id = old_nodes[anchor]
head = doc['nodes'][head_id]
bind = None
for name in draws:
    node = doc['nodes'][old_nodes[name]]
    if 'skin' not in node or 'mesh' not in node or old_nodes[name] not in parents:
        parser.error(f'{name} needs a skinned mesh and a parent node.')
    skin_data = doc['skins'][node['skin']]
    if len(doc['meshes'][node['mesh']]['primitives']) != 1 or skin_data['joints'] != [head_id]:
        parser.error(f'{name} needs one primitive bound to the head alone.')
    inverse_bind = array(skin_data['inverseBindMatrices']).tobytes()
    if len(inverse_bind) != 64 or (bind is not None and bind != inverse_bind):
        parser.error(f'Inconsistent head bind transform on {name}.')
    bind = inverse_bind
max_active_joints = 124
joints = [head_id]
for i in range(max_active_joints):
    joints.append(len(doc['nodes']))
    doc['nodes'].append({'name': f'Wes feather palette slot {i + 1:03d}'})
head.setdefault('children', []).extend(joints[1:])
bcount = len(joints)
body.extend(bytes(-len(body) % 4))
ibv = len(doc['bufferViews'])
doc['bufferViews'].append({'buffer': 0, 'byteOffset': len(body), 'byteLength': 64 * bcount})
body.extend(bind * bcount)
iba = len(doc['accessors'])
doc['accessors'].append({'bufferView': ibv, 'componentType': 5126, 'count': bcount, 'type': 'MAT4'})
skin = len(doc['skins'])
doc['skins'].append({'name': 'Wes feather palettes', 'joints': joints, 'inverseBindMatrices': iba})
scalp = np.asarray(model_fit['scalp_center_m'], dtype=np.float32)
radii = np.asarray(model_fit['scalp_radii_m'], dtype=np.float32)
if (scalp.shape != (3,) or radii.shape != (3,) or not np.isfinite(scalp).all() or
        not np.isfinite(radii).all() or np.any(radii <= 0)):
    parser.error('Expected a finite scalp center and three positive scalp radii in metres.')
guides = profile['guides']
guide_points = np.array([guide['points'] for guide in guides])
guide_axes = guide_points[:, 2] - guide_points[:, 0]
guide_axes /= np.linalg.norm(guide_axes, axis=1)[:, None]
guide_radii = np.array([guide['bind_radius_m'] for guide in guides])
bound_counts = [0] * len(guides)

def guide_for(root, direction, length):
    if length < 0.043:
        return -1
    radius = np.linalg.norm(root - guide_points[:, 0], axis=1) / guide_radii
    alignment = guide_axes @ direction
    valid = (radius < 1.0) & (alignment > 0.52)
    if not valid.any():
        return -1
    return int(np.argmin(np.where(valid, radius + 0.6 * (1.0 - alignment), np.inf)))

def temple_surface():
    """Rasterize the bind head along each lateral axis in millimeter cells."""
    part, = doc['meshes'][doc['nodes'][old_nodes[model_fit['temple_surface']]]['mesh']]['primitives']
    xyz = array(part['attributes']['POSITION'])
    triangles = xyz[array(part['indices']).reshape(-1, 3)]
    origin = np.asarray(model_fit['temple_yz_min_m'], dtype=float)
    shape = np.asarray(model_fit['temple_yz_cells'])
    if (origin.shape != (2,) or not np.isfinite(origin).all() or shape.shape != (2,) or
            shape.dtype.kind not in 'iu' or np.any(shape < 1) or np.any(shape > 1024)):
        parser.error('Invalid temple grid. Expect a YZ origin and 1 to 1024 millimetre cells per axis.')
    depth = np.full((2, *shape), -np.inf, dtype='f4')
    normals = np.zeros((*depth.shape, 3), dtype='f4')
    for tri in triangles:
        yz = (tri[:, 1:] - origin) * 1000
        lo = np.maximum(0, np.ceil(yz.min(axis=0)).astype(int))
        hi = np.minimum(shape - 1, np.floor(yz.max(axis=0)).astype(int))
        if (hi < lo).any():
            continue
        e1, e2 = yz[1] - yz[0], yz[2] - yz[0]
        area = e1[0]*e2[1] - e1[1]*e2[0]
        if abs(area) < .04:
            continue
        y, z = np.meshgrid(np.arange(lo[0], hi[0]+1), np.arange(lo[1], hi[1]+1), indexing='ij')
        dy, dz = y-yz[0,0], z-yz[0,1]
        w1 = (dy*e2[1]-dz*e2[0])/area
        w2 = (e1[0]*dz-e1[1]*dy)/area
        inside = (w1 >= -1.e-5)&(w2 >= -1.e-5)&(w1+w2 <= 1+1.e-5)
        x = tri[0,0] + w1*(tri[1,0]-tri[0,0])+w2*(tri[2,0]-tri[0,0])
        normal = np.cross(tri[1]-tri[0],tri[2]-tri[0])
        # Steep ear edges are safer with a conservative lateral normal.
        normal /= abs(normal[0])
        if normal[0]<0:
            normal *= -1
        normal[1:] = np.clip(normal[1:], -1.4, 1.4)
        normal /= np.linalg.norm(normal)
        for index,sign in enumerate((-1,1)):
            new = inside & (sign*x > depth[index,y,z])
            depth[index,y[new],z[new]] = sign*x[new]
            normals[index,y[new],z[new]] = sign*normal
    if not all((side > 0).any() for side in depth):
        parser.error('The temple grid must intersect the head mesh on both sides.')
    return origin, depth, normals

shell_origin, shell_depth, shell_normals = temple_surface() if any(
    guide.get('contact_probes') for guide in guides) else (None, None, None)


def contact_probes(points, motion_weights, max_inward):
    grid = np.rint((points[:,1:] - shell_origin) * 1000).astype(int)
    in_grid = (grid >= 0).all(axis=1) & (grid < np.array(shell_depth.shape[1:])).all(axis=1)
    active = np.flatnonzero(in_grid & (motion_weights.sum(axis=1) > .17))
    side = (points[active,0] > 0).astype(int)
    y, z = grid[active].T
    depth = shell_depth[side,y,z]
    normals = shell_normals[side,y,z]
    finite = np.isfinite(depth)
    signed = (np.abs(points[active[finite],0]) - depth[finite])*np.abs(normals[finite,0])
    near = (signed >= -.003)&(signed < .050)
    active, normals, signed = active[finite][near], normals[finite][near], signed[near]
    selected = []
    locations = []
    # Limit only free points near the skin. Sample the closest points in
    # distinct locations on each card to catch both the side and the tip.
    for i in np.argsort(signed,kind='stable'):
        point = points[active[i]]
        if any(np.linalg.norm(point-old) < .006 for old in locations):
            continue
        locations.append(point)
        margin = min(max_inward, max(0., float(signed[i]) - .006) * .78)
        selected.append([round(float(v),6) for v in
                         (*point,*normals[i],margin,*motion_weights[active[i]])])
        if len(selected)==8:
            break
    return selected

contact_fits = []
for owner, guide in enumerate(guides):
    for fit in guide.get('contact_fit', []):
        root = np.asarray(fit['root'], dtype=float)
        radius = float(fit.get('radius_m', .00035))
        travel = float(fit['max_inward_m'])
        if (root.shape != (3,) or not np.isfinite(root).all() or
                not .0001 <= radius <= .02 or not 0 <= travel <= .08):
            raise ValueError(f"Invalid hair contact fit on {guide['name']}")
        contact_fits.append((owner, root, radius, travel, 'radius_m' in fit))
fit_bindings = np.zeros(len(contact_fits), dtype=int)
packets = []
lower_config = []
receipt = []
for g in lods['groups']:
    primary, fallback = g['nodes']
    h = doc['meshes'][doc['nodes'][old_nodes[primary]]['mesh']]['primitives'][0]
    keys, part, mapped = analyze(h)
    pxyz = keys[:, :3]
    distance = np.linalg.norm((pxyz - scalp) / radii, axis=1)
    order = np.argsort(part, kind='stable')
    parts = np.split(order, 1 + np.flatnonzero(np.diff(part[order])))
    bank = np.zeros(len(keys), dtype='i4')
    slots = np.zeros((len(keys), 2), dtype='u2')
    weights = np.zeros((len(keys), 2), dtype='f4')
    selected = []
    for ids in parts:
        xyz = pxyz[ids]
        radii_i = distance[ids]
        near = np.argsort(radii_i)
        n = max(1, len(ids) // 12)
        root = xyz[near[:n]].mean(axis=0)
        tip = xyz[near[-n:]].mean(axis=0)
        direction = tip - root
        length = float(np.linalg.norm(direction))
        if len(ids) < 6 or float(radii_i.max()) < 1.115 or length < 0.024:
            continue
        direction /= length
        selected.append((ids, root, direction, length, float(radii_i.max())))
    if selected:
        # Keep batches spatially coherent for culling.
        selected.sort(key=lambda r: tuple(np.round(r[1] / 0.018).astype(int)))
    # Guided ribbons consume two joints. Both detail levels share the same packing.
    groups = [[]]
    used_slots = 0
    for i, (ids, root, direction, length, max_r) in enumerate(selected):
        guide = guide_for(root, direction, length)
        slots_needed = 2 if guide >= 0 else 1
        if used_slots + slots_needed > max_active_joints:
            groups.append([])
            used_slots = 0
        groups[-1].append((i, ids, root, direction, length, max_r, guide))
        used_slots += slots_needed
    batches = len(groups)
    controls = [[] for _ in groups]
    contacts = [[] for _ in groups]
    for batch, group in enumerate(groups):
        # Put additional midpoints after the existing per-ribbon slots.
        mid_slot = len(group) + 1
        for slot, (i, ids, root, direction, length, max_r, guide) in enumerate(group, start=1):
            bank[ids] = batch
            slots[ids, 0] = slot
            u = np.clip((pxyz[ids] - root) @ direction / length, 0, 1)
            clearance = np.clip((distance[ids] - 1.08) / 0.43, 0, 1)
            scalp_free = clearance ** 2 * (3 - 2 * clearance)
            if guide >= 0:
                slots[ids, 1] = mid_slot
                mid_slot += 1
                bound_counts[guide] += 1
                carry = np.clip((u - 0.08) / 0.42, 0, 1)
                tip = np.clip((u - 0.36) / 0.64, 0, 1)
                tip = tip ** 2 * (3 - 2 * tip)
                moving = carry ** 2 * (3 - 2 * carry) * scalp_free
                weights[ids, 0] = moving * tip
                weights[ids, 1] = moving * (1 - tip)
            else:
                u = np.clip((u - 0.11) / 0.87, 0, 1)
                weights[ids, 0] = u ** 2 * (3 - 2 * u) * scalp_free
            seed = (i + 1) * 2654435761 % 2 ** 32
            exposure = np.clip((max_r - 1.1) / 0.55, 0, 1)
            stiffness = np.clip(0.23 + length * 1.24 + min(max_r - 1.1, 1) * 0.09, 0.22, 0.49) * (0.42 + 0.58 * exposure)
            row = [*[round(float(v), 7) for v in root], *[round(float(v), 7) for v in direction], round(float(stiffness), 4), round(1.05 + 1.45 * (1 - min(length, 0.15) / 0.15), 4), round(1.25 + 1.9 * seed / 2 ** 32, 4), round(6.2831853 * seed / 2 ** 32, 4)]
            if guide >= 0:
                row += [guide, round(length, 7)]
                if guides[guide].get('contact_probes'):
                    max_inward = .08
                    matched = [key for key, (owner, fit_root, radius, _, _) in enumerate(contact_fits)
                               if owner == guide and np.linalg.norm(root - fit_root) < radius]
                    if matched:
                        max_inward = min(contact_fits[key][3] for key in matched)
                    probes = contact_probes(pxyz[ids], weights[ids], max_inward)
                    if probes:
                        contacts[batch].append({'ribbon':slot-1,'samples':probes})
                        for key in matched:
                            fit_bindings[key] += 1
            controls[batch].append(row)
    assert len(packets) + batches <= 128
    draw_names = [[] for _ in range(batches)]
    near_uv_key = keys.view(np.dtype([('x', 'f4'), ('y', 'f4'), ('z', 'f4'), ('u', 'f4'), ('v', 'f4')])).ravel()
    geo_counts = []
    for tier, name in enumerate((primary, fallback)):
        source_node = doc['nodes'][old_nodes[name]]
        old_mesh = doc['meshes'][source_node['mesh']]
        raw_p = old_mesh['primitives'][0]
        attrs = raw_p['attributes']
        indices = array(raw_p['indices'])
        count_tri = indices.size // 3
        tri = indices.copy().reshape((-1, 3)).astype('i4')
        if tier:
            ordered = named_points(raw_p).view(near_uv_key.dtype).ravel()
            key_ids = np.searchsorted(near_uv_key, ordered)
            assert np.all(key_ids < len(keys)) and np.all(near_uv_key[key_ids] == ordered), name
        else:
            key_ids = mapped
        by_vertex = bank[key_ids]
        by_tri = by_vertex[tri[:, 0]]
        assert np.all(by_vertex[tri] == by_tri[:, None]), name
        by_vertex_order = np.argsort(by_vertex, kind='stable')
        by_tri_order = np.argsort(by_tri, kind='stable')
        sizes = np.bincount(by_vertex, minlength=batches)
        tri_sizes = np.bincount(by_tri, minlength=batches)
        assert np.min(sizes) > 0 and np.min(tri_sizes) > 0, name
        start = np.concatenate(([0], np.cumsum(sizes)))
        tri_start = np.concatenate(([0], np.cumsum(tri_sizes))) * 3
        inverse = np.empty(len(by_vertex_order), dtype='i4')
        inverse[by_vertex_order] = np.arange(len(inverse), dtype='i4')
        reordered = (inverse[tri[by_tri_order]] - start[by_tri[by_tri_order], None]).reshape(-1, 1)
        assert reordered.min() >= 0 and reordered.max() <= np.iinfo(indices.dtype).max
        indices[:] = reordered
        for attr, i in attrs.items():
            values = array(i)
            if attr == 'JOINTS_0':
                values[:] = 0
                values[:, 1:3] = slots[key_ids[by_vertex_order]]
            elif attr == 'WEIGHTS_0':
                values[:] = 0
                values[:, 1:3] = weights[key_ids[by_vertex_order]]
                values[:, 0] = 1 - values[:, 1] - values[:, 2]
            else:
                values[:] = values[by_vertex_order]

        def split(original, offset, number, attribute=False):
            source = doc['accessors'][original]
            value = array(original)
            if attribute:
                extra = offset * value.strides[0]
            else:
                extra = offset * value.dtype.itemsize
            new = {k: v for k, v in source.items() if k not in ('min', 'max', 'byteOffset', 'count')}
            new.update(count=int(number), byteOffset=source.get('byteOffset', 0) + int(extra))
            if 'min' in source and 'max' in source:
                piece = value[offset:offset + number]
                new.update(min=piece.min(axis=0).tolist(), max=piece.max(axis=0).tolist())
            ind = len(doc['accessors'])
            doc['accessors'].append(new)
            return ind
        for b in range(batches):
            new_p = {**raw_p, 'attributes': {k: split(i, start[b], sizes[b], True) for k, i in attrs.items()}, 'indices': split(raw_p['indices'], tri_start[b], tri_start[b + 1] - tri_start[b])}
            name_b = f'{name} - feathers {b + 1:02d}'
            draw_names[b].append(name_b)
            mesh = len(doc['meshes'])
            doc['meshes'].append({'name': name_b, 'primitives': [new_p]})
            if b == 0:
                target = source_node
            else:
                target = dict(source_node)
                doc['nodes'][parents[old_nodes[name]]]['children'].append(len(doc['nodes']))
                doc['nodes'].append(target)
            target.update(mesh=mesh, skin=skin, name=name_b)
        geo_counts.append({'vertices': len(key_ids), 'triangles': int(count_tri)})
    for b, names in enumerate(draw_names):

        packets.append({'draws': names, 'feathers': controls[b], 'contact_probes': contacts[b]})
        lower_config.append({**g, 'nodes': names})
    receipt.append({'source': primary, 'ribbon_islands': len(parts), 'animated': len(selected), 'batches': batches, 'geometry': geo_counts})
    print(primary, len(selected), 'independent ribbons', batches, 'batches', flush=True)
for fit, count in zip(contact_fits, fit_bindings, strict=True):
    if count == 0 or (not fit[4] and count != 1):
        raise ValueError(f"Hair contact fit at {fit[1]} matched {count} protected ribbons")
if len(fit_bindings):
    print('Protected ribbons per authored fit:', fit_bindings.tolist(), flush=True)
assert animations == json.dumps(doc['animations']) and materials == json.dumps(doc['materials'])
assert all(bound_counts), bound_counts
work.mkdir(parents=True, exist_ok=True)
out = work / f'{stems}.glb'
write_chunk(out)
digest = sha(out)
coat['model_sha256'] = digest
(work / f'{stems}.cloth.json').write_text(json.dumps(coat, separators=(',', ':')) + '\n')
(work / f'{stems}.hair.json').write_text(json.dumps({**profile, 'schema': 'phlosion-field-hair-wind-v3', 'model_sha256': digest, 'banks': packets}, separators=(',', ':')) + '\n')
(work / f'{stems}.lod.json').write_text(json.dumps({**lods, 'groups': lower_config}, indent=2) + '\n')
evidence = {'fit_sha256': sha(args.fit), 'anchor': anchor, 'source_sha256': sha(base), 'model_sha256': digest, 'banks': len(packets), 'source_groups': receipt, 'moved_feathers': sum((len(bank['feathers']) for bank in packets)), 'guided_feathers': dict(zip((guide['name'] for guide in guides), bound_counts, strict=True))}
(work / 'cook-receipt.json').write_text(json.dumps(evidence, indent=2) + '\n')
print(evidence['moved_feathers'], 'independent feather ribbons,', sum(bound_counts), 'guided', flush=True)
