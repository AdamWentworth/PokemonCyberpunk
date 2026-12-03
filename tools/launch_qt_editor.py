"""Open the prepared Cyberpunk Qt project on Linux."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile


PROJECT = Path(__file__).resolve().parents[1]


def input_root(name, default):
    return Path(os.environ.get(name) or default).expanduser().resolve()


def launch_environment(configuration):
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
    catalog = staged / "outskirt-locations.json"
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=staged, delete=False) as stream:
        temporary = Path(stream.name)
        try:
            json.dump(locations, stream, default=str)
            stream.close()
            temporary.replace(catalog)
        finally:
            temporary.unlink(missing_ok=True)

    paths.update(Outdoor=station_location["environment"], Field=station_location["battle"],
                 EncounterScene=station_location["encounter"])
    environment = os.environ.copy()
    for name, default in {
        "PHLOSION_WORLD_ENVIRONMENT": "cycle", "PHLOSION_WORLD_WEATHER": "cycle",
        "PHLOSION_RAIN_PRESET": "cycle", "PHLOSION_RAIN_STYLE": "hybrid-experiment",
        "PHLOSION_WEATHER_AUDIO_STYLE": "cp2077",
    }.items():
        environment.setdefault(name, default)
    bindings = {name: paths[key] for name, key in layout["battle"].items()}
    bindings.update(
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
    )
    environment.update({name: str(value) for name, value in bindings.items()})
    return environment


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor-executable", type=Path, required=True)
    parser.add_argument("--configuration", choices=("", "Debug", "RelWithDebInfo", "Release", "MinSizeRel"), required=True)
    parser.add_argument("--state-directory", type=Path, required=True)
    parser.add_argument("--projects-directory", type=Path)
    parser.add_argument("--foreground", action="store_true", help="Print editor output and return its exit code")
    args = parser.parse_args()
    editor = args.editor_executable.resolve()
    state = args.state_directory.resolve()
    if not editor.is_file() or not os.access(editor, os.X_OK):
        parser.error(f"Cannot execute the Qt editor at {editor}")

    try:
        environment = launch_environment(args.configuration)
        command = [str(editor), f"--project={PROJECT / 'phlosion.project.json'}", "--show-open-error",
                   f"--state-directory={state}", "--play-game-preview", "--game-aspect=16:9"]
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
