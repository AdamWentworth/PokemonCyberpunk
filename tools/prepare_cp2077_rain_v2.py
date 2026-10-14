"""Stage already exported private data; never execute anything from the game install."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct


def fnv(data):
    result = 14695981039346656037
    for byte in data:
        result = ((result ^ byte) * 1099511628211) & 0xffffffffffffffff
    return f'{result:016x}'


def prepare(base, wind, output):
    if base.resolve() == output.resolve():
        raise ValueError('Keep the v2 output separate from the v1 comparison package')
    manifest = json.loads((base / 'manifest.json').read_text())
    if manifest['schema'] != 'cyberpunk.cp2077-rain/v1':
        raise ValueError('Expected verified v1 source package')
    output.mkdir(parents=True, exist_ok=True)
    for item in manifest['files']:
        name = item['file']
        if Path(name).name != name or '/' in name or '\\' in name:
            raise ValueError('Unsafe source filename')
        data = (base / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != item['sha256']:
            raise ValueError(f'Corrupt base input: {name}')
        (output / name).write_bytes(data)
    shutil.copyfile(base / 'manifest.json', output / 'manifest.json')
    data = wind.read_bytes()
    if data[:4] != b'DDS ' or data[84:88] != b'DX10':
        raise ValueError('Expected authored DX10 DDS wind export')
    height, width = struct.unpack_from('<II', data, 12)
    levels = struct.unpack_from('<I', data, 28)[0]
    fmt, dimension, flags, layers, misc = struct.unpack_from('<5I', data, 128)
    if (width, height, levels, fmt, dimension, flags, layers) != (512, 512, 10, 29, 3, 0, 1):
        raise ValueError('Unexpected wind texture layout; do not regenerate mips')
    offset = 148 + sum(max(1, width >> i) * max(1, height >> i) * 4 for i in range(3))
    size = (width >> 3) * (height >> 3) * 4
    rgba = data[offset:offset + size]
    if len(rgba) != size:
        raise ValueError('Truncated authored mip 3')
    # DDS DXGI_FORMAT_R8G8B8A8_UNORM_SRGB. Decode RGB before bilinear sampling.
    linear = []
    for i, byte in enumerate(rgba):
        v = byte / 255
        linear.append(v if i % 4 == 3 else v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4)
    payload = struct.pack('<' + 'f' * len(linear), *linear)
    (output / 'wind_lod3.bin').write_bytes(payload)
    masks = []
    for name in ('rain_system_drop', 'rain_system_cylinder'):
        source = wind.parent / (name + '.dds')
        dds = source.read_bytes()
        if dds[:4] != b'DDS ' or dds[84:88] != b'DX10' or struct.unpack_from('<I', dds, 128)[0] != 28:
            raise ValueError('Expected authored linear RGBA8 mask DDS')
        h, w = struct.unpack_from('<II', dds, 12)
        count = struct.unpack_from('<I', dds, 28)[0]
        size = sum(max(1, w >> i) * max(1, h >> i) * 4 for i in range(count))
        if len(dds) != 148 + size or count > 12:
            raise ValueError('Invalid authored mask mip chain')
        target = name + '_mips.bin'
        (output / target).write_bytes(dds[148:])
        masks.append({'file': target, 'width': w, 'height': h, 'levels': count,
                      'fnv64': fnv(dds[148:]), 'sha256': hashlib.sha256(dds[148:]).hexdigest(),
                      'source_sha256': hashlib.sha256(dds).hexdigest()})
    (output / 'v2.json').write_text(json.dumps({
        'schema': 'cyberpunk.cp2077-rain/v2', 'wind_width': 64, 'wind_height': 64,
        'wind_fnv64': fnv(payload), 'wind_sha256': hashlib.sha256(payload).hexdigest(),
        'wind_source_sha256': hashlib.sha256(data).hexdigest(), 'wind_lod': 3,
        'wind_format': 'RGBA32F linear decoded from authored RGBA8 sRGB mip 3',
        'masks': masks, 'vertex_shader': '8167ca6015874cb3', 'pixel_shader': 'eb6058c3833bee1f',
        'parity': 'unmeasured; explicit anchor, wind, lighting and shelter producer adapters'
    }, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', type=Path, required=True)
    parser.add_argument('--wind', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    prepare(args.base, args.wind, args.output)
