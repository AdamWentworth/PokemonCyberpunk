"""Verify the derived animation library against the canonical SV package."""
import argparse
import copy
import hashlib
import json
import math
import struct
from pathlib import Path


def verify_fur_textures(models, original, derived):
    from PIL import Image
    receipt = derived['appearance_adaptation']
    assert receipt['target_srgb8'] == [187, 203, 108]
    assert receipt['colosseum_srgb8'] == [221, 255, 136]
    assert receipt['source_material'] == 'eifie_mat_11'
    assert receipt['hind_triangles'] == 469
    assert receipt['fur_detail'] == {'radius_pixels':8,'max_linear_contrast':.04}
    records = {r['material']: r for r in receipt['textures']}
    assert set(records) == {'body_a', 'body_b'}
    materials = copy.deepcopy(derived['materials'])
    means = []
    for old, new in zip(original['materials'], materials):
        if old['name'] not in records:
            assert old == new
            continue
        record = records[old['name']]
        source = old['runtime_translation']['base_color_texture']
        assert record['source'] == source
        assert hashlib.sha256((models / source).read_bytes()).hexdigest() == record['source_sha256']
        assert new['runtime_translation']['base_color_texture'] == record['output']
        assert hashlib.sha256((models / record['output']).read_bytes()).hexdigest() == record['output_sha256']
        a = Image.open(models / source).convert('RGBA')
        b = Image.open(models / record['output']).convert('RGBA')
        assert a.size == b.size == (1024, 1024)
        before, after = list(a.get_flattened_data()), list(b.get_flattened_data())
        is_fur = lambda p: p[1] > p[0]+8 and p[1] > p[2]+8
        linear = lambda v: v/255/12.92 if v/255 <= .04045 else ((v/255+.055)/1.055)**2.4
        def encoded(v):
            v = min(1,max(0,v))
            return round(255*(v*12.92 if v <= .0031308 else 1.055*v**(1/2.4)-.055))
        base = [linear(v) for v in receipt['target_srgb8']]
        limits = [(encoded(c*.96),encoded(c*1.04)) for c in base]
        fur_pixels = []
        for p, q in zip(before, after):
            assert q[3] == p[3], 'Alpha changed'
            if is_fur(p):
                assert all(lo<=value<=hi for value,(lo,hi) in zip(q[:3],limits)), 'Regional fur shading remains'
                ratios = [linear(value)/c for value,c in zip(q[:3],base)]
                assert max(ratios)-min(ratios)<.02, 'Regional fur hue remains'
                fur_pixels.append(q[:3])
            else:
                assert q == p, (old['name'],'non-fur pixel changed')
        assert len(set(fur_pixels))>5, 'Fine fur variation was erased'
        means.append([sum(p[c] for p in fur_pixels)/len(fur_pixels) for c in range(3)])
        assert sum(is_fur(p) for p in before) == record['recolored_pixels']
        new['runtime_translation']['base_color_texture'] = source
        texture = next(t for t in new['textures'] if t['role']=='BaseColorMap')
        assert texture['file'] == record['output']
        texture['file'] = source
    assert materials == original['materials'], 'Unrelated shiny surface definition changed'
    assert max(abs(a-b) for a,b in zip(*means))<1, 'Fur atlases have different overall colors'


def verify_fur_material(old, new):
    # Only base texture paths for body_b/body_a (submeshes 2/3) may differ.
    offset = 4 + struct.unpack_from('<I',old)[0]*16
    assert old[:offset] == new[:offset]
    count = struct.unpack_from('<I',old,offset)[0]
    assert count == struct.unpack_from('<I',new,offset)[0] == 5
    a = b = offset+4
    restored = bytearray(new[:b])
    for index in range(count):
        an = a+28+struct.unpack_from('<I',old,a+24)[0]
        bn = b+28+struct.unpack_from('<I',new,b+24)[0]
        assert old[a:a+24] == new[b:b+24]
        if index in (2,3):
            assert old[a:an] != new[b:bn]
            assert new[b+28:bn].startswith(b'dependencies/ktx2/')
        else:
            assert old[a:an] == new[b:bn]
        restored += old[a:an]
        a,b = an,bn
    restored += new[b:]
    assert restored == old, 'Cook changed a surface outside the two fur base textures'


