"""Capture and verify the Colosseum reference battle opening on Linux."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

from launch_qt_editor import PROJECT, launch_environment
from project_renderers import APIS, REFERENCE_API
from verify_battle_arrival import ASPECTS, BALL, CASES, HOSTS, verify


def file_hash(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def reference_environment(configuration: str, quality: str) -> dict[str, str]:
    env = launch_environment(configuration)
    locations = json.loads(Path(env.pop("PHLOSION_EDITOR_LOCATIONS_JSON")).read_text(encoding="utf-8"))
    reference = locations["locations"]["outskirt/colosseum"]
    for field in ("OUTDOOR_PROFILE_JSON", "OUTSKIRT_STORY_JSON", "OUTSKIRT_STORY_ROOT",
                  "OUTSKIRT_INTERIOR_JSON", "OUTSKIRT_INTERIOR_ROOT"):
        env.pop("PHLOSION_" + field, None)
    env.update(PHLOSION_OUTSKIRT_ENVIRONMENT_GLB=reference["environment"],
               PHLOSION_OUTSKIRT_BATTLE_GLB=reference["battle"], PHLOSION_OUTSKIRT_ENCOUNTER_JSON=reference["encounter"],
               PHLOSION_WORLD_ENVIRONMENT="legacy", PHLOSION_WORLD_WEATHER="clear",
               PHLOSION_OUTSKIRT_LOCATION="colosseum", PHLOSION_EXPLORATION_AUTOMATION="1",
               PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY="0",
               PHLOSION_BATTLE_SKIP_ARRIVAL="0", PHLOSION_BATTLE_AUDIO_OUTPUT="0", PHLOSION_WEATHER_AUDIO_OUTPUT="0",
               CYBERPUNK_GRAPHICS_QUALITY=quality, SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS="1")
    return env


def capture(case_dir: Path, aspect: str, api: str, host: str, frame: int, tick: int, replay: Path,
            runtime: Path, editor: Path, env: dict[str, str], timeout: int) -> None:
    width, height = ASPECTS[aspect]
    path = case_dir / f"{aspect}-resolving-{api}-{host}"
    rendered_frame = frame + (host == "editor")
    common = ["--hidden", f"--frames={rendered_frame + 1}", f"--input-replay={replay}"]
    if host == "runtime":
        command = [str(runtime), f"--api={api}", "--case=outskirt-encounter",
                   f"--width={width}", f"--height={height}", f"--handshake={path.with_suffix('.json')}"]
    else:
        command = [str(editor), f"--project={PROJECT / 'phlosion.project.json'}", f"--renderer={api}",
                   f"--viewport-size={width}x{height}", f"--game-aspect={aspect.replace('x', ':')}",
                   "--game-preview=exploration", "--play-game-preview", "--fixed-delta=0.016666667",
                   f"--state-directory={case_dir / 'settings'}"]
    inputs = dict(env, PHLOSION_EXPLORATION_API=api, PHLOSION_EXPLORATION_HANDSHAKE=str(path.with_suffix(".json")),
                  PHLOSION_BACKEND_SCREENSHOT_PATH=str(path.with_suffix(".png")),
                  PHLOSION_BACKEND_SCREENSHOT_FRAME=str(rendered_frame),
                  PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL=str(max(0, tick - 8)))
    log = path.with_suffix(".log")
    with log.open("wb") as output:
        result = subprocess.run([*command, *common], cwd=PROJECT, env=inputs, stdout=output,
                                stderr=subprocess.STDOUT, timeout=timeout)
    if result.returncode or not all(path.with_suffix(suffix).is_file() for suffix in (".json", ".png")):
        raise RuntimeError(f"{path.name} failed to capture (exit {result.returncode}). See {log}")
    print(f"Captured {case_dir.name} {path.name} at frame {rendered_frame}", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--configuration", default="RelWithDebInfo", choices=("Debug", "RelWithDebInfo", "Release"))
    parser.add_argument("--quality", default="medium", choices=("low", "medium", "high", "ultra"))
    parser.add_argument("--aspect", default="16x9", choices=ASPECTS)
    parser.add_argument("--cases", nargs="+", choices=CASES, default=("enemy-open",))
    parser.add_argument("--probe", action="store_true", help="Capture the reference runtime only")
    parser.add_argument("--timeout", type=int, default=2100, help="Limit per native capture in seconds")
    args = parser.parse_args()
    if args.timeout < 1:
        parser.error("Set a positive capture timeout.")
    editor = args.editor.resolve(strict=True)
    stage = PROJECT / ".phlosion/editor" / args.configuration
    runtime = stage / "CyberpunkRuntime"
    for path in (editor, runtime):
        if not path.is_file() or not os.access(path, os.X_OK):
            parser.error(f"Cannot execute the staged renderer host at {path}")
    env = reference_environment(args.configuration, args.quality)
    ball = PROJECT / "config/assets" / BALL["model"]
    if file_hash(ball) != BALL["sha256"]:
        parser.error("The battle ball differs from the pinned publication.")
    output = args.output.resolve()
    output.mkdir(parents=True)
    replay = PROJECT / "tests/outskirt_encounter_replay.json"
    vfx_root = Path(env["PHLOSION_VFX_LIBRARY_ROOT"])
    release = vfx_root / "effects/colosseum/pokemon-sendout/poke-ball"
    env["CYBERPUNK_GRAPHICS_SETTINGS_PATH"] = str(output / "graphics.json")
    binaries = {path: file_hash(path) for path in (
        editor, runtime, stage / "libCyberpunkEditorPlugin.so", stage / "PokemonModelRuntime.so",
        stage / "CyberpunkBattleRules.so", stage / "CyberpunkBattleVfx.so")}
    manifest = {"configuration": args.configuration, "quality": args.quality, "location": "colosseum",
                "environment": "legacy", "weather": "clear",
                "binaries": {str(path): digest for path, digest in binaries.items()},
                "ball_model": BALL, "camera_recipe": file_hash(PROJECT / "config/scenes/outskirt_battle_opening.json"),
                "release_effects": {side: file_hash(release / f"double-{side}-native.vfx.json")
                                    for side in ("player", "enemy")}}
    for name in args.cases:
        case = CASES[name]
        case_dir = output / name
        case_dir.mkdir()
        matrix = case.get("matrix") and not args.probe
        (case_dir / "manifest.json").write_text(json.dumps({**manifest, "case": name,
            "editor_host": "qt" if matrix else "runtime-only"}, indent=2) + "\n", encoding="utf-8")
        case_replay = replay
        if case.get("exit") or case.get("reset"):
            document = json.loads(replay.read_text(encoding="utf-8"))
            key, frame = ("Escape", 1500) if case.get("exit") else ("R", 700)
            document["events"].extend({"frame": frame + offset, "type": "key", "key": key, "down": offset == 0}
                                      for offset in range(2))
            case_replay = case_dir / "replay.json"
            case_replay.write_text(json.dumps(document), encoding="utf-8")
        for api in APIS if matrix else (REFERENCE_API,):
            for host in HOSTS if matrix else ("runtime",):
                capture(case_dir, args.aspect, api, host, case.get("frame", case["tick"] + 45), case["tick"],
                        case_replay, runtime, editor, env, args.timeout)
    changed = [str(path) for path, digest in binaries.items() if file_hash(path) != digest]
    if changed:
        raise RuntimeError("Host binaries changed during capture: " + ", ".join(changed))
    verify(output, args.cases, args.probe, args.aspect, vfx_root=vfx_root)


if __name__ == "__main__":
    main()
