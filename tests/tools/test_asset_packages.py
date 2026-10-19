"""Integrity and containment at the prepared-content boundary; no private assets needed."""
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from asset_packages import PROJECT, contained, read_lock, sha, transfer, validate_manifest


class Boundary(unittest.TestCase):
    def test_game_code_does_not_import_cp2077_research_checkout(self):
        for folder in ('src','tools'):
            for path in (PROJECT/folder).rglob('*'):
                if path.suffix not in ('.py','.ps1','.cpp','.h'):continue
                source=path.read_text(encoding='utf-8-sig')
                for forbidden in ('CyberpunkRainResearch','Cyberpunk2077Research'):
                    self.assertNotIn(forbidden,source,str(path))


class Packages(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root/'published/demo/v1'
        self.source.mkdir(parents=True)
        (self.source/'asset.bin').write_bytes(b'accepted asset')
        self.manifest = dict(schema='cyberpunk.asset-package/v1', id='demo', files=[
            dict(path='asset.bin', bytes=14, sha256=sha(self.source/'asset.bin'))])
        self.entry = dict(id='demo', owner='research', release='demo/v1', target='.phlosion/demo')
        self.pin()
        self.target = self.root/'target'

    def pin(self):
        publication = self.source/'publication.json'
        publication.write_text(json.dumps(self.manifest))
        self.entry['manifest_sha256'] = sha(publication)

    def restore(self, **kwargs):
        transfer(self.entry, target=self.target, published_root=self.root/'published', **kwargs)

    def test_restore_then_verify_without_depot(self):
        self.restore()
        self.source.rename(self.source.with_name('offline'))
        self.restore(verify_only=True)
        self.assertEqual((self.target/'asset.bin').read_bytes(), b'accepted asset')

    def test_corrupt_source_writes_nothing(self):
        (self.source/'asset.bin').write_bytes(b'corrupt')
        with self.assertRaises(ValueError): self.restore()
        self.assertFalse(self.target.exists())

    def test_changed_manifest_writes_nothing(self):
        with (self.source/'publication.json').open('a') as f: f.write(' ')
        with self.assertRaises(ValueError): self.restore()
        self.assertFalse(self.target.exists())

    def test_missing_receipt_rejected(self):
        with self.assertRaises(ValueError): self.restore(verify_only=True)

    def test_changed_target_requires_explicit_replace(self):
        self.restore()
        (self.target/'asset.bin').write_bytes(b'authored edit')
        for options in ({}, {'verify_only':True}):
            with self.assertRaises(ValueError): self.restore(**options)
        self.assertEqual((self.target/'asset.bin').read_bytes(), b'authored edit')
        self.restore(replace=True)
        self.restore(verify_only=True)

    def test_invalid_paths_and_receipt_overwrite_rejected(self):
        for path in ('../escape','a/../../escape','C:/escape','/escape','a\\b','a//b','a/./b',
                     'publication-demo.json','publication.json'):
            with self.subTest(path=path):
                self.manifest['files'][0]['path']=path
                self.pin()
                with self.assertRaises(ValueError): self.restore()
                self.assertFalse(self.target.exists())

    def test_case_collisions_rejected(self):
        self.manifest['files'].append(dict(self.manifest['files'][0],path='ASSET.BIN'))
        with self.assertRaises(ValueError): validate_manifest(self.manifest,self.entry)

    def test_empty_wrong_schema_and_bad_digest_rejected(self):
        for change in ({'files':[]},{'schema':'unknown'},{'id':'other'}):
            m=dict(self.manifest,**change)
            with self.assertRaises(ValueError): validate_manifest(m,self.entry)
        m=copy.deepcopy(self.manifest);m['files'][0]['sha256']='not-a-hash'
        with self.assertRaises(ValueError): validate_manifest(m,self.entry)

    def test_lock_rejects_duplicate_and_unsafe_ids(self):
        lock=self.root/'lock.json'
        for rows in ([self.entry,self.entry],[dict(self.entry,id='../escape')],
                     [dict(self.entry,target='../outside')],[dict(self.entry,owner='unknown')]):
            lock.write_text(json.dumps(dict(schema='cyberpunk.asset-lock/v1',packages=rows)))
            with self.assertRaises(ValueError): read_lock(lock)

    def test_existing_link_escape_rejected(self):
        self.target.mkdir()
        outside=self.root/'outside';outside.mkdir()
        link=self.target/'link'
        try: link.symlink_to(outside,target_is_directory=True)
        except OSError as error: self.skipTest('Symlink creation unavailable: '+str(error))
        with self.assertRaises(ValueError): contained(self.target,'link/file')


if __name__=='__main__': unittest.main()
