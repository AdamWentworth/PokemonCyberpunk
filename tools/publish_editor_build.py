"""Package an already built/qualified Windows editor for the controller."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import shutil
import subprocess
import zipfile

def publish(project, engine, output, configuration):
    git = shutil.which("git") or "C:/Program Files/Git/cmd/git.exe"
    def command(root, *args):
        return subprocess.check_output([git, "-C", str(root), *args], text=True).strip()
    repositories = {"game": project, "engine": engine}
    lock = json.loads((project / "dependencies.lock.json").read_text(encoding="utf-8"))
    for dependency in lock["dependencies"]:
        root = (project.parent.parent / dependency["path"]).resolve()
        if command(root, "rev-parse", "HEAD") != dependency["revision"]:
            raise RuntimeError("Dependency revision mismatch: " + dependency["name"])
        repositories[dependency["name"]] = root
    revisions = {}
    for name, root in repositories.items():
        if command(root, "status", "--porcelain=v1", "--untracked-files=normal"):
            raise RuntimeError("Commit/integrate source before publication: " + name)
        revisions[name] = command(root, "rev-parse", "HEAD")
    for build in (engine / "build-presentation", project / "build"):
        cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
        if "PHLOSION_WARNINGS_AS_ERRORS:BOOL=ON" not in cache:
            raise RuntimeError("Qualify the build with warnings-as-errors first: " + str(build))
    selected = set()
    def add(root, path):
        if not path.is_file():
            raise FileNotFoundError(path)
        selected.add((root, path.relative_to(repositories[root]).as_posix()))
    for name in ("PhlosionEditor.exe", "PhlosionModelPreviewPlugin.dll"):
        add("engine", engine / "build-presentation" / configuration / name)
    for name in ("CyberpunkRuntime.exe", "CyberpunkEditorPlugin.dll", "CyberpunkBattleVfx.dll",
                 "CyberpunkBattleRules.dll", "PokemonModelRuntime.dll", "PokemonModelPreviewPlugin.dll"):
        add("game", project / "build" / configuration / name)
    for key, directory in (("engine", engine / "build-presentation" / configuration),
                           ("game", project / "build" / configuration)):
        for file in directory.glob("*.dll"):
            add(key, file)
    for file in (engine / "build-presentation/generated/vulkan").glob("*.spv"):
        add("engine", file)
    add("engine", engine / "build-presentation/generated/vulkan/debug.vert.spv")
    for directory in ("world", "rain", "dust"):
        source = project / ".phlosion/materials" / directory
        if not source.is_dir():
            raise FileNotFoundError(source)
        for file in source.rglob("*"):
            if file.is_file():
                add("game", file)
    add("game", project / "config/render/world_materials.json")
    receipt = {"schema": "cyberpunk-editor-build-v1", "configuration": configuration,
               "built_on": platform.node(), "revisions": revisions, "files": []}
    output.parent.mkdir(parents=True, exist_ok=True)
    # Refuse to replace an earlier publication or qualification artifact.
    with zipfile.ZipFile(output, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=1) as archive:
        for key, relative in sorted(selected):
            file = repositories[key] / relative
            receipt["files"].append({"root": key, "path": relative,
                                     "sha256": hashlib.sha256(file.read_bytes()).hexdigest()})
            archive.write(file, key + "/" + relative)
        archive.writestr("game/.phlosion/editor-build-" + configuration + ".json",
                         json.dumps(receipt, indent=2) + "\n")
    print(json.dumps({"archive": str(output), "bytes": output.stat().st_size,
                      "files": len(selected), "revisions": revisions}, indent=2))

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--engine", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--configuration", choices=("RelWithDebInfo", "Release", "Debug"), default="RelWithDebInfo")
    args = parser.parse_args()
    project = args.project.resolve()
    engine = (args.engine or project.parent.parent / "Phlosion/PhlosionEngine").resolve()
    publish(project, engine, args.output.resolve(), args.configuration)
