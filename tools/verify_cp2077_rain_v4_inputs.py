"""Exercise runtime rejection of malformed private packages in an isolated copy."""
import argparse
import json
from pathlib import Path
import shutil
import struct
import subprocess
def fnv(data):
    result = 14695981039346656037
    for byte in data:
        result = ((result ^ byte) * 1099511628211) & 0xffffffffffffffff
    return f'{result:016x}'



def verify(executable, package, output):
    if output.resolve() == package.resolve() or output.exists():
        raise ValueError('Use a new isolated output directory')
    output.mkdir(parents=True)
    for source in package.iterdir():
        if source.is_file():
            shutil.copyfile(source, output / source.name)
    manifest = (output / 'v4.json').read_bytes()
    originals = {name: (output / name).read_bytes() for name in ('near_mesh.bin', 'near_anchors.bin')}
    report = {}
    def run(name, valid=False):
        result = subprocess.run([str(executable.resolve()), str(output.resolve())], capture_output=True, text=True)
        assert (result.returncode == 0) == valid, (name, result.returncode, result.stdout, result.stderr)
        report[name] = {'exit_code': result.returncode, 'diagnostic': result.stderr.strip()}
    run('valid', True)
    cases = [('missing', 'near_anchors.bin', None, None, False),
             ('truncated', 'near_mesh.bin', None, b'', False),
             ('checksum', 'near_mesh.bin', 0, b'\0\0', False),
             ('group_out_of_range', 'near_mesh.bin', 1835010, struct.pack('<H', 21845), True),
             ('index_out_of_range', 'near_mesh.bin', 2097152, struct.pack('<H', 65535), True),
             ('nonfinite_uv', 'near_mesh.bin', 524288, struct.pack('<H', 0x7e00), True),
             ('nonfinite_anchor', 'near_anchors.bin', 0, struct.pack('<f', float('nan')), True)]
    for name, file, offset, replacement, rehash in cases:
        path = output / file
        if replacement is None:
            path.unlink()
        else:
            data = bytearray(originals[file]) if offset is not None else bytearray()
            if offset is not None:
                data[offset:offset+len(replacement)] = replacement
            path.write_bytes(data)
            if rehash:
                altered = json.loads(manifest)
                altered['layers'][0]['anchors_fnv64' if 'anchors' in file else 'mesh_fnv64'] = fnv(data)
                (output / 'v4.json').write_text(json.dumps(altered))
        run(name)
        path.write_bytes(originals[file])
        (output / 'v4.json').write_bytes(manifest)
    for name, value in [('invalid_bias', 17), ('nonfinite_bias', float('nan'))]:
        altered = json.loads(manifest)
        altered['mask_sampler']['reference_lod_bias'] = value
        (output / 'v4.json').write_text(json.dumps(altered))
        run(name)
        (output / 'v4.json').write_bytes(manifest)
    (output.parent / 'input-rejection-verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS v4 valid package and nine rejection cases')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('executable', 'package', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    verify(args.executable, args.package, args.output)
