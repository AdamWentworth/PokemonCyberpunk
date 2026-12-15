"""Restore or verify pinned, prepared assets without accessing research inputs."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path, PurePosixPath
import shutil
import tempfile

PROJECT = Path(__file__).resolve().parents[1]
LOCK = PROJECT / 'config/assets/environment_packages.json'
ROOTS = {
    'research': ('CP2077_PUBLISHED_ROOT', 'D:/ProjectData/Games/PokemonCyberpunk/Published'),
    'game': ('CYBERPUNK_PUBLISHED_ROOT', 'D:/ProjectData/Games/PokemonCyberpunk/Published'),
}


def sha(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def contained(root, name):
    if not isinstance(name, str) or not name or '\\' in name or ':' in name:
        raise ValueError(f'Invalid package path: {name!r}')
    parts = PurePosixPath(name)
    if parts.is_absolute() or any(p in ('', '.', '..') for p in name.split('/')):
        raise ValueError(f'Unsafe package path: {name!r}')
    root = Path(root).resolve()
    result = root.joinpath(*parts.parts).resolve()
    if not result.is_relative_to(root) or result == root:
        raise ValueError(f'Package path escapes root: {name!r}')
    return result


def digest_text(value):
    return isinstance(value, str) and len(value) == 64 and all(c in '0123456789abcdef' for c in value)


def read_lock(path=LOCK):
    lock = json.loads(Path(path).read_text(encoding='utf-8-sig'))
    if lock.get('schema') != 'cyberpunk.asset-lock/v1' or not lock.get('packages'):
        raise ValueError('Invalid environment package lock')
    seen = set()
    for entry in lock['packages']:
        if (not isinstance(entry['id'], str) or not re.fullmatch(r'[a-z0-9][a-z0-9-]*', entry['id']) or
                entry['id'] in seen or entry['owner'] not in ROOTS or not digest_text(entry['manifest_sha256'])):
            raise ValueError('Invalid or duplicate locked package')
        seen.add(entry['id'])
        contained(PROJECT, entry['target'])
        contained(PROJECT, entry['release'])
    return lock['packages']


def validate_manifest(manifest, entry):
    if (manifest.get('schema') != 'cyberpunk.asset-package/v1' or
            manifest.get('id') != entry['id'] or not manifest.get('files')):
        raise ValueError(f"Invalid package manifest: {entry['id']}")
    validate_files(manifest['files'])


def validate_files(files):
    names = set()
    for item in files:
        contained(PROJECT, item['path'])
        key = item['path'].casefold()
        if (key in names or key.startswith('publication-') or key == 'publication.json' or
                not digest_text(item['sha256']) or type(item['bytes']) is not int or item['bytes'] < 0):
            raise ValueError('Invalid or duplicate package file')
        names.add(key)


def verify_files(root, manifest):
    for item in manifest['files']:
        file = contained(root, item['path'])
        if not file.is_file() or file.stat().st_size != item['bytes'] or sha(file) != item['sha256']:
            raise ValueError(f'Missing or changed prepared asset: {file}')


def read_manifest(path, entry):
    if not path.is_file() or sha(path) != entry['manifest_sha256']:
        raise ValueError(f"Missing or changed publication manifest: {path}")
    manifest = json.loads(path.read_text(encoding='utf-8-sig'))
    validate_manifest(manifest, entry)
    return manifest


def transfer(entry, *, verify_only=False, target=None, published_root=None, replace=False):
    target = Path(target) if target else contained(PROJECT, entry['target'])
    receipt = target / ('publication-' + entry['id'] + '.json')
    if verify_only:
        manifest = read_manifest(receipt, entry)
        verify_files(target, manifest)
        return
    variable, default = ROOTS[entry['owner']]
    source = contained(published_root or os.environ.get(variable, default), entry['release'])
    publication = source / 'publication.json'
    manifest = read_manifest(publication, entry)
    verify_files(source, manifest)  # Validate every input before writing anything.
    for item in manifest['files']:
        destination = contained(target, item['path'])
        if destination.exists() and sha(destination) != item['sha256'] and not replace:
            raise ValueError(f'Refusing to overwrite modified asset: {destination}. Use --replace explicitly.')
    target.mkdir(parents=True, exist_ok=True)
    for item in manifest['files']:
        destination = contained(target, item['path'])
        if destination.exists() and sha(destination) == item['sha256']:
            continue
        destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as handle:
            temporary = Path(handle.name)
        try:
            shutil.copyfile(contained(source, item['path']), temporary)
            if sha(temporary) != item['sha256']:
                raise ValueError('Asset changed while copying')
            temporary.replace(destination)
        finally:
            temporary.unlink(missing_ok=True)
    shutil.copyfile(publication, receipt)
    verify_files(target, manifest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('restore', 'verify', 'ensure'))
    parser.add_argument('--id', action='append', dest='ids')
    parser.add_argument('--lock', type=Path, default=LOCK)
    parser.add_argument('--target', type=Path)
    parser.add_argument('--published-root', type=Path)
    parser.add_argument('--replace', action='store_true')
    args = parser.parse_args()
    entries = read_lock(args.lock)
    requested = set(args.ids or [e['id'] for e in entries])
    if requested - {e['id'] for e in entries} or (args.target and len(requested) != 1):
        parser.error('Unknown package, or --target used for multiple packages')
    for entry in entries:
        if entry['id'] in requested:
            target = args.target or contained(PROJECT, entry['target'])
            receipt = target / ('publication-' + entry['id'] + '.json')
            verify_only = args.action == 'verify' or (args.action == 'ensure' and receipt.exists())
            transfer(entry, verify_only=verify_only, target=target,
                     published_root=args.published_root, replace=args.replace)
            print(f"{args.action}: {entry['id']} verified")


if __name__ == '__main__':
    main()
