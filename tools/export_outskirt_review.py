"""Export a relocatable review build of the authored Outskirt Stand."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile

from asset_packages import PROJECT, contained, digest_text, read_lock, read_manifest, sha
from verify_move_sequences import verify as verify_move_sequences


STATION = ".phlosion/outskirt-station/v1"
STATION_LAYOUT = "config/scenes/outskirt_station_layout.json"
RUNTIME_NAME = "CyberpunkRuntime.exe"
LAUNCHER = "Play Outskirt Stand.cmd"
LINUX_RUNTIME_NAME = "CyberpunkRuntime"
LINUX_LAUNCHER = "Play Outskirt Stand.sh"
INVENTORY = "review-inventory.json"
PUBLICATIONS = (
    "outskirt-station-v1", "outskirt-indirect-v1", "outskirt-foliage-v1", "outskirt-vegetation-v1",
    "colosseum-runtime-v1", "cp2077-rain-v1", "cp2077-rain-v4", "cp2077-rain-audio-v1",
    "wet-surfaces-v1", "cp2077-sandstorm-v1", "colosseum-cries-v1", "scene-shaders-v1", "wes-v004",
)
COLOSSEUM_ASSETS = ("BattleCast/", "BattleHud/", "Wes/jacket/output/")
VFX_GROUPS = (
    "battle-entry", "pokemon-sendout/poke-ball", "pokemon-sendout/trainer-throw",
    "pokemon-recall/poke-ball", "rain-dance", "sandstorm",
    "stat-down-red", "stat-down-green", "item-recovery", "stat-up-gray",
)
CONTENT_PATHS = (
    "PHLOSION_OUTSKIRT_STATION_WES_ROOT",
    "PHLOSION_OUTDOOR_PROFILE_JSON", "PHLOSION_OUTSKIRT_ENCOUNTER_JSON", "PHLOSION_OUTSKIRT_ENVIRONMENT_GLB",
    "PHLOSION_OUTSKIRT_BATTLE_GLB", "PHLOSION_COLOSSEUM_MODEL_ROOT",
    "PHLOSION_BATTLE_SCENE_JSON", "PHLOSION_BATTLE_RULES_JSON", "PHLOSION_FIELD_PROFILE_JSON",
    "PHLOSION_BATTLE_HUD_PNG", "PHLOSION_BATTLE_PORTRAIT_DIR", "PHLOSION_BATTLE_FONT_PNG",
    "PHLOSION_BATTLE_COMMAND_FONT_PNG", "PHLOSION_BATTLE_COMMAND_FRAME_PNG",
    "PHLOSION_BATTLE_PORTRAIT_FRAME_PNG", "PHLOSION_BATTLE_MESSAGE_FONT_PNG", "PHLOSION_BATTLE_MOVE_FONT_PNG",
    "PHLOSION_BATTLE_MOVE_TYPE_PNG", "PHLOSION_BATTLE_STATUS_DETAILS_PNG",
)
RUNTIME_MODULES = ("PHLOSION_BATTLE_VFX_PLUGIN", "PHLOSION_BATTLE_RULES_PLUGIN", "PHLOSION_BATTLE_POKEMON_PLUGIN")
PRESENTATION_SETTINGS = (
    "PHLOSION_WORLD_ENVIRONMENT", "PHLOSION_WORLD_HOUR", "PHLOSION_WORLD_CYCLE_SECONDS",
    "PHLOSION_WORLD_WEATHER", "PHLOSION_WORLD_WEATHER_SEED", "PHLOSION_WORLD_WEATHER_CYCLE_SECONDS",
    "PHLOSION_RAIN_PRESET", "PHLOSION_RAIN_STYLE", "PHLOSION_WEATHER_AUDIO_STYLE", "CYBERPUNK_GRAPHICS_QUALITY",
)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def copy_file(stage, source, name, expected=None):
    destination = contained(stage, name)
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists():
        if sha(destination) != (expected or sha(source)):
            raise ValueError(f"Conflicting sources for {name}")
        return
    shutil.copyfile(source, destination)
    if expected is not None and sha(destination) != expected:
        raise ValueError(f"The prepared file changed or failed verification: {source}")


def copy_tree(stage, source, name, *, suffix=None):
    source = source.resolve(strict=True)
    if not source.is_dir():
        raise ValueError(f"Expected an asset directory: {source}")
    count = 0
    for path in source.rglob("*"):
        if path.is_file() and (suffix is None or path.suffix.lower() == suffix):
            relative = path.relative_to(source).as_posix()
            if name == ".phlosion/materials" and relative.endswith(".spv.d"):
                continue
            if name == "config" and relative.startswith("scenes/.phlosion/write-locks/"):
                continue
            copy_file(stage, contained(source, relative), f"{name}/{relative}")
            count += 1
    if count == 0:
        raise ValueError(f"No runtime files below {source}")


def stage_publications(stage):
    entries = {entry["id"]: entry for entry in read_lock()}
    for name in PUBLICATIONS:
        entry = entries[name]
        source = contained(PROJECT, entry["target"])
        manifest = read_manifest(source / f"publication-{name}.json", entry)
        print(f"Checking prepared publication {name}")
        for file in manifest["files"]:
            relative = file["path"]
            if name != "colosseum-runtime-v1" or relative.startswith(COLOSSEUM_ASSETS):
                copy_file(stage, contained(source, relative), f"{entry['target']}/{relative}", file["sha256"])


def stage_vfx(stage, library, rules, pinned_checkout):
    document = read_json(rules)
    moves = [name for name in document["sequence_programs"] if name != "struggle"]
    groups = [f"effects/colosseum/{group}" for group in (*moves, *VFX_GROUPS)]
    if pinned_checkout and (library / ".git").exists():
        dependencies = read_json(PROJECT / "dependencies.lock.json")["dependencies"]
        revision = next(entry["revision"] for entry in dependencies if entry["name"] == "VFXLibrary")
        if not re.fullmatch(r"[0-9a-f]{40}", revision):
            raise ValueError("Invalid VFXLibrary revision in the dependency lock")
        print(f"Staging VFXLibrary effects at {revision[:12]}")
        command = ["git", "-C", str(library), "archive", "--format=tar", revision, "--", *groups]
        with subprocess.Popen(command, stdout=subprocess.PIPE) as process:
            with tarfile.open(fileobj=process.stdout, mode="r|") as archive:
                for member in archive:
                    if member.isdir():
                        continue
                    if not member.isfile():
                        raise ValueError(f"Invalid VFX archive entry: {member.name}")
                    destination = contained(stage, f"vfx/{member.name}")
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    with archive.extractfile(member) as source, destination.open("xb") as output:
                        shutil.copyfileobj(source, output)
            if process.wait():
                raise ValueError(f"Could not archive the pinned VFXLibrary revision {revision}")
        return
    for relative in groups:
        copy_tree(stage, contained(library, relative), f"vfx/{relative}")


def inspect_models(inspector, model_names):
    if not inspector or not Path(inspector).is_file():
        return None
    options = {"cwd": PROJECT, "capture_output": True, "encoding": "utf-8", "errors": "replace", "timeout": 60}
    help_text = subprocess.run([inspector, "--help"], **options)
    if "--cooked-asset=" not in help_text.stdout:
        return None
    command = [inspector, "--project=phlosion.project.json", *(f"--cooked-asset={name}" for name in model_names)]
    result = subprocess.run(command, **options)
    if result.returncode:
        raise ValueError(f"Could not inspect the review's native models. {result.stderr.strip()}")
    prefix = "[PhlosionSceneEdit] "
    reports = [json.loads(line[len(prefix):]) for line in result.stdout.splitlines() if line.startswith(prefix)]
    if (len(reports) != 1 or reports[0].get("schema") != "phlosion-cooked-asset-report-v1" or
            [asset["path"] for asset in reports[0]["assets"]] != model_names):
        raise ValueError("The asset tool returned an unexpected model dependency report")
    return reports[0]["assets"]


def model_textures(assets):
    textures = set()
    for asset in assets:
        for reference in asset["cooked_model"]["material_references"]:
            if reference["status"] == "verified":
                textures.add(reference["project_path"])
            elif reference["required"]:
                raise ValueError(f"Invalid texture for {asset['path']}: {reference['diagnostic']}")
    return sorted(textures)


def stage_layout_imports(stage, layout, inspector):
    """Stage only the current dependency graph of each placed Forge import."""
    folder = "content/phlosion/Imported/"
    names = set()
    actors = layout.get("scene_actors", [])
    if any(actor.get("preset", "").startswith("resident/") for actor in actors):
        roster = read_json(PROJECT / "config/scenes/outskirt_stand_residents.json")["residents"]
        for name in sorted({roster[a["preset"]]["model"] for a in actors if a.get("preset", "").startswith("resident/")}):
            model = folder + "residents/" + name
            copy_file(stage, contained(PROJECT, model), model)
    for actor in actors:
        if actor["settings"].get("emitter", {}).get("sound") == "sound/actor/freezer":
            sound = folder + "audio/freezer.wav"
            copy_file(stage, PROJECT / sound, sound)
        mesh = actor["settings"].get("mesh", "")
        sources = [entry["source"] for entry in actor.get("material_overrides", [])]
        if mesh.endswith(".phlo"):
            sources.append(mesh)
        for name in sources:
            if (not isinstance(name, str) or len(name) > 160 or ".." in name or not name.startswith(folder) or
                    not re.fullmatch(r"objects/[\w-]+/[\w-]+\.phlo", name[len(folder):], re.ASCII)):
                raise ValueError(f"Invalid imported mesh path: {name}")
            names.add(name)
    if not names:
        return
    roots = {name: sha(contained(PROJECT, name)) for name in sorted(names)}
    assets = inspect_models(inspector, list(roots))
    if assets is None:
        raise ValueError("Use a current PhlosionSceneEdit to inspect placed static meshes")
    for asset in assets:
        name = asset["path"]
        model = asset["cooked_model"]
        if model["prefab_kind"] != "Static Mesh" or not model.get("import_sources"):
            raise ValueError(f"Expected a Forge static import: {name}")
        dependencies = [dep["id"] for dep in model["dependencies"]]
        if sorted(Path(child).suffix for child in dependencies) != [".phanim", ".phmat", ".phmesh", ".phskel"]:
            raise ValueError(f"Incomplete static mesh resource graph: {name}")
        for child in dependencies:
            if not re.fullmatch(r"model(?:-[0-9a-f]{16})?\.ph(?:mesh|skel|mat|anim)", child):
                raise ValueError(f"Unexpected static mesh resource: {child}")
            relative = (Path(name).parent / child).as_posix()
            copy_file(stage, contained(PROJECT, relative), relative)
        copy_file(stage, contained(PROJECT, name), name, roots[name])
    for name in model_textures(assets):
        if not name.startswith(folder + "dependencies/ktx2/") or not name.endswith(".ktx2"):
            raise ValueError(f"Unexpected static mesh texture: {name}")
        copy_file(stage, contained(PROJECT, name), name)


def stage_native_models(stage, battle_scene, inspector):
    content = PROJECT / "content/phlosion"
    objects = (content / "objects").resolve()
    names = []
    for actor in read_json(battle_scene)["actors"]:
        name = actor.get("native_object")
        if name is None:
            continue
        expected = actor["native_sha256"]
        source = contained(PROJECT, name)
        if (not source.parent.is_relative_to(objects) or source.parent == objects or
                source.suffix != ".phlo" or not digest_text(expected)):
            raise ValueError(f"Invalid native battle model binding: {name}")
        copy_tree(stage, source.parent, source.parent.relative_to(PROJECT).as_posix())
        if sha(contained(stage, name)) != expected:
            raise ValueError(f"The native battle model differs from the scene binding: {name}")
        names.append(name)
    assets = inspect_models(inspector, names) if names else []
    textures = model_textures(assets) if assets is not None else None
    if textures is None:
        print(f"Staging {len(names)} native models with the shared texture directory")
        copy_tree(stage, content / "dependencies", "content/phlosion/dependencies")
    else:
        print(f"Staging {len(names)} native models with {len(textures)} verified material textures")
        for name in textures:
            copy_file(stage, contained(PROJECT, name), name)


def stage_runtime(stage, inputs):
    if sys.platform == "linux":
        directory = Path(inputs.get("CYBERPUNK_REVIEW_RUNTIME_DIR") or ".")
        if not directory.is_absolute() or not (directory / LINUX_RUNTIME_NAME).is_file():
            raise ValueError("Build CyberpunkStageEditorModules to prepare the Linux review runtime")
        copy_file(stage, directory / LINUX_RUNTIME_NAME, LINUX_RUNTIME_NAME)
        (stage / LINUX_RUNTIME_NAME).chmod(0o755)
        copy_tree(stage, directory / "shaders/vulkan", "shaders/vulkan", suffix=".spv")
    elif os.name == "nt":
        directory = Path(inputs["PHLOSION_BATTLE_POKEMON_PLUGIN"]).resolve(strict=True).parent
        copy_file(stage, directory / RUNTIME_NAME, RUNTIME_NAME)
        for source in directory.glob("*.dll"):
            if not source.name.startswith(".live-") and source.name not in ("CyberpunkEditorPlugin.dll", "PokemonModelPreviewPlugin.dll"):
                copy_file(stage, source, source.name)
        shaders = Path(inputs["PHLOSION_BATTLE_VFX_PLUGIN"]).resolve(strict=True).parents[1] / "phlosion-engine/generated/vulkan"
        copy_tree(stage, shaders, "shaders/vulkan", suffix=".spv")
    else:
        raise ValueError("Outskirt review export requires Windows or Linux")

    modules = {}
    for name in RUNTIME_MODULES:
        source = Path(inputs[name])
        if sys.platform == "linux":
            source = directory / source.name
        copy_file(stage, source, source.name)
        modules[name] = source.name
    return modules


def launcher(stage, paths, settings):
    linux = sys.platform == "linux"
    paths = {**paths, "PHLOSION_BATTLE_POKEMON_ROOT": "."}
    settings = {**settings, "PHLOSION_OUTSKIRT_LOCATION": "station",
                "PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE": "config/render/world_materials.json",
                "PHLOSION_EXPLORATION_API": "vulkan" if linux else "d3d12",
                "CYBERPUNK_GRAPHICS_SETTINGS_PATH": "review-graphics.json",
                "PHLOSION_BATTLE_AUDIO_OUTPUT": "1", "PHLOSION_WEATHER_AUDIO_OUTPUT": "1"}
    bindings = sorted({**settings, **paths}.items())
    for name, value in bindings:
        if not re.fullmatch(r"[A-Za-z0-9_. /-]+", value):
            raise ValueError(f"Unsupported review setting: {name}")
    unbound = ("PHLOSION_VULKAN_SHADER_DIR", "PHLOSION_OUTSKIRT_STORY_JSON", "PHLOSION_OUTSKIRT_INTERIOR_JSON",
               "PHLOSION_MODEL_PROBE_ROOT", "PHLOSION_EDITOR_LOCATIONS_JSON",
               "PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT", "PHLOSION_OUTSKIRT_WES_LOD_JSON",
               "PHLOSION_OUTSKIRT_WES_CLOTH_JSON", "PHLOSION_OUTSKIRT_WES_HAIR_WIND_JSON")
    if linux:
        lines = ["#!/bin/sh", "set -eu", 'cd -- "$(dirname -- "$0")"', "unset " + " ".join(unbound)]
        for name, value in bindings:
            prefix = "${PWD}/" if name in paths else ""
            lines.append(f'export {name}="{prefix}{value}"')
        lines.append(f'exec "./{LINUX_RUNTIME_NAME}" --case=outskirt-encounter "$@"')
        script = stage / LINUX_LAUNCHER
        script.write_text("\n".join(lines) + "\n", encoding="ascii")
        script.chmod(0o755)
        return
    lines = ["@echo off", "setlocal DisableDelayedExpansion", 'pushd "%~dp0" || exit /b 1',
             'set "PATH=%SystemRoot%\\System32;%SystemRoot%"', *(f'set "{name}="' for name in unbound)]
    for name, value in bindings:
        prefix = "%~dp0" if name in paths else ""
        lines.append(f'set "{name}={prefix}{value}"')
    lines += [f'".\\{RUNTIME_NAME}" --case=outskirt-encounter %*', 'set "result=%errorlevel%"',
              "popd", "exit /b %result%"]
    (stage / LAUNCHER).write_text("\n".join(lines) + "\n", encoding="ascii", newline="\r\n")


def stage_field_character(stage, inputs):
    model_key = "PHLOSION_OUTSKIRT_WES_GLB"
    lod_key = "PHLOSION_OUTSKIRT_WES_LOD_JSON"
    model = (PROJECT / inputs[model_key]).resolve(strict=True)
    relative = model.relative_to(PROJECT).as_posix()
    if not contained(stage, relative).is_file():
        # A custom review character must travel with every buffer and map it uses.
        expected = sha(model)
        with model.open("rb") as stream:
            header = stream.read(20)
            if len(header) != 20:
                raise ValueError(f"Expected a glTF binary for the review character: {model.name}")
            magic, version, total, size, kind = struct.unpack("<4sIII4s", header)
            if magic != b"glTF" or version != 2 or total != model.stat().st_size or size > total - 20 or kind != b"JSON":
                raise ValueError(f"Expected a glTF 2 binary for the review character: {model.name}")
            document = json.loads(stream.read(size))
        for resource in (*document.get("buffers", ()), *document.get("images", ())):
            uri = resource.get("uri")
            if uri and not uri.startswith("data:"):
                raise ValueError(f"Embed the review character's buffers and textures before exporting: {model.name}")
        relative = "assets/field-character/wes.glb"
        copy_file(stage, model, relative, expected)
    paths = {model_key: relative}
    if inputs.get(lod_key):
        lod = (PROJECT / inputs[lod_key]).resolve(strict=True)
        lod.relative_to(PROJECT)
        expected = sha(lod)
        if read_json(lod).get("schema") != "phlosion-gltf-lod-v1":
            raise ValueError(f"Expected a Phlosion character LOD profile: {lod.name}")
        lod_relative = "assets/field-character/lod.json"
        copy_file(stage, lod, lod_relative, expected)
        paths[lod_key] = lod_relative
    cloth_key = "PHLOSION_OUTSKIRT_WES_CLOTH_JSON"
    if inputs.get(cloth_key):
        cloth = (PROJECT / inputs[cloth_key]).resolve(strict=True)
        cloth.relative_to(PROJECT)
        expected = sha(cloth)
        profile = read_json(cloth)
        if profile.get("schema") != "phlosion-field-cloth-v1" or profile.get("model_sha256") != sha(model):
            raise ValueError(f"Field cloth profile does not match the staged GLB: {cloth.name}")
        cloth_relative = "assets/field-character/cloth.json"
        copy_file(stage, cloth, cloth_relative, expected)
        paths[cloth_key] = cloth_relative
    hair_key = "PHLOSION_OUTSKIRT_WES_HAIR_WIND_JSON"
    if inputs.get(hair_key):
        hair = (PROJECT / inputs[hair_key]).resolve(strict=True)
        hair.relative_to(PROJECT)
        profile = read_json(hair)
        if (profile.get("schema") not in {"phlosion-field-hair-wind-v1", "phlosion-field-hair-wind-v2",
                                   "phlosion-field-hair-wind-v3"}
                or profile.get("model_sha256") != sha(model)):
            raise ValueError(f"Hair wind profile does not match the staged GLB: {hair.name}")
        hair_relative = "assets/field-character/hair-wind.json"
        copy_file(stage, hair, hair_relative, sha(hair))
        paths[hair_key] = hair_relative
    return paths


def stage_review(stage, inputs, layout_bytes, pinned_checkout):
    if (inputs.get("PHLOSION_OUTSKIRT_LOCATION") != "station" or
            Path(inputs["PHLOSION_OUTSKIRT_ENCOUNTER_JSON"]).resolve() != contained(PROJECT, f"{STATION}/encounter.json")):
        raise ValueError("Export a prepared environment for the normal Outskirt Stand location")
    print("Staging the prepared station, runtime, and battle assets")
    project_paths = stage_runtime(stage, inputs)
    stage_publications(stage)
    copy_tree(stage, PROJECT / "config", "config")
    copy_tree(stage, PROJECT / "content/audio/weather", "content/audio/weather")
    copy_tree(stage, PROJECT / "content/audio/actors", "content/audio/actors")
    copy_tree(stage, PROJECT / ".phlosion/weather/rain-dance/v1", ".phlosion/weather/rain-dance/v1")
    copy_tree(stage, PROJECT / ".phlosion/materials", ".phlosion/materials")
    ball_descriptor = PROJECT / "config/assets/battle_pokeball.json"
    ball = read_json(ball_descriptor)
    ball_path = (ball_descriptor.parent / ball["model"]).resolve(strict=True)
    copy_file(stage, ball_path, ball_path.relative_to(PROJECT).as_posix(), ball["sha256"])
    stage_layout_imports(stage, json.loads(layout_bytes), inputs.get("CYBERPUNK_COOKED_ASSET_INSPECTOR"))
    contained(stage, STATION_LAYOUT).write_bytes(layout_bytes)

    project_paths.update(stage_field_character(stage, inputs))
    for name in CONTENT_PATHS:
        relative = (PROJECT / inputs[name]).resolve(strict=True).relative_to(PROJECT).as_posix()
        if not contained(stage, relative).exists():
            raise ValueError(f"The review is missing {name} at {relative}")
        project_paths[name] = relative
    for name, relative in (("PHLOSION_BATTLE_CAST_ROOT", "battle-cast"), ("PHLOSION_FIELD_UI_ROOT", "field-ui")):
        copy_tree(stage, Path(inputs[name]), relative)
        project_paths[name] = relative
    stage_native_models(stage, stage / project_paths["PHLOSION_BATTLE_SCENE_JSON"], inputs.get("CYBERPUNK_COOKED_ASSET_INSPECTOR"))
    stage_vfx(stage, Path(inputs["PHLOSION_VFX_LIBRARY_ROOT"]), stage / project_paths["PHLOSION_BATTLE_RULES_JSON"],
              pinned_checkout)
    project_paths["PHLOSION_VFX_LIBRARY_ROOT"] = "vfx"
    if inputs.get("PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT"):
        for character in ("wes", "willie"):
            require_file = contained(stage, f"config/characters/{character}.character.json")
            if not require_file.is_file():
                raise ValueError(f"Missing review character prefab: {require_file.name}")
        project_paths["PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT"] = "config/characters"
    verify_move_sequences(read_json(stage / project_paths["PHLOSION_BATTLE_RULES_JSON"]), stage / "vfx")
    launcher(stage, project_paths, {name: str(inputs[name]) for name in PRESENTATION_SETTINGS if inputs.get(name) is not None})


def inventory(stage):
    return {file.relative_to(stage).as_posix(): sha(file)
            for file in sorted(stage.rglob("*")) if file.is_file() and file.name != INVENTORY}


def editor_layout(inputs):
    locations = read_json(Path(inputs["PHLOSION_EDITOR_LOCATIONS_JSON"]))
    if locations["schema"] != "cyberpunk-editor-locations-v1":
        raise ValueError("The editor location catalog is invalid")
    encounter = Path(locations["locations"]["fixture/scene"]["encounter"])
    return encounter.parent / read_json(encounter)["layout"]


def export(output, inputs, layout, pinned_checkout=False):
    if output.exists() or output.is_symlink():
        raise FileExistsError(f"Choose a new review folder: {output}")
    output = output.resolve()
    layout_bytes = layout.read_bytes()
    if json.loads(layout_bytes).get("schema") != "cyberpunk-station-layout-v1":
        raise ValueError(f"Expected an Outskirt station layout: {layout}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".outskirt-review-", dir=output.parent) as temporary:
        stage = Path(temporary) / "build"
        stage.mkdir()
        stage_review(stage, inputs, layout_bytes, pinned_checkout)
        print("Writing the review file inventory")
        document = {"schema": "cyberpunk-outskirt-review-v1", "files": inventory(stage)}
        (stage / INVENTORY).write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")
        stage.rename(output)
    return len(document["files"])


def verify(directory):
    document = read_json(directory / INVENTORY)
    files = document["files"]
    shared = {STATION_LAYOUT, "shaders/vulkan/debug.vert.spv"}
    runtime_files = ({RUNTIME_NAME, LAUNCHER}, {LINUX_RUNTIME_NAME, LINUX_LAUNCHER})
    if (document.get("schema") != "cyberpunk-outskirt-review-v1" or not isinstance(files, dict) or
            not shared <= files.keys() or not any(names <= files.keys() for names in runtime_files)):
        raise ValueError("Invalid Outskirt review inventory")
    for name, digest in files.items():
        path = contained(directory, name)
        if not digest_text(digest) or not path.is_file() or sha(path) != digest:
            raise ValueError(f"Missing or changed review file: {name}")
    return len(files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    command = parser.add_subparsers(dest="command", required=True)
    create = command.add_parser("export")
    bindings = create.add_mutually_exclusive_group(required=True)
    bindings.add_argument("--environment", type=Path, help="Saved prepared bindings from the project launcher")
    bindings.add_argument("--editor-environment", action="store_true", help="Use the running editor's prepared environment")
    create.add_argument("--layout", type=Path, help="Optional saved station layout to include")
    create.add_argument("--output", type=Path, required=True, help="New folder for the review build")
    check = command.add_parser("verify")
    check.add_argument("directory", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "export":
            inputs = os.environ if args.editor_environment else read_json(args.environment)
            layout = args.layout or (editor_layout(inputs) if args.editor_environment else PROJECT / STATION_LAYOUT)
            files = export(args.output, inputs, layout, pinned_checkout=args.editor_environment)
            print(f"Exported {files} files to {args.output.resolve()}")
        else:
            files = verify(args.directory.resolve())
            print(f"Verified {files} review files")
    except (OSError, ValueError, KeyError, subprocess.TimeoutExpired, tarfile.TarError) as error:
        parser.exit(1, f"Outskirt review: {error}\n")
