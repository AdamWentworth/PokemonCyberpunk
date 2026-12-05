"""Open the prepared Cyberpunk Qt project on Linux."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


PROJECT = Path(__file__).resolve().parents[1]


def input_root(name, default):
    return Path(os.environ.get(name) or default).expanduser().resolve()


def write_json(path, value):
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=path.parent, delete=False) as stream:
        temporary = Path(stream.name)
        try:
            json.dump(value, stream, indent=2, default=str)
            stream.write("\n")
            stream.close()
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)


def project_environment(configuration, *, catalog=None, editor=None):
    publication = PROJECT / ".phlosion"
    staged = publication / "editor" / configuration
    depot = publication / "colosseum-runtime/v1"
    station = publication / "outskirt-station/v1"
    layout = json.loads(Path(__file__).with_name("editor_content_paths.json").read_text(encoding="utf-8"))
    paths = {**{key: PROJECT / value for key, value in layout["project"].items()},
             **{key: depot / value for key, value in layout["depot"].items()},
             "ProjectRoot": PROJECT,
             "CastRoot": input_root("PHLOSION_BATTLE_CAST_ROOT", publication / "battle-cast"),
             "FieldUiRoot": input_root("PHLOSION_FIELD_UI_ROOT", publication / "field-ui"),
             "VfxLibraryRoot": input_root("PHLOSION_VFX_LIBRARY_ROOT", PROJECT / "../../VFX/VFXLibrary"),
             "GamePlugin": staged / "CyberpunkBattleVfx.so"}
    station_location = {
        "environment": station / "station.glb", "battle": station / "station.glb",
        "encounter": station / "encounter.json", "profile": station / "profile.json",
    }
    reference_location = {
        "environment": paths["Outdoor"], "battle": paths["Field"], "encounter": paths["EncounterScene"],
        "story": paths["StoryScene"], "story_root": paths["StoryRoot"],
        "interior": paths["InteriorScene"], "interior_root": paths["InteriorRoot"],
    }
    modules = ("libCyberpunkEditorPlugin.so", "libPokemonModelPreviewPlugin.so", "PokemonModelRuntime.so",
               "CyberpunkBattleVfx.so", "CyberpunkBattleRules.so")
    missing = [str(staged / name) for name in modules if not (staged / name).is_file()]
    if missing:
        raise ValueError("Build the CyberpunkStageEditorModules target for this configuration. Missing modules:\n"
                         + "\n".join(missing))
    ball_manifest = PROJECT / "config/assets/battle_pokeball.json"
    arrival_model = ball_manifest.parent / json.loads(ball_manifest.read_text(encoding="utf-8"))["model"]
    required = {*station_location.values(), *reference_location.values(),
                *(paths[key] for key in layout["battle"].values()), paths["FieldUiRoot"], arrival_model}
    missing = sorted(str(path.resolve()) for path in required if not path.exists())
    if missing:
        raise ValueError("Restore the prepared assets and set the content roots in docs/DEPENDENCIES.md. Missing inputs:\n"
                         + "\n".join(missing))

    locations = {"schema": "cyberpunk-editor-locations-v1",
                 "locations": {"fixture/scene": station_location, "outskirt/colosseum": reference_location}}
    catalog = catalog or staged / "outskirt-locations.json"
    write_json(catalog, locations)

    paths.update(Outdoor=station_location["environment"], Field=station_location["battle"],
                 EncounterScene=station_location["encounter"])
    defaults = {
        "PHLOSION_WORLD_ENVIRONMENT": "cycle", "PHLOSION_WORLD_WEATHER": "cycle",
        "PHLOSION_RAIN_PRESET": "cycle", "PHLOSION_RAIN_STYLE": "hybrid-experiment",
        "PHLOSION_WEATHER_AUDIO_STYLE": "cp2077",
    }
    environment = {name: os.environ.get(name, default) for name, default in defaults.items()}
    bindings = {name: paths[key] for name, key in layout["battle"].items()}
    review_runtime = staged / "review-runtime"
    bindings.update(
        CYBERPUNK_REVIEW_RUNTIME_DIR=review_runtime,
        CYBERPUNK_REVIEW_EXPORTER=sys.executable if (review_runtime / "CyberpunkRuntime").is_file() else "",
        PHLOSION_EDITOR_LOCATIONS_JSON=catalog,
        PHLOSION_BATTLE_RULES_PLUGIN=staged / "CyberpunkBattleRules.so",
        PHLOSION_BATTLE_RULES_JSON=paths["RulesConfig"],
        PHLOSION_BATTLE_POKEMON_PLUGIN=staged / "PokemonModelRuntime.so",
        PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE="config/render/world_materials.json",
        PHLOSION_OUTDOOR_PROFILE_JSON=station_location["profile"],
        PHLOSION_COLOSSEUM_MODEL_ROOT=paths["GcCastRoot"],
        PHLOSION_FIELD_PROFILE_JSON=PROJECT / "config/scenes/outskirt_field_menu.json",
        PHLOSION_FIELD_UI_ROOT=paths["FieldUiRoot"],
        PHLOSION_EXPLORATION_CASE="outskirt-encounter",
        PHLOSION_OUTSKIRT_LOCATION="station",
        PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT=PROJECT / "config/characters",
    )
    if editor is not None:
        for directory in (editor.parent, editor.parent.parent):
            inspector = directory / "PhlosionSceneEdit"
            if inspector.is_file() and os.access(inspector, os.X_OK):
                bindings["CYBERPUNK_COOKED_ASSET_INSPECTOR"] = inspector
                break
    environment.update({name: str(value) for name, value in bindings.items()})
    return environment


def launch_environment(configuration, editor=None):
    return {**os.environ, **project_environment(configuration, editor=editor)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor-executable", type=Path)
    parser.add_argument("--configuration", choices=("", "Debug", "RelWithDebInfo", "Release", "MinSizeRel"), required=True)
    parser.add_argument("--state-directory", type=Path)
    parser.add_argument("--projects-directory", type=Path)
    parser.add_argument("--export-environment", type=Path, help="Save the prepared project bindings without launching Qt")
    parser.add_argument("--foreground", action="store_true", help="Print editor output and return its exit code")
    parser.add_argument("--scene-view", action="store_true", help="Open the Scene viewport and wait for Play")
    args = parser.parse_args()
    if args.export_environment:
        if args.editor_executable or args.state_directory or args.projects_directory or args.foreground or args.scene_view:
            parser.error("--export-environment prepares the project without launching Qt.")
        try:
            destination = args.export_environment.resolve()
            destination.parent.mkdir(parents=True, exist_ok=True)
            environment = project_environment(args.configuration, catalog=destination.with_suffix(".locations.json"))
            environment.update(PHLOSION_BATTLE_AUDIO_OUTPUT="0", PHLOSION_WEATHER_AUDIO_OUTPUT="0")
            write_json(destination, environment)
            print(f"Prepared project environment saved to {destination}")
            return 0
        except (OSError, ValueError) as error:
            parser.exit(1, f"Could not prepare the Cyberpunk environment. {error}\n")
    if not args.editor_executable or not args.state_directory:
        parser.error("Launching Qt requires --editor-executable and --state-directory.")
    editor = args.editor_executable.resolve()
    state = args.state_directory.resolve()
    if not editor.is_file() or not os.access(editor, os.X_OK):
        parser.error(f"Cannot execute the Qt editor at {editor}")

    try:
        environment = launch_environment(args.configuration, editor)
        command = [str(editor), f"--project={PROJECT / 'phlosion.project.json'}", "--show-open-error",
                   f"--state-directory={state}", "--game-aspect=16:9"]
        if not args.scene_view:
            command.append("--play-game-preview")
        if args.projects_directory:
            command.append(f"--projects-directory={args.projects_directory.resolve()}")
        if args.foreground:
            return subprocess.run(command, cwd=PROJECT, env=environment, check=False).returncode
        state.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(dir=state, prefix="cyberpunk-launch-", suffix=".log", delete=False) as log:
            subprocess.Popen(command, cwd=PROJECT, env=environment, stdin=subprocess.DEVNULL,
                             stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        return 0
    except (OSError, ValueError) as error:
        parser.exit(1, f"Could not prepare the Cyberpunk editor. {error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
