"""Stage verified retail mesh bindings and independent binary32 reference inputs."""
import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import shutil
import struct
from prepare_cp2077_rain_v2 import fnv


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def group_q(group):
    a = f32(group * f32(.1031)) % 1
    b = f32(a * f32(a + f32(33.33)))
    return f32(2 * f32(b * b)) % 1


def prepare(base, research, output):
    if output.resolve() in {(base.parent / version).resolve() for version in ('v1', 'v2', 'v3')} or base.resolve() == output.resolve():
        raise ValueError('V4 must not overwrite a reference package')
    contracts = json.loads((research / 'evidence/retail-rain-analysis/mesh-runtime-contract.json').read_text())
    links = json.loads((research / 'evidence/retail-rain-analysis/mesh-custom-data-linkage.json').read_text())
    manifest = {'schema': 'cyberpunk.cp2077-rain/v4', 'layers': [], 'fixtures': [],
                'parity': 'unmeasured; lighting, runtime wind, shelter, instances and splashes remain adapters'}
    samplers = json.loads((research / 'evidence/cp2077-v4/retail-mask-samplers.json').read_text())
    assert len(samplers) == 10
    for draw in samplers:
        for sampler in draw['samplers']:
            assert sampler['description'].startswith('D3D12_FILTER_MIN_MAG_MIP_LINEAR, ')
            assert (', -2.06250f, 1,' if draw['capture'] == 'sequence' else ', -5.64386f, 1,') in sampler['description']
    manifest['mask_sampler'] = {'filter': 'MIN_MAG_MIP_LINEAR', 'reference_lod_bias': -2.0625,
                                'observed_lod_bias': [-5.64386, -2.0625],
                                'note': 'Sequence snapshot; dynamic bias producer unknown. Baseline value from decimal PIX C++ export.'}
    output.mkdir(parents=True, exist_ok=True)
    # Copy only the manifest-listed, hash-verified v3 inputs.
    v1, v2, v3 = [json.loads((base / n).read_text()) for n in ('manifest.json', 'v2.json', 'v3.json')]
    files = [(e['file'], e['sha256']) for e in v1['files'] + v2['masks']]
    files += [('wind_lod3.bin', v2['wind_sha256']), ('splash_mips.bin', v3['splash_sha256'])]
    for name, sha in files:
        if Path(name).name != name or '/' in name or '\\' in name:
            raise ValueError('Unsafe filename')
        data = (base / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != sha:
            raise ValueError('Corrupt source: ' + name)
        (output / name).write_bytes(data)
    for name in ('manifest.json', 'v2.json', 'v3.json'):
        shutil.copyfile(base / name, output / name)
    for layer, contract, link in zip(('near', 'far'), contracts, links, strict=True):
        mesh = json.loads((research / 'json' / contract['asset']).read_text())['Data']['RootChunk']
        blob = mesh['renderResourceBlob']['Data']
        header = blob['header']
        raw = base64.b64decode(blob['renderBuffer']['Bytes'])
        anchors = bytes(header['customData'])
        parameter = next(p['Data'] for p in mesh['parameters'] if p['Data']['$type'] == 'meshMeshParamGpuBuffer')
        assert anchors == base64.b64decode(parameter['data']['Bytes'])
        assert hashlib.sha256(raw).hexdigest() == contract['meshSha256']
        assert hashlib.sha256(anchors).hexdigest() == link['sha256']
        offsets = header['renderChunkInfos'][0]['chunkVertices']['byteOffsets']['Elements']
        n, count = contract['uniqueVertices'], contract['indicesPerInstance']
        scale = [header['quantizationScale'][a] for a in 'XYZ']
        assert [header['quantizationOffset'][a] for a in 'XYZ'] == [0, 0, 0]
        entry = {'layer': layer, 'vertices': n, 'indices': count, 'groups': contract['groups'],
                 'uv_offset': offsets[1], 'group_offset': offsets[4], 'index_offset': header['indexBufferOffset'],
                 'scale': scale, 'mesh_fnv64': fnv(raw), 'anchors_fnv64': fnv(anchors),
                 'mesh_sha256': contract['meshSha256'], 'anchors_sha256': link['sha256']}
        (output / (layer + '_mesh.bin')).write_bytes(raw)
        (output / (layer + '_anchors.bin')).write_bytes(anchors)
        # Independently decoded vertex oracle: source position, UV, anchor, group, q.
        reference = bytearray()
        groups = []
        for i in range(n):
            position = [f32(f32(max(-1, v / 32767)) * s) for v, s in zip(struct.unpack_from('<3h', raw, i * 8), scale)]
            uv = struct.unpack_from('<2e', raw, offsets[1] + i * 4)
            x, group = struct.unpack_from('<2H', raw, offsets[4] + i * 4)
            assert x == 0 and group < contract['groups']
            anchor = struct.unpack_from('<3f', anchors, group * 12)
            values = (*position, *uv, *anchor, group, group_q(group))
            assert all(math.isfinite(v) for v in values)
            reference += struct.pack('<10f', *values)
            groups.append(group)
        indices = struct.unpack_from('<' + 'H' * count, raw, header['indexBufferOffset'])
        for i in range(0, count, 3):
            assert all(v < n for v in indices[i:i+3])
            assert len({groups[v] for v in indices[i:i+3]}) == 1
        entry['reference_sha256'] = hashlib.sha256(reference).hexdigest()
        (output / (layer + '_reference.bin')).write_bytes(reference)
        manifest['layers'].append(entry)
    for event in (7939, 16243, 24492, 32763):
        directory = research / f'evidence/retail-rain-analysis/sequence/draw-state/event-{event}'
        b0, b1 = [(directory / name).read_bytes() for name in ('VS-b0.bin', 'VS-b1.bin')]
        manifest['fixtures'].append({'event': event, 'time': struct.unpack_from('<f', b0, 8)[0],
                                    'wind': struct.unpack_from('<4f', b0, 9 * 16),
                                    'camera': struct.unpack_from('<3f', b1, 36 * 16),
                                    'b0_sha256': hashlib.sha256(b0).hexdigest(), 'b1_sha256': hashlib.sha256(b1).hexdigest()})
    (output / 'v4.json').write_text(json.dumps(manifest, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'research', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    prepare(args.base, args.research, args.output)
