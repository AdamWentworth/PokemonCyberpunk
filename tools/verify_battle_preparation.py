"""Check that Qt Scene can open before it needs the battle VFX plugin."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from PIL import Image


PROJECT = Path(__file__).resolve().parents[1]


def verify(args, api, bindings, output):
    images = {}
    cases = (("eager", "Scene"), ("deferred", "Scene"), ("missing", "Scene"),
             ("missing", "Game"), ("eager", "Game"), ("deferred", "Game"))
    for mode, view in cases:
        base = output / f"{api}-{view.lower()}-{mode}"
        png, report = base.with_suffix(".png"), base.with_suffix(".json")
        overrides = {
            **bindings, "CYBERPUNK_GRAPHICS_QUALITY": args.quality, "PHLOSION_WORLD_ENVIRONMENT": "noon",
            "PHLOSION_WORLD_WEATHER": "clear", "PHLOSION_EDITOR_LOAD_TIMINGS": "1",
            "PHLOSION_BATTLE_AUDIO_OUTPUT": "0", "PHLOSION_WEATHER_AUDIO_OUTPUT": "0",
            "PHLOSION_CYBERPUNK_EAGER_BATTLE_PREPARATION": "1" if mode == "eager" else "0",
        }
        missing_plugin = "missing-battle-vfx" + (".dll" if sys.platform == "win32" else ".so")
        if mode == "missing":
            overrides["PHLOSION_BATTLE_VFX_PLUGIN"] = str(output / missing_plugin)
        env = dict(os.environ)
        for name, value in overrides.items():
            if value is None:
                env.pop(name, None)
            else:
                env[name] = value
        command = [str(args.editor), f"--project={PROJECT / 'phlosion.project.json'}", "--scene=fixture/scene",
                   f"--renderer={api}", "--hidden", "--viewport-size=832x468",
                   "--frames=10", "--fixed-delta=0.016666667", "--capture-viewport-frame=8",
                   f"--capture-viewport={png}", f"--metrics-output={report}", f"--state-directory={base}-profile"]
        if view == "Game":
            command += ["--game-preview=exploration", "--play-game-preview"]
        print(f"Verifying {api} {view} with {mode} battle preparation", flush=True)
        log = base.with_suffix(".log")
        with log.open("wb") as stream:
            result = subprocess.run(command, env=env, cwd=PROJECT, stdout=stream, stderr=subprocess.STDOUT,
                                    timeout=args.timeout, check=False)
        diagnostic = log.read_text(encoding="utf-8", errors="replace")
        if mode == "missing" and view == "Game":
            assert result.returncode != 0 and "Could not prepare the battle." in diagnostic, log
            assert missing_plugin in diagnostic and not png.exists(), log
            continue
        assert result.returncode == 0, log
        metrics = json.loads(report.read_text(encoding="utf-8"))
        assert metrics["startup"]["first_present"]["view"] == view and metrics["renderer"]["backend"] == api, report
        assert ("Game preparation timing" in diagnostic) == (mode == "deferred" and view == "Game"), log
        with Image.open(png) as image:
            assert image.size == (832, 468), png
            images[view, mode] = image.convert("RGBA").tobytes()

    for view, mode in (("Scene", "deferred"), ("Scene", "missing"), ("Game", "deferred")):
        assert images[view, "eager"] == images[view, mode], (api, view, mode)
    return {"renderer": api, "matching_image_pairs": 3, "scene_open_with_missing_vfx": True,
            "play_error_for_missing_vfx": True, "valid_game_capture": True}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--editor", type=Path, required=True)
    parser.add_argument("--environment", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--renderer", choices=("d3d12", "vulkan"), action="append", required=True)
    parser.add_argument("--quality", choices=("low", "medium", "high", "ultra"), default="medium")
    parser.add_argument("--timeout", type=float, default=150)
    args = parser.parse_args()
    if not 0 < args.timeout <= 900:
        parser.error("--timeout must be greater than zero and at most 900 seconds.")
    args.editor = args.editor.resolve(strict=True)
    bindings = json.loads(args.environment.read_text(encoding="utf-8-sig"))
    output = args.output.resolve()
    output.mkdir(parents=True)
    results = []
    for renderer in dict.fromkeys(args.renderer):
        results.append(verify(args, renderer, bindings, output))
        (output / "report.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(f"Verified Scene and Game preparation. See {output}")


if __name__ == "__main__":
    main()
