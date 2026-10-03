"""Exercise offline restoration and refusal to overwrite developer work."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


GAME = Path(__file__).resolve().parents[1]


def run(*args, cwd=None, success=True):
    result = subprocess.run(args, cwd=cwd, capture_output=True, text=True,
                            encoding="utf-8", errors="replace")
    if (result.returncode == 0) != success:
        raise AssertionError(f"{args}: exit={result.returncode}\n{result.stdout}{result.stderr}")
    return result.stdout + result.stderr


def main():
    artifacts = GAME / "artifacts" / "dependency-contracts"
    artifacts.mkdir(parents=True, exist_ok=True)
    root = Path(tempfile.mkdtemp(prefix="run-", dir=artifacts))
    lock = json.loads((GAME / "dependencies.lock.json").read_text(encoding="utf-8"))
    source = root / "source"
    for entry in lock["dependencies"]:
        repo = source / entry["path"]
        repo.mkdir(parents=True)
        run("git", "init", "--initial-branch=main", str(repo))
        run("git", "-C", str(repo), "config", "user.name", "Dependency Contract")
        run("git", "-C", str(repo), "config", "user.email", "contract@example.invalid")
        (repo / "source.txt").write_text("locked source\n", encoding="utf-8")
        run("git", "-C", str(repo), "add", "source.txt")
        run("git", "-C", str(repo), "commit", "-m", "Locked source")
        entry["revision"] = run("git", "-C", str(repo), "rev-parse", "HEAD").strip()
        entry["repository"] = None
        (repo / "source.txt").write_text("newer committed source\n", encoding="utf-8")
        run("git", "-C", str(repo), "commit", "-am", "Newer source")
        (repo / "private-local.txt").write_text("not exported\n", encoding="utf-8")
    lock_path = root / "dependencies.lock.json"
    lock_path.write_text(json.dumps(lock), encoding="utf-8")
    script_home = source / "Games" / "Example" / "tools"
    script_home.mkdir(parents=True)
    shutil.copyfile(GAME / "tools" / "Dependencies.ps1", script_home / "Dependencies.ps1")
    shutil.copyfile(lock_path, script_home.parent / "dependencies.lock.json")
    run("powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
        str(script_home / "Dependencies.ps1"), "-Action", "Export",
        "-BundleDirectory", str(root / "default-bundles"))
    bundles = root / "bundles"
    destination = root / "restored"

    def dependencies(action, projects=destination, success=True, bundle_dir=bundles, manifest=lock_path):
        return run("powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                   str(GAME / "tools" / "Dependencies.ps1"), "-Action", action,
                   "-ProjectsRoot", str(projects), "-BundleDirectory", str(bundle_dir),
                   "-LockFile", str(manifest), success=success)

    dependencies("Export", source)
    dependencies("Export", source, success=False)  # Never overwrite an export.
    dependencies("Restore")
    dependencies("Restore")  # Idempotent for clean exact pins.
    dependencies("Check")
    for entry in lock["dependencies"]:
        repo = destination / entry["path"]
        assert not (repo / "private-local.txt").exists()
        assert (repo / "source.txt").read_text() == "locked source\n"

    # Run the same CMake guard in isolation, without any compiler or SDK.
    cmake_dir = root / "cmake"
    cmake_dir.mkdir()
    module = cmake_dir / "VerifyDependencies.cmake"
    shutil.copyfile(GAME / "cmake" / module.name, module)
    cmake = shutil.which("cmake") or "C:/Program Files/CMake/bin/cmake.exe"
    arguments = [cmake, "-DCYBERPUNK_REQUIRE_LOCKED_DEPENDENCIES=ON"]
    arguments += [f"-D{entry['cmake_variable']}={destination / entry['path']}" for entry in lock["dependencies"]]
    run(*arguments, "-P", str(module), cwd=root)
    assert "dirty=false" in (root / "dependency-revisions.txt").read_text()

    first = destination / lock["dependencies"][0]["path"]
    dirty = first / "developer.txt"
    dirty.write_text("keep this edit", encoding="utf-8")
    assert "local changes" in dependencies("Check", success=False)
    dependencies("Restore", success=False)
    run(*arguments, "-P", str(module), cwd=root, success=False)
    assert dirty.read_text() == "keep this edit"
    dirty.unlink()
    run("git", "-C", str(first), "checkout", "main")
    wrong_head = run("git", "-C", str(first), "rev-parse", "HEAD")
    dependencies("Restore", success=False)
    run(*arguments, "-P", str(module), cwd=root, success=False)
    assert run("git", "-C", str(first), "rev-parse", "HEAD") == wrong_head
    run(*arguments, "-DCYBERPUNK_REQUIRE_LOCKED_DEPENDENCIES=OFF", "-P", str(module), cwd=root)

    missing = root / "missing-bundles"
    assert "no published repository" in dependencies("Restore", root / "no-source", success=False, bundle_dir=missing)
    assert not (root / "no-source").exists()
    lock["dependencies"][0]["path"] = "../escaped"
    lock_path.write_text(json.dumps(lock), encoding="utf-8")
    assert "escapes ProjectsRoot" in dependencies("Restore", root / "unsafe", success=False)
    assert not (root / "escaped").exists()
    print(f"PASS: offline pinned restore, committed-only export, repeat restore, strict configure, dirty/mismatched refusal, development override, missing source and path containment. Evidence: {root}")


if __name__ == "__main__":
    main()