def verify_ring_material(old, new):
    # PHMAT v3: base-color vector, then five texture-reference vectors.
    # Only body_b's formerly empty emission reference may change.
    def ring_reference(data):
        offset = 4 + struct.unpack_from('<I', data)[0] * 16
        for texture_set in range(5):
            count = struct.unpack_from('<I', data, offset)[0]
            offset += 4
            for index in range(count):
                start = offset
                size = struct.unpack_from('<I', data, offset + 24)[0]
                offset += 28 + size
                if texture_set == 4 and index == 0:
                    return start, offset, data[start:offset]
        raise AssertionError('Missing body_b emission reference')
    a, b, before = ring_reference(old)
    c, d, after = ring_reference(new)
    assert before[24:] == b'\0'*4, 'Canonical material unexpectedly has emission'
    assert struct.unpack_from('<ii', after) == (1024, 1024)
    assert after[28:].startswith(b'dependencies/ktx2/')
    restored = new[:c] + before + new[d:]
    assert restored[:len(old)] == old, 'Cook changed a surface outside the ring emission texture'
    # Optional final texture set: body_b's dark base while an emission clip is active.
    extension = restored[len(old):]
    assert struct.unpack_from('<I',extension)[0] == 5
    offset = 4
    for index in range(5):
        width,height = struct.unpack_from('<ii',extension,offset)
        length = struct.unpack_from('<I',extension,offset+24)[0]
        path = extension[offset+28:offset+28+length]
        assert (width,height)==((1024,1024) if index==0 else (0,0))
        assert path.startswith(b'dependencies/ktx2/') if index==0 else path==b''
        offset += 28+length
    assert offset == len(extension)


