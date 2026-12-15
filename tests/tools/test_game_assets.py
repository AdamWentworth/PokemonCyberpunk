"""The complete content workflow with a tiny external depot and no game data."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

TOOLS = Path(__file__).resolve().parents[2] / 'tools'
sys.path.insert(0, str(TOOLS))
from game_assets import copy_missing, sha, sync


def put(path, data):
    path.parent.mkdir(exist_ok=True, parents=True)
    path.write_bytes(data if isinstance(data, bytes) else json.dumps(data).encode())
    return sha(path)


class GameAssets(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        base = Path(temp.name)
        self.game = base / 'game'
        self.depot = base / 'external'
        self.shared = base / 'shared'
        self.mount = self.game / 'content/autochess'
        self.model = 'assets/models/test.phmodel'
        self.runtime = self.depot / 'Assets/pokemon-cyberpunk/runtime'
        payload = '_payloads/sha256/test.bin'
        digest = put(self.runtime / 'assets/models' / payload, b'model')
        model = put(self.runtime / self.model, {'payload': {'file': payload, 'sha256': digest}})
        self.actor = self.depot / 'BattlePreview/actor.glb'
        put(self.game / 'config/scene.json', {'actors': [
            {'model': 'actor.glb', 'sha256': put(self.actor, b'actor')}]})
        self.sample = self.shared / 'objects/shared.phlo'
        shared_hash = put(self.shared / 'model_catalog.json', {
            'schema': 'phlosion-pokemon-cooked-catalog-v1', 'model_count': 1,
            'objects': ['objects/shared.phlo'], 'files': [
                {'path': 'objects/shared.phlo', 'bytes': 3, 'sha256': put(self.sample, b'abc')}]})
        release = self.depot / 'Published/interior/v1'
        manifest = put(release / 'publication.json', {
            'schema': 'cyberpunk.asset-package/v1', 'id': 'interior',
            'files': [{'path': 'chair', 'bytes': 4, 'sha256': put(release / 'chair', b'mesh')}]})
        put(self.game / 'config/env.json', {'schema': 'cyberpunk.asset-lock/v1', 'packages': [
            {'id': 'interior', 'release': 'interior/v1', 'owner': 'game',
             'target': 'content/phlosion/Imported', 'manifest_sha256': manifest}]})
        self.catalog_path = self.game / 'config/assets/asset_catalog.json'
        self.catalog = {
            'schema': 'cyberpunk.asset-catalog/v1', 'battle_scene': 'config/scene.json',
            'environment_lock': 'config/env.json', 'shared_catalog_sha256': shared_hash,
            'field_menus': {'menu': put(self.depot / 'FieldMenus/menu', b'texture')},
            'models': {self.model: model, 'assets/models/' + payload: digest}}
        put(self.catalog_path, self.catalog)
        self.chair = self.game / 'content/phlosion/Imported/chair'
        (self.game / 'tools').mkdir()
        shutil.copyfile(TOOLS / 'Attach-Pokemon-Catalog.ps1',
                        self.game / 'tools/Attach-Pokemon-Catalog.ps1')

    def run_sync(self, restore=True):
        sync(self.game, restore=restore, depot=self.depot, shared=self.shared)

    def test_fresh_restore_verify_and_repeat(self):
        with self.assertRaisesRegex(ValueError, 'missing'):
            self.run_sync(False)
        self.assertFalse(self.mount.exists())
        extra = self.game / 'assets/models/_payloads/sha256/extra.bin'
        put(extra, b'keep')
        self.run_sync()
        self.assertEqual(self.chair.read_bytes(), b'mesh')
        self.assertEqual(self.mount.resolve(), self.shared.resolve())
        self.assertTrue(self.chair.with_name('publication-interior.json').is_file())
        stamp = self.chair.stat().st_mtime_ns
        self.run_sync(False)
        self.run_sync()
        self.assertEqual(self.chair.stat().st_mtime_ns, stamp)
        self.assertEqual(extra.read_bytes(), b'keep')
        self.chair.unlink()
        with self.assertRaises(ValueError):
            self.run_sync(False)
        self.assertFalse(self.chair.exists())
        self.run_sync()
        self.assertEqual(self.chair.read_bytes(), b'mesh')

    def test_invalid_external_input_never_partially_restores(self):
        for path in (self.runtime / self.model, self.actor, self.sample, self.depot / 'FieldMenus/menu'):
            with self.subTest(path=path):
                original = path.read_bytes()
                path.write_bytes(b'bad')
                with self.assertRaises(ValueError):
                    self.run_sync()
                self.assertFalse(self.chair.exists())
                self.assertFalse(os.path.lexists(self.mount))
                path.write_bytes(original)

    def test_conflict_or_wrong_mount_is_preserved(self):
        local = self.game / self.model
        put(local, b'local edit')
        with self.assertRaises(ValueError):
            self.run_sync()
        self.assertEqual(local.read_bytes(), b'local edit')
        local.unlink()
        put(self.mount / 'local.txt', b'keep')
        with self.assertRaisesRegex(ValueError, 'point to'):
            self.run_sync()
        self.assertEqual((self.mount / 'local.txt').read_bytes(), b'keep')
        self.assertFalse(self.chair.exists())

    def test_unlisted_model_dependency_fails_before_copy(self):
        del self.catalog['models']['assets/models/_payloads/sha256/test.bin']
        put(self.catalog_path, self.catalog)
        with self.assertRaisesRegex(ValueError, 'payload'):
            self.run_sync()
        self.assertFalse(self.chair.exists())

    def test_unsafe_or_duplicate_destination(self):
        for name in ('README.md', 'assets/models/../../../outside', 'content/phlosion/Imported/CHAIR'):
            with self.subTest(name=name):
                entry = dict(self.catalog)
                entry['models'] = {name: 'a' * 64}
                put(self.catalog_path, entry)
                with self.assertRaises(ValueError):
                    self.run_sync()
                self.assertFalse(self.chair.exists())

    def test_missing_cast_member_never_replaces_the_selected_revision(self):
        put(self.game / 'phlosion.project.json', {})
        scene = self.game / 'config/scenes/outskirt_battle_preview.json'
        reference = self.depot / 'reference'
        output = self.depot / 'BattlePreview'
        put(reference / 'actor.glb', b'different reference')
        put(scene, {'actors': [{'model': 'other.glb', 'sha256': put(reference / 'other.glb', b'other')},
                              {'model': 'actor.glb', 'sha256': sha(self.actor)}]})
        args = [sys.executable, str(TOOLS / 'Prepare-Battle-Models.py'),
                '--game-root', str(self.game), '--gc-cast-root', str(reference),
                '--output-root', str(output)]
        subprocess.run(args, check=True, capture_output=True)
        self.assertEqual(self.actor.read_bytes(), b'actor')
        self.assertEqual((output / 'other.glb').read_bytes(), b'other')
        self.actor.unlink()
        (output / 'other.glb').unlink()
        result = subprocess.run(args, capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('BattlePreview', result.stderr)
        self.assertFalse((output / 'other.glb').exists())
        self.assertFalse(self.actor.exists())

    def test_concurrent_destination_is_not_replaced(self):
        put(self.chair, b'changed')
        with self.assertRaises(FileExistsError):
            copy_missing(self.sample, self.chair, sha(self.sample))
        self.assertEqual(self.chair.read_bytes(), b'changed')
        self.assertEqual(list(self.chair.parent.iterdir()), [self.chair])


if __name__ == '__main__':
    unittest.main()
