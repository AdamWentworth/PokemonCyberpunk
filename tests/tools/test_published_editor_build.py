"""Published editor handoff rejects stale source and changed/missing binaries."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

HELPER = Path(__file__).resolve().parents[2] / "tools/Test-PublishedEditorBuild.ps1"
PUBLISHER = HELPER.with_name("publish_editor_build.py")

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

    def check(self, *args):
        return subprocess.run([os.environ.get("CYBERPUNK_POWERSHELL", "powershell.exe"),
            "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-File", str(HELPER), "-ProjectRoot", str(self.game), "-EngineRoot", str(self.engine),
            "-Configuration", "RelWithDebInfo", *args], text=True, capture_output=True)

    def resolve(self, host):
        def quote(value):
            return "'" + str(value).replace("'", "''") + "'"
        command = (
            f"$ErrorActionPreference = 'Stop'; $build = & {quote(HELPER)} "
            f"-ProjectRoot {quote(self.game)} -EngineRoot {quote(self.engine)} "
            f"-Configuration RelWithDebInfo -Resolve -RequestedHost {quote(host)}; "
            "if ($build) { $build | ConvertTo-Json -Compress }"
        )
        return subprocess.run([os.environ.get("CYBERPUNK_POWERSHELL", "powershell.exe"),
                               "-NoProfile", "-Command", command], text=True, capture_output=True)

    def prepare_qt(self):
        engine_bin = self.engine / "build/RelWithDebInfo/qt-editor"
        for name in ("PhlosionQtEditor.exe", "Qt6Core.dll", "Qt6Gui.dll", "Qt6Widgets.dll",
                     "platforms/qwindows.dll", "SDL2.dll", "dxcompiler.dll", "dxil.dll"):
            path = engine_bin / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(name.encode())
        shaders = self.engine / "build/generated/vulkan"
        shaders.mkdir(parents=True)
        for name in ("debug.vert.spv", "world.frag.spv"):
            (shaders / name).write_bytes(name.encode())
        libraries = json.loads(HELPER.with_name("editor_build_libraries.json").read_text())
        for name in libraries["Release"]:
            (self.game / "build/RelWithDebInfo" / name).write_bytes(name.encode())
        for name in ("world", "rain", "dust"):
            material = self.game / ".phlosion/materials" / name
            material.mkdir(parents=True)
            (material / "shader.spv").write_bytes(name.encode())
        for build in (self.engine / "build", self.game / "build"):
            (build / "CMakeCache.txt").write_text(
                "PHLOSION_WARNINGS_AS_ERRORS:BOOL=ON\nPHLOSION_BUILD_QT_EDITOR_PROTOTYPE:BOOL=ON\n")
        return engine_bin

    def publish(self, archive, *args):
        return subprocess.run([sys.executable, str(PUBLISHER), "--project", str(self.game),
                               "--engine", str(self.engine), "--output", str(archive), *args],
                              text=True, capture_output=True)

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

    def test_qt_archive_and_resolved_host(self):
        self.prepare_qt()
        archive = self.root / "editor.zip"
        result = self.publish(archive)
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(archive) as package:
            names = package.namelist()
            self.assertIn("engine/build/RelWithDebInfo/qt-editor/platforms/qwindows.dll", names)
            self.assertIn("engine/build/generated/vulkan/world.frag.spv", names)
            self.assertFalse(any("build-presentation" in name for name in names))
            receipt_member = "game/.phlosion/editor-build-RelWithDebInfo.json"
            receipt = json.loads(package.read(receipt_member))
            self.assertEqual(receipt["schema"], "cyberpunk-editor-build-v2")
            self.assertEqual(receipt["editor_host"], "qt")
            for file in receipt["files"]:
                member = file["root"] + "/" + file["path"]
                self.assertEqual(hashlib.sha256(package.read(member)).hexdigest(), file["sha256"])
            self.path.write_bytes(package.read(receipt_member))

        resolved = self.resolve("qt")
        self.assertEqual(resolved.returncode, 0, resolved.stderr)
        build = json.loads(resolved.stdout.splitlines()[-1])
        self.assertEqual(build["EditorHost"], "qt")
        self.assertEqual(Path(build["EditorPath"]), self.engine / "build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe")
        self.assertEqual(Path(build["EngineBuild"]), self.engine / "build")
        self.assertTrue(self.check().stdout.strip().endswith("True"))
        self.assertEqual(self.resolve("legacy").stdout.strip(), "")

        self.receipt = receipt
        plugin = next(file for file in self.receipt["files"] if file["path"].endswith("qwindows.dll"))
        self.receipt["files"].remove(plugin)
        self.save()
        self.rejected("missing receipt entry")

    def test_qt_publication_requires_platform_plugin(self):
        engine_bin = self.prepare_qt()
        (engine_bin / "platforms/qwindows.dll").unlink()
        archive = self.root / "editor.zip"
        result = self.publish(archive)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("qwindows.dll", result.stderr)
        self.assertFalse(archive.exists())

    def test_legacy_publisher_keeps_original_receipt(self):
        self.prepare_qt()
        engine_build = self.engine / "build-presentation"
        (engine_build / "CMakeCache.txt").write_text("PHLOSION_WARNINGS_AS_ERRORS:BOOL=ON\n")
        (engine_build / "RelWithDebInfo/PhlosionModelPreviewPlugin.dll").write_bytes(b"legacy plugin")
        archive = self.root / "legacy.zip"
        result = self.publish(archive, "--editor-host", "legacy")
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(archive) as package:
            member = "game/.phlosion/editor-build-RelWithDebInfo.json"
            self.path.write_bytes(package.read(member))
            self.assertEqual(json.loads(self.path.read_bytes())["schema"], "cyberpunk-editor-build-v1")
            self.assertFalse(any("qt-editor/" in name for name in package.namelist()))
        resolved = self.resolve("any")
        self.assertEqual(resolved.returncode, 0, resolved.stderr)
        self.assertEqual(json.loads(resolved.stdout.splitlines()[-1])["EditorHost"], "legacy")
        self.assertEqual(self.resolve("qt").stdout.strip(), "")

if __name__ == "__main__":
    unittest.main()