def verify(root, species='umbreon', shiny=False):
    species_id, bone_count, added = {'umbreon': (197,55,6), 'espeon': (196,70,4)}[species]
    stem = f'{species_id:04}_{species.title()}_SV'
    if shiny: stem += '_Shiny'
    total = 77 + added
    manifest_name = species + ('_shiny' if shiny else '')
    manifest = json.loads((root / f'config/assets/{manifest_name}_colosseum_package.json').read_text())
    assert manifest['schema'] == 'pokemon-cyberpunk-retarget-package-v1'
    for record in manifest['files']:
        path = (root / record['path']).resolve()
        assert path.is_relative_to(root.resolve())
        assert hashlib.sha256(path.read_bytes()).hexdigest() == record['sha256'], path
    models = root / 'assets/models'
    original = json.loads((models / (stem + '.phmodel')).read_text())
    derived = json.loads((models / (stem + '_Colosseum.phmodel')).read_text())
    base = (models / original['payload']['file']).read_bytes()
    data = (models / derived['payload']['file']).read_bytes()
    assert data[:len(base)] == base, 'Original geometry/skin/animation bytes changed'
    assert hashlib.sha256(data).hexdigest() == derived['payload']['sha256']
    assert len(data) == derived['payload']['byte_length']
    if species == 'espeon' and shiny:
        verify_fur_textures(models, original, derived)
        accepted = json.loads((models / '0196_Espeon_SV_Colosseum.phmodel').read_text())
        for field in ('payload', 'animations', 'animated_billboards'):
            assert derived[field] == accepted[field], 'Accepted Espeon motion/glint changed: '+field
    for field in ['model', 'skeleton', 'materials']:
        if species == 'espeon' and shiny and field == 'materials':
            continue  # Fully compared above, after restoring only the two fur paths.
        value = copy.deepcopy(derived[field])
        if species == 'umbreon' and field == 'materials':
            setting = value[0]['runtime_translation'].pop('emission_base_color')
            assert value[0]['name']=='body_b' and setting['mask_channel']==1
            assert all(abs(c-.029556834437808793)<1e-10 for c in setting['color'])
        assert value == original[field], field
    assert derived['animations'][:77] == original['animations']
    assert len(derived['animations']) == total
    base_set = json.loads((models / (stem + '.animset.json')).read_text())
    new_set = json.loads((models / (stem + '_Colosseum.animset.json')).read_text())
    assert new_set['clips'][:77] == base_set['clips']
    assert new_set['clip_count'] == total == len(new_set['clips'])
    assert [a['name'] for a in derived['animations'][77:]] == manifest['new_clips']
    assert len({a['name'] for a in derived['animations']}) == total
    base_package = json.loads((root / 'config/assets/pokemon_model_package.json').read_text())
    base_object = next(v['object'] for m in base_package['models'] if m['species_id'] == species_id
                       for v in m['variants'] if v['appearance'] == ('shiny' if shiny else 'regular'))
    for name in ['model.phmesh', 'model.phskel', 'model.phmat']:
        old = (root / base_object).parent.joinpath(name).read_bytes()
        new = (root / manifest['object']).parent.joinpath(name).read_bytes()
        def payload(blob):
            assert len(blob) >= 96 and blob[:4] in (b'PHME', b'PHSK', b'PHMT')
            offset, size = struct.unpack_from('<QQ', blob, 64)
            assert offset + size <= len(blob)
            return blob[offset:offset+size]
        if species == 'umbreon' and name == 'model.phmat':
            verify_ring_material(payload(old), payload(new))
        elif species == 'espeon' and shiny and name == 'model.phmat':
            verify_fur_material(payload(old), payload(new))
        else:
            assert payload(old) == payload(new), 'Cook changed canonical resource data: '+name
    bones = derived['skeleton']['bones']
    if species == 'espeon':
        assert len(derived['animated_billboards']) == 1
        billboard = derived['animated_billboards'][0]
        assert bones[billboard['node']-1]['name'] == 'head'
        assert len(billboard['up']) == 3 and all(math.isfinite(x) for x in billboard['up'])
        assert abs(sum(x*x for x in billboard['up'])-1) < 1e-5
        assert len(billboard['clip_scales']) == total
        assert not any(billboard['clip_scales'][:77])
        assert len(billboard['clip_offsets']) == total and not any(billboard['clip_offsets'][:77])
        assert len(billboard['quad_offset']) == 3 and all(math.isfinite(v) for v in billboard['quad_offset'])
        assert billboard['quad_offset'][0] < 0 and billboard['quad_offset'][1] > 0
        assert billboard['texture']['width'] == billboard['texture']['height'] == 32
        assert len(billboard['texture']['rgba']) == 32*32*4
        for index,clip in enumerate(derived['animations'][77:],77):
            assert not clip['material_parameters'], 'Glint must not whiten the gem material'
            keys = billboard['clip_scales'][index]
            offsets = billboard['clip_offsets'][index]
            assert len(offsets) == clip['frame_count']
            assert all(len(key) == 4 and all(math.isfinite(v) for v in key) and
                       abs(key[0]-at/clip['frame_rate']) < 1e-7 for at,key in enumerate(offsets))
            values = [key[1] for key in keys]
            assert values[0] < .0003 and values[-1] < .0003
            role = clip['name'].split('_',2)[2]
            if role in ('Idle','Attack'):
                # Peak keys independently read from source Bone_81, not body motion.
                peak = 27 if role == 'Idle' else 77
                assert any(abs(offsets[peak*4][axis]-offsets[0][axis]) > .001 for axis in range(1,4)), \
                    'Glint must retain its source translation animation'
                second = 48 if role == 'Idle' else 89
                assert abs(keys[values.index(max(values))][0]-peak/30) < 1e-7
                assert .999 < max(values) < 1.001
                assert .47 < values[round(second/30*clip['frame_rate'])] < .49
            else:
                assert max(values) < .0003, 'Damage/faint must not inherit an idle glint'
    for clip in derived['animations'][77:]:
        assert clip['frame_count'] > 1 and clip['frame_rate'] == (120 if species == 'espeon' else 30)
        assert abs(clip['duration_seconds']-(clip['frame_count']-1)/clip['frame_rate']) < 1e-8
        assert len(clip['tracks']) == len(bones) == bone_count
        assert sorted(t['bone'] for t in clip['tracks']) == list(range(bone_count))
        for track in clip['tracks']:
            for channel, components in [('translation', 3), ('rotation', 4), ('scale', 3)]:
                view = track[channel]
                assert view['element_count'] == clip['frame_count']
                assert view['components'] == components and view['component_type'] == 'float32'
                count = clip['frame_count']*components
                assert view['byte_length'] == count*4
                assert len(base) <= view['offset_bytes'] <= len(data)-count*4
                values = list(struct.iter_unpack('<'+'f'*components,
                    data[view['offset_bytes']:view['offset_bytes']+count*4]))
                assert all(math.isfinite(v) for row in values for v in row)
                if channel == 'rotation':
                    assert all(abs(sum(v*v for v in q)-1) < 2e-5 for q in values)
                    assert all(sum(a*b for a,b in zip(q,r)) >= -1e-6
                               for q,r in zip(values, values[1:])), 'Quaternion sign discontinuity'
                elif channel == 'scale':
                    assert all(abs(v-1) < 2e-5 for row in values for v in row)
                elif bones[track['bone']]['name'] != 'waist':
                    assert all(abs(v-r) < 2e-5 for row in values
                               for v,r in zip(row, bones[track['bone']]['translation']))
    material_status = ('only masked emission and clip-selected dark base added to cooked materials' if species == 'umbreon'
                       else 'only two fur base textures adapted; eyes/gem and accepted motion/glint preserved' if shiny
                       else 'cooked materials identical')
    print(f'PASS {manifest_name}: 77 original clips and canonical geometry/skin preserved; '
          f'cooked geometry/skin identical; {material_status}; {added} finite, connected, '
          'normalized retarget clips; published hashes match.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--game-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--species', choices=['umbreon','espeon'], default='umbreon')
    args = parser.parse_args()
    verify(args.game_root, args.species)
    verify(args.game_root, args.species, shiny=True)
