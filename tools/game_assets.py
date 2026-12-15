"""Check or restore the game's private, prepared content from the external depots."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from asset_packages import (PROJECT, ROOTS, contained, digest_text, read_lock,
                            read_manifest, sha, validate_files, verify_files)


def read_json(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def check_file(path, expected):
    if not digest_text(expected) or not path.is_file() or sha(path) != expected:
        raise ValueError(f'Missing or changed file: {path}')


def local_path(project, relative):
    if not relative.startswith(('assets/models/', 'content/phlosion/', '.phlosion/')):
        raise ValueError(f'Unexpected asset destination: {relative}')
    path = contained(project, relative)
    if path != project / relative:
        raise ValueError(f'Redirected asset destination: {relative}')
    return path


def environment_sources(lock, depot):
    for entry in read_lock(lock):
        variable, default = ROOTS[entry['owner']]
        published = depot / 'Published' if depot else os.environ.get(variable, default)
        source = contained(published, entry['release'])
        receipt = source / 'publication.json'
        manifest = read_manifest(receipt, entry)
        for item in manifest['files']:
            path = contained(source, item['path'])
            if path.stat().st_size != item['bytes']:
                raise ValueError(f'Wrong size: {path}')
            yield path, entry['target'] + '/' + item['path'], item['sha256']
        yield receipt, f"{entry['target']}/publication-{entry['id']}.json", entry['manifest_sha256']


def battle_models(scene):
    models = [(actor['model'], actor['sha256']) for actor in read_json(scene)['actors']
              if actor.get('model')]
    if not models:
        raise ValueError('The battle scene declares no external cast')
    return models


def check_external(project, catalog, depot, shared):
    # These inputs are read directly from the depot, never copied into Git.
    menus = depot / 'FieldMenus'
    for name, digest in catalog['field_menus'].items():
        check_file(contained(menus, name), digest)
    cast = battle_models(contained(project, catalog['battle_scene']))
    for name, digest in cast:
        check_file(contained(depot / 'BattlePreview', name), digest)

    path = shared / 'model_catalog.json'
    check_file(path, catalog['shared_catalog_sha256'])
    manifest = read_json(path)
    if (manifest['schema'] != 'phlosion-pokemon-cooked-catalog-v1'
            or not manifest['objects'] or len(manifest['objects']) != manifest['model_count']):
        raise ValueError(f'Invalid shared catalog: {path}')
    entries = manifest['files']
    validate_files(entries)
    if not set(manifest['objects']).issubset({f['path'] for f in entries}):
        raise ValueError('Shared catalog contains an unlisted model')
    verify_files(shared, manifest)
    print(f"Verified {len(catalog['field_menus'])} menu files, {len(cast)} battle models "
          f"and {len(entries)} files for {manifest['model_count']} shared models.")


def copy_missing(source, target, digest):
    target.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=target.parent, delete=False) as stream:
        temporary = Path(stream.name)
    try:
        shutil.copyfile(source, temporary)
        check_file(temporary, digest)
        # Publish the verified file without replacing a concurrent edit.
        os.link(temporary, target)
    finally:
        temporary.unlink(missing_ok=True)


def mount_catalog(project, shared, apply):
    link = project / 'content/autochess'
    if not os.path.lexists(link) and apply:
        if os.name == 'nt':
            shell = shutil.which('pwsh') or 'powershell.exe'
            subprocess.run([shell, '-NoProfile', '-NonInteractive', '-File',
                            str(project / 'tools/Attach-Pokemon-Catalog.ps1'),
                            '-CatalogRoot', str(shared), '-KeepExisting'], check=True)
        else:
            link.parent.mkdir(parents=True, exist_ok=True)
            link.symlink_to(shared, target_is_directory=True)
    if not link.is_dir() or link.resolve() != shared:
        raise ValueError(f'Expected {link} to point to {shared}. Existing mounts are never replaced.')


def sync(project, *, restore, depot=None, shared):
    project = project.resolve()
    shared = shared.resolve(strict=True)
    catalog = read_json(project / 'config/assets/asset_catalog.json')
    if (catalog['schema'] != 'cyberpunk.asset-catalog/v1'
            or not catalog['models'] or not catalog['field_menus']):
        raise ValueError('Invalid or empty asset catalog')
    root = depot or Path('D:/ProjectData/Games/PokemonCyberpunk')
    runtime = root / 'Assets/pokemon-cyberpunk/runtime'
    models = catalog['models']
    lock = contained(project, catalog['environment_lock'])
    sources = list(environment_sources(lock, depot))
    sources.extend((contained(runtime, name), name, digest) for name, digest in models.items())

    # Validate every source and destination before making any changes.
    pending = []
    planned = set()
    for source, name, digest in sources:
        target = local_path(project, name)
        key = name.casefold()
        if key in planned:
            raise ValueError(f'Duplicate destination: {target}')
        planned.add(key)
        check_file(source, digest)
        if name.endswith('.phmodel'):
            payload = read_json(source)['payload']
            relative = (Path(name).parent / payload['file']).as_posix()
            if models.get(relative) != payload['sha256']:
                raise ValueError(f'Unlisted or inconsistent model payload: {relative}')
        if os.path.lexists(target):
            check_file(target, digest)
        else:
            pending.append((source, target, digest))
    print(f'Checked {len(sources)} managed paths. {len(pending)} missing.')
    if pending and not restore:
        raise ValueError(f'Run restore. First missing file: {pending[0][1]}')
    if (project / 'content').resolve() != project / 'content':
        raise ValueError('Unexpected redirected content directory')
    link = project / 'content/autochess'
    if os.path.lexists(link) or not restore:
        mount_catalog(project, shared, False)
    check_external(project, catalog, root, shared)
    for source, target, digest in pending:
        copy_missing(source, target, digest)
    mount_catalog(project, shared, restore)
    for _, target, digest in pending:
        check_file(target, digest)

    for path in sorted((project / 'assets/models').rglob('*')):
        if not path.is_file():
            continue
        if path.relative_to(project).as_posix().casefold() not in planned:
            print(f'Unlisted model file, retained: {path.relative_to(project)}')
    print(f'Content verified. Restored {len(pending)} files.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('restore', 'verify'))
    parser.add_argument('--depot', type=Path, help='Game depot with Assets, Published, FieldMenus and BattlePreview')
    parser.add_argument('--catalog-root', type=Path, default=os.environ.get(
        'PHLOSION_POKEMON_CATALOG_ROOT', 'D:/ProjectData/Phlosion/PokemonModels/cooked'))
    args = parser.parse_args()
    try:
        sync(PROJECT, restore=args.action == 'restore', depot=args.depot, shared=args.catalog_root)
    except (ValueError, KeyError, TypeError, OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f'Asset check failed: {exc}')


if __name__ == '__main__':
    main()
