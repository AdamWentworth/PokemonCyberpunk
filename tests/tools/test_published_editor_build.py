"""Published editor handoff rejects stale source and changed/missing binaries."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

HELPER = Path(__file__).resolve().parents[2] / "tools/Test-PublishedEditorBuild.ps1"

@unittest.skipUnless(os.name == "nt", "Windows editor launcher")
class PublishedEditorBuildTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.game = self.root / "Games/Game"
        self.engine = self.root / "Phlosion/Engine"
        self.git = shutil.which("git") or "C:/Program Files/Git/cmd/git.exe"
        for repo in (self.engine, self.game):
            repo.mkdir(parents=True)
            self.run_git(repo, "init", "-q")
            self.run_git(repo, "config", "user.name", "Test")
            self.run_git(repo, "config", "user.email", "test@example.invalid")
            (repo / ".gitignore").write_text("/build/\n/build-presentation/\n/.phlosion/\n/config/render/\n")
            (repo / "source.txt").write_text("source\n")
        self.commit(self.engine)
        lock = {"dependencies": [{"name": "PhlosionEngine", "path": "Phlosion/Engine",
                                  "revision": self.head(self.engine)}]}
        (self.game / "dependencies.lock.json").write_text(json.dumps(lock))
        self.commit(self.game)
        files = [
            ("engine", "build-presentation/RelWithDebInfo/PhlosionEditor.exe"),
            ("engine", "build-presentation/generated/vulkan/debug.vert.spv"),
            ("game", "config/render/world_materials.json"),
        ]
        files += [("game", "build/RelWithDebInfo/" + name) for name in (
            "CyberpunkRuntime.exe", "CyberpunkEditorPlugin.dll", "CyberpunkBattleVfx.dll",
            "CyberpunkBattleRules.dll", "PokemonModelRuntime.dll", "PokemonModelPreviewPlugin.dll")]
        self.receipt = {"schema": "cyberpunk-editor-build-v1", "configuration": "RelWithDebInfo",
                        "built_on": "test-worker",
                        "revisions": {"engine": self.head(self.engine), "game": self.head(self.game),
                                      "PhlosionEngine": self.head(self.engine)}, "files": []}
        for key, relative in files:
            target = {"engine": self.engine, "game": self.game}[key] / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(b"prepared test artifact")
            self.receipt["files"].append({"root": key, "path": relative,
                "sha256": hashlib.sha256(target.read_bytes()).hexdigest()})
        self.path = self.game / ".phlosion/editor-build-RelWithDebInfo.json"
        self.path.parent.mkdir(parents=True)
        self.save()

    def run_git(self, repo, *args):
        return subprocess.check_output([self.git, "-C", str(repo), *args], text=True).strip()

    def commit(self, repo):
        self.run_git(repo, "add", ".")
        self.run_git(repo, "commit", "-qm", "fixture")

    def head(self, repo):
        return self.run_git(repo, "rev-parse", "HEAD")

    def save(self):
        self.path.write_text(json.dumps(self.receipt))

    def check(self):
        return subprocess.run([os.environ.get("CYBERPUNK_POWERSHELL", "powershell.exe"),
            "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-File", str(HELPER), "-ProjectRoot", str(self.game), "-EngineRoot", str(self.engine),
            "-Configuration", "RelWithDebInfo"], text=True, capture_output=True)

    def rejected(self, reason):
        result = self.check()
        self.assertNotEqual(result.returncode, 0, result.stdout)
        self.assertIn(reason, result.stderr)

    def test_valid_and_absent_receipt(self):
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.strip().endswith("True"))
        self.path.unlink()
        result = self.check()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), "False")

    def test_modified_binary(self):
        (self.engine / self.receipt["files"][0]["path"]).write_bytes(b"changed")
        self.rejected("missing or modified")

    def test_unpublished_source(self):
        (self.game / "new-source.cpp").write_text("// new\n")
        self.rejected("unpublished source changes")

    def test_changed_revision(self):
        (self.engine / "source.txt").write_text("new revision\n")
        self.commit(self.engine)
        self.rejected("revision mismatch")

    def test_incomplete_manifest(self):
        self.receipt["files"].pop()
        self.save()
        self.rejected("missing receipt entry")

    def test_escaping_path(self):
        self.receipt["files"][0]["path"] = "../../outside"
        self.save()
        self.rejected("file escapes")

    def test_wrong_configuration(self):
        self.receipt["configuration"] = "Debug"
        self.save()
        self.rejected("invalid receipt")

if __name__ == "__main__":
    unittest.main()
