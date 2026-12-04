"""Render Content Browser thumbnails from the prepared PokemonCyberpunk project."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from PIL import Image, ImageChops, ImageOps


PROJECT = Path(__file__).resolve().parents[1]
WINDOWS_EDITOR = (
    PROJECT.parent.parent / "Phlosion/PhlosionEngine/build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe"
)
EFFECT_TIMES = {
    "bite-attack": .40,
    "bite-damage": .55,
    "confusion-attack": .83,
    "confusion-damage": .50,
    "growl-attack": .50,
    "helping-hand-attack": .70,
    "helping-hand-special": 1.0,
    "moonlight": 2.0,
    "morning-sun": 2.0,
    "quick-attack-damage": .066,
    "reflect": 1.0,
    "swift-attack": .80,
    "swift-combined": 1.70,
    "swift-damage": .50,
    "tackle-damage": .24,
    "tail-whip-attack": .40,
}
COLOSSEUM_CAST = (
    "espeon", "espeon-shiny", "poochyena", "poochyena-shiny", "umbreon", "umbreon-shiny",
    "wes", "willie", "zigzagoon", "zigzagoon-shiny",
)
FEATURED_SPECIES = {
    *range(1, 10), 25, 26, 94, *range(133, 137), 150, 151, 196, 197,
    *range(261, 265), 470, 471, 700,
}


def catalog(shared):
    assets = {f"vfx/{name}": time for name, time in EFFECT_TIMES.items()}
    assets.update({f"colosseum/{name}": .70 for name in COLOSSEUM_CAST})
    for mount in ("phlosion", "autochess"):
        if mount == "autochess" and shared == "none":
            continue
        for package in sorted((PROJECT / "content" / mount / "objects").glob("*/*.phlo")):
            match = re.fullmatch(r"(\d{4})_.+", package.stem)
            if not match:
                continue
            if mount == "autochess" and shared == "featured" and int(match[1]) not in FEATURED_SPECIES:
                continue
            assets[package.relative_to(PROJECT).as_posix()] = .5
    return assets


def colosseum_model(asset, environment):
    name = asset.removeprefix("colosseum/")
    species = name.removesuffix("-shiny")
    suffix = "_shiny" if species != name else ""
    return Path(environment.get("PHLOSION_COLOSSEUM_MODEL_ROOT", "")) / species / "output" / f"{species}{suffix}_engine.glb"


def fit_image(source):
    with Image.open(source) as captured:
        image = captured.convert("RGB")
    # The capture has a flat backdrop. Crop to the rendered subject with room for soft glows.
    width, height = image.size
    corners = [image.getpixel((x, y)) for x in (0, width - 1) for y in (0, height - 1)]
    background = Counter(corners).most_common(1)[0][0]
    red, green, blue = ImageChops.difference(image, Image.new("RGB", image.size, background)).split()
    difference = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    mask = difference.point(lambda value: 255 if value > 11 else 0)
    bounds = mask.getbbox()
    if bounds is None or mask.histogram()[255] < 60:
        raise ValueError("Capture does not contain a visible subject")
    left, top, right, bottom = bounds
    padding = max(4, round(max(right - left, bottom - top) * .065))
    crop = image.crop((
        max(0, left - padding), max(0, top - padding),
        min(width, right + padding), min(height, bottom + padding),
    ))
    subject = ImageOps.contain(crop, (148, 148), Image.Resampling.LANCZOS)
    thumbnail = Image.new("RGB", (160, 160), background)
    thumbnail.paste(subject, ((160 - subject.width) // 2, (160 - subject.height) // 2))
    return thumbnail


def capture(editor, renderer, environment, output, evidence, asset, time):
    case = evidence.joinpath(*asset.split("/"))
    case.mkdir(parents=True, exist_ok=True)
    source = case / "capture.png"
    metrics = case / "metrics.json"
    log = case / "editor.log"
    arguments = [
        str(editor), f"--project={PROJECT / 'phlosion.project.json'}", f"--renderer={renderer}",
        "--hidden", "--frames=3", "--viewport-size=320x320", f"--asset-preview={asset}",
        f"--asset-preview-time={time}", "--capture-viewport-frame=2", f"--capture-viewport={source}",
        f"--metrics-output={metrics}", f"--state-directory={case / 'state'}",
    ]
    effect = asset.startswith("vfx/")
    if not effect:
        arguments.extend(("--asset-preview-yaw=24", "--asset-preview-elevation=12"))
    with log.open("wb") as stream:
        result = subprocess.run(
            arguments, cwd=PROJECT, env=environment, stdout=stream, stderr=subprocess.STDOUT,
            timeout=90, creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )
    if result.returncode:
        raise RuntimeError(f"Editor exited {result.returncode}. See {log}")
    observed = json.loads(metrics.read_text(encoding="utf-8"))
    preview = observed["asset_preview"]
    if observed["renderer"]["backend"] != renderer:
        raise ValueError(f"Capture used a different renderer. See {metrics}")
    if preview["id"] != asset or not preview["ready"] or abs(preview["animation_time_seconds"] - time) > .002:
        raise ValueError(f"Unexpected asset or pose. See {metrics}")
    if effect and not preview["active_element_count"]:
        raise ValueError(f"Effect has no visible elements at {time}s. See {metrics}")
    if not effect and (not preview["vertex_count"] or not preview["texture_count"]):
        raise ValueError(f"Model preview has no textured geometry. See {metrics}")

    thumbnail = fit_image(source)
    destination = output / f"{asset}.png"
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as stream:
        pending = Path(stream.name)
    try:
        thumbnail.save(pending, format="PNG", optimize=True)
        pending.replace(destination)
    finally:
        pending.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--environment", type=Path, required=True, help="Launch-Editor.ps1 prepared environment JSON")
    parser.add_argument("--editor", type=Path, default=WINDOWS_EDITOR, help="Path to PhlosionQtEditor")
    parser.add_argument("--renderer", choices=("d3d12", "vulkan"), default="d3d12" if os.name == "nt" else "vulkan")
    parser.add_argument("--output", type=Path, default=PROJECT / "content/thumbnails")
    parser.add_argument("--shared", choices=("none", "featured", "all"), default="featured")
    parser.add_argument("--asset", action="append", help="Capture only this catalog ID. May be repeated.")
    parser.add_argument("--skip-existing", action="store_true", help="Resume a batch without replacing existing images.")
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=2)
    args = parser.parse_args()
    editor = args.editor.resolve()
    if not editor.is_file():
        parser.error(f"Qt editor is missing: {editor}")

    assets = catalog(args.shared)
    if args.asset:
        unknown = set(args.asset) - assets.keys()
        if unknown:
            parser.error("Unknown catalog IDs: " + ", ".join(sorted(unknown)))
        assets = {asset: assets[asset] for asset in args.asset}
    environment = dict(os.environ)
    for key, value in json.loads(args.environment.read_text(encoding="utf-8-sig")).items():
        if value is None:
            environment.pop(key, None)
        else:
            environment[key] = str(value)
    environment.update(
        PHLOSION_EXPLORATION_CASE="walk", PHLOSION_ASSET_PREVIEW_HIDE_GRID="1",
        PHLOSION_BATTLE_AUDIO_OUTPUT="0", PHLOSION_WEATHER_AUDIO_OUTPUT="0",
    )
    for key in ("PHLOSION_BACKEND_SCREENSHOT_PATH", "PHLOSION_EDITOR_LOCATION_TRACE", "PHLOSION_EXPLORATION_TRACE"):
        environment.pop(key, None)
    for asset in tuple(assets):
        if asset.startswith("colosseum/") and not colosseum_model(asset, environment).is_file():
            if args.asset:
                parser.error(f"Missing prepared model for {asset}: {colosseum_model(asset, environment)}")
            print(f"SKIP {asset}: the prepared package has no preview model", flush=True)
            del assets[asset]
        elif args.skip_existing and (args.output / f"{asset}.png").is_file():
            del assets[asset]
    evidence_root = PROJECT / ".phlosion/agent-work/rendered-thumbnails"
    evidence_root.mkdir(parents=True, exist_ok=True)
    evidence = Path(tempfile.mkdtemp(prefix=f"{args.renderer}-", dir=evidence_root))
    print(f"Capturing {len(assets)} thumbnails. Evidence in {evidence}", flush=True)
    failures = 0
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        output = args.output.resolve()
        runs = {
            pool.submit(capture, editor, args.renderer, environment, output, evidence, asset, time): asset
            for asset, time in assets.items()
        }
        for run in as_completed(runs):
            asset = runs[run]
            try:
                run.result()
                print(f"PASS {asset}", flush=True)
            except (OSError, ValueError, RuntimeError, KeyError, subprocess.TimeoutExpired) as error:
                failures += 1
                print(f"FAIL {asset}: {error}", flush=True)
    print(f"Published {len(assets) - failures}/{len(assets)} thumbnails", flush=True)
    return int(failures != 0)


if __name__ == "__main__":
    sys.exit(main())
