"""Stage private, already exported v2 data and the authored splash mip chain."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
from prepare_cp2077_rain_v2 import fnv


def prepare(base, splash, output):
    if base.resolve() == output.resolve():
        raise ValueError('V3 must not overwrite the v2 reference package')
    v1 = json.loads((base / 'manifest.json').read_text())
    v2 = json.loads((base / 'v2.json').read_text())
    if v1['schema'] != 'cyberpunk.cp2077-rain/v1' or v2['schema'] != 'cyberpunk.cp2077-rain/v2':
        raise ValueError('Expected a v2 package')
    files = [(x['file'], x['sha256']) for x in v1['files'] + v2['masks']]
    files.append(('wind_lod3.bin', v2['wind_sha256']))
    output.mkdir(parents=True, exist_ok=True)
    for name, digest in files:
        if Path(name).name != name or '/' in name or '\\' in name:
            raise ValueError('Unsafe package filename')
        data = (base / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError('Corrupt source: ' + name)
        (output / name).write_bytes(data)
    for name in ('manifest.json', 'v2.json'):
        shutil.copyfile(base / name, output / name)
    data = splash.read_bytes()
    if data[:4] != b'DDS ' or data[84:88] != b'DX10':
        raise ValueError('Expected authored DX10 DDS splash')
    if (struct.unpack_from('<II', data, 12), struct.unpack_from('<I', data, 28)[0],
            struct.unpack_from('<5I', data, 128)) != ((256, 256), 9, (28, 3, 0, 1, 0)):
        raise ValueError('Expected linear RGBA8, 256x256, nine authored mip levels')
    if len(data) != 148 + sum(max(1, 256 >> i)**2 * 4 for i in range(9)):
        raise ValueError('Invalid splash mip chain')
    payload = data[148:]
    (output / 'splash_mips.bin').write_bytes(payload)
    (output / 'v3.json').write_text(json.dumps({
        'schema': 'cyberpunk.cp2077-rain/v3', 'splash_fnv64': fnv(payload),
        'splash_sha256': hashlib.sha256(payload).hexdigest(),
        'splash_source_sha256': hashlib.sha256(data).hexdigest(),
        'splash_width': 256, 'splash_height': 256, 'splash_levels': 9,
        'splash_pixel_candidate': '076d412e7f77cf9b',
        'parity': 'unmeasured; emitter placement, RNG, lighting, exposure and bindings remain adapters'
    }, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('base', 'splash', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    prepare(args.base, args.splash, args.output)
