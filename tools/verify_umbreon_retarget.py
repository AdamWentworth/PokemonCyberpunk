"""Verify the derived animation library against the canonical SV package."""
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path


def verify(root, species='umbreon'):
    species_id, bone_count, added = {'umbreon': (197,55,6), 'espeon': (196,70,4)}[species]
    stem = f'{species_id:04}_{species.title()}_SV'
    total = 77 + added
    manifest = json.loads((root / f'config/assets/{species}_colosseum_package.json').read_text())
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
    for field in ['model', 'skeleton', 'materials']:
        assert derived[field] == original[field], field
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
                       for v in m['variants'] if v['appearance'] == 'regular')
    for name in ['model.phmesh', 'model.phskel', 'model.phmat']:
        old = (root / base_object).parent.joinpath(name).read_bytes()
        new = (root / manifest['object']).parent.joinpath(name).read_bytes()
        def payload(blob):
            assert len(blob) >= 96 and blob[:4] in (b'PHME', b'PHSK', b'PHMT')
            offset, size = struct.unpack_from('<QQ', blob, 64)
            assert offset + size <= len(blob)
            return blob[offset:offset+size]
        assert payload(old) == payload(new), 'Cook changed canonical resource data: '+name
    bones = derived['skeleton']['bones']
    for clip in derived['animations'][77:]:
        assert clip['frame_count'] > 1 and clip['frame_rate'] == 30
        assert abs(clip['duration_seconds']-(clip['frame_count']-1)/30) < 1e-8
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
    print(f'PASS {species}: 77 original clips and canonical geometry/skin/materials unchanged; '
          f'cooked geometry/skin/material payloads identical; {added} finite, connected, '
          'normalized retarget clips; published hashes match.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--game-root', type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument('--species', choices=['umbreon','espeon'], default='umbreon')
    args = parser.parse_args()
    verify(args.game_root, args.species)
