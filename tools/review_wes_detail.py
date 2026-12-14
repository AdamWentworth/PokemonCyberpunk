"""Compare distance and projected hair detail on a prepared station character."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

PROJECT = Path(__file__).resolve().parents[1]
ENGINE = PROJECT.parents[1] / "Phlosion/PhlosionEngine"
VIEWS = {"shelf": (12.47, 1.104, 1.90), "cooler": (14.95, 1.104, -2.68)}
FILES = ("wes.glb", "lod.json", "cloth.json", "hair-wind.json")


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write(path, data):
    path.write_text(json.dumps(data, indent=2, allow_nan=False) + "\n", encoding="utf-8")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(doc, lod, hair):
    """Count each attached draw once. The GLB can also retain unsplit source meshes."""
    groups = lod["groups"]
    if lod["schema"] != "phlosion-gltf-lod-v1" or "reference_view" in lod or not 1 <= len(groups) <= 128:
        raise ValueError("Expected a distance-based character LOD profile")
    pairs = [tuple(group["nodes"]) for group in groups]
    names = {name for pair in pairs for name in pair}
    if (len(names) != 2 * len(groups) or any(len(pair) != 2 for pair in pairs) or
            any(not isinstance(name, str) or not name for name in names)):
        raise ValueError("Expected distinct pairs of close and gameplay draws")
    if sorted(pairs) != sorted(tuple(bank["draws"]) for bank in hair["banks"]):
        raise ValueError("Hair banks and detail pairs disagree")
    anchor = groups[0].get("anchor")
    for group in groups:
        distances = group["distances"]
        if (not isinstance(anchor, str) or not anchor or anchor in names or group.get("anchor") != anchor or
                len(distances) != 1 or not math.isfinite(distances[0]) or distances[0] <= 0 or
                group.get("preserve_motion_history") is not True):
            raise ValueError("Each pair needs the same head anchor, a positive switch and motion history")
    by_name = {}
    body = 0
    pending = list(doc["scenes"][doc.get("scene", 0)]["nodes"])
    visited = set()
    while pending:
        index = pending.pop()
        if index in visited or not 0 <= index < len(doc["nodes"]):
            raise ValueError("Invalid scene hierarchy")
        visited.add(index)
        node = doc["nodes"][index]
        pending.extend(node.get("children", []))
        name = node.get("name")
        if name == anchor or name in names:
            if name in by_name:
                raise ValueError(f"Ambiguous character node {name}")
            by_name[name] = 0
        if "mesh" not in node:
            continue
        if not 0 <= node["mesh"] < len(doc["meshes"]):
            raise ValueError(f"Invalid mesh on {name}")
        count = 0
        for primitive in doc["meshes"][node["mesh"]]["primitives"]:
            if not 0 <= primitive.get("indices", -1) < len(doc["accessors"]):
                raise ValueError(f"Missing index accessor on {name}")
            indices = doc["accessors"][primitive["indices"]]["count"]
            if primitive.get("mode", 4) != 4 or indices <= 0 or indices % 3:
                raise ValueError(f"Expected indexed triangles on {name}")
            count += indices // 3
        if name in names:
            by_name[name] = count
        else:
            body += count
    if anchor not in by_name or not all(by_name.get(name) for name in names):
        raise ValueError("Missing head anchor or hair geometry")
    close, gameplay = [sum(by_name[pair[i]] for pair in pairs) for i in (0, 1)]
    if gameplay >= close:
        raise ValueError("The gameplay level does not reduce hair geometry")
    return dict(anchor=anchor, pairs=len(pairs), ribbons=sum(len(b["feathers"]) for b in hair["banks"]),
                non_hair=body, close_hair=close, gameplay_hair=gameplay,
                close_total=body + close, gameplay_total=body + gameplay)


def prepare(source, output, height, fov):
    if height <= 0 or not 0 < fov < 180:
        raise ValueError("Invalid reference height or vertical field of view")
    if source.is_dir():
        files = [source / name for name in FILES]
    else:
        files = [source, *(source.with_suffix(ext) for ext in (".lod.json", ".cloth.json", ".hair.json"))]
    model, detail, cloth, wind = files
    hashes = {key: digest(path) for key, path in zip(FILES, files, strict=True)}
    if detail.stat().st_size > 65536:
        raise ValueError("Detail profile exceeds the loader limit")
    lod, coat, hair = map(read, (detail, cloth, wind))
    for data, schema in ((coat, "phlosion-field-cloth-v1"), (hair, "phlosion-field-hair-wind-v3")):
        if data["schema"] != schema or data["model_sha256"] != hashes["wes.glb"]:
            raise ValueError(f"{schema} does not match the supplied model")
    with model.open("rb") as stream:
        magic, version, size, length, tag = struct.unpack("<4sIII4s", stream.read(20))
        if (magic, version, size, tag) != (b"glTF", 2, model.stat().st_size, b"JSON") or length > size - 20:
            raise ValueError("Expected a GLB 2.0 file")
        stats = inventory(json.loads(stream.read(length)), lod, hair)
    reference = dict(height_px=height, vertical_fov_degrees=fov)
    candidate = dict(lod, reference_view=reference)
    output.mkdir(parents=True, exist_ok=False)
    for mode in ("distance", "projected"):
        folder = output / mode
        folder.mkdir()
        for key, path in zip(FILES, files, strict=True):
            if mode == "projected" and key == "lod.json":
                write(folder / key, candidate)
                if (folder / key).stat().st_size > 65536:
                    raise ValueError("Projected detail profile exceeds the loader limit")
            else:
                shutil.copyfile(path, folder / key)
                if digest(folder / key) != hashes[key]:
                    raise ValueError(f"Input changed while staging {key}")
    write(output / "inventory.json", dict(source=hashes, geometry=stats, reference_view=reference))
    return stats


def market_environment(bindings, output, view="shelf", pitch=None):
    if bindings["PHLOSION_OUTSKIRT_LOCATION"] != "station":
        raise ValueError("Export an Outskirt Station environment")
    source = Path(bindings["PHLOSION_OUTSKIRT_ENCOUNTER_JSON"])
    encounter = read(source)
    layout = read(source.parent / encounter["layout"])
    layout["scene_actors"].append(dict(id="actor/detail-review-start", name="Detail review", folder="Review",
        position=VIEWS[view], format="components-v1", enabled=True, preset="actors/start",
        settings=dict(marker="player", properties=dict(facing=0))))
    write(output / "layout.json", layout)
    write(output / "encounter.json", dict(encounter, layout="layout.json"))
    # Replay drives one simulation tick per frame, independent of rendering speed.
    write(output / "idle.json", dict(schema="phlosion-sdl-replay-v1", events=[
        dict(frame=1, type="state", focus=True, hover=True, viewport_focus=True)]))
    env = os.environ.copy()
    for key, value in bindings.items():
        if value is None:
            env.pop(key, None)
        else:
            env[key] = str(value)
    for key in ("PHLOSION_OUTSKIRT_WES_LOD_JSON", "PHLOSION_BATTLE_SKIP_ARRIVAL",
                "PHLOSION_EXPLORATION_CAMERA_FOV", "PHLOSION_EXPLORATION_CAMERA_PITCH",
                "PHLOSION_EXPLORATION_CAMERA_DISTANCE", "PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM",
                "PHLOSION_BACKEND_SCREENSHOT_FRAME", "PHLOSION_BACKEND_SCREENSHOT_PATH", "PHLOSION_EXPLORATION_TRACE"):
        env.pop(key, None)
    if pitch is not None:
        env["PHLOSION_EXPLORATION_CAMERA_PITCH"] = str(pitch)
    # The field also preloads the ally trainer. Bind the trial model only in
    # the scratch scene, keeping the published cast and camera files intact.
    cast_path = Path(bindings["PHLOSION_BATTLE_SCENE_JSON"])
    cast = read(cast_path)
    trainer, = [actor["station_character"] for actor in cast["actors"] if actor["slot"] == "ally-trainer"]
    model = read(output / "inventory.json")
    if trainer["sha256"] != model["source"]["wes.glb"]:
        trainer.update(sha256=model["source"]["wes.glb"], camera_target_node_name=model["geometry"]["anchor"])
        camera = cast_path.parent / cast["confusion_camera"]
        cast["confusion_camera"] = "camera.json"
        shutil.copyfile(camera, output / "camera.json")
        write(output / "cast.json", cast)
        env["PHLOSION_BATTLE_SCENE_JSON"] = str(output / "cast.json")
        # The guide cook precedes held-ball rigging. This is a field-only replay.
        env["PHLOSION_BATTLE_SKIP_ARRIVAL"] = "1"
    env.update(PHLOSION_OUTSKIRT_ENCOUNTER_JSON=str(output / "encounter.json"),
               PHLOSION_EXPLORATION_AUTOMATION="1", PHLOSION_EXPLORATION_CAMERA_YAW=str(-math.pi / 2),
               PHLOSION_WORLD_ENVIRONMENT="noon", PHLOSION_WORLD_HOUR="21", PHLOSION_WORLD_WEATHER="clear",
               PHLOSION_RAIN_INTENSITY="0", PHLOSION_BATTLE_AUDIO_OUTPUT="0", PHLOSION_WEATHER_AUDIO_OUTPUT="0",
               SDL_AUDIODRIVER="dummy")
    return env


def run(args, env, api, mode, number, stats):
    folder = args.output / f"{api}-{number}-{mode}"
    folder.mkdir()
    end = args.warmup + args.samples
    state, profile = folder / "report.json", folder / "profile.json"
    env = dict(env, PHLOSION_OUTSKIRT_STATION_WES_ROOT=str(args.output / mode),
               PHLOSION_EXPLORATION_API=api, PHLOSION_RENDER_PROFILE_PATH=str(profile),
               CYBERPUNK_GRAPHICS_SETTINGS_PATH=str(folder / "settings.json"))
    if args.portrait:
        env["PHLOSION_EXPLORATION_CAMERA_FOV"] = "23"
    # The runtime writes the state report at this frame. Only a path requests readback.
    env["PHLOSION_BACKEND_SCREENSHOT_FRAME"] = str(end - 1)
    if args.capture:
        env["PHLOSION_BACKEND_SCREENSHOT_PATH"] = str(folder / "image.png")
    command = [args.runtime, "--case=outskirt-encounter", "--hidden", f"--api={api}", f"--frames={end}",
               f"--width={args.height * 16 // 9}", f"--height={args.height}", "--quality=medium", f"--handshake={state}",
               f"--input-replay={args.output / 'idle.json'}"]
    with (folder / "run.log").open("wb") as log:
        subprocess.run(command, cwd=PROJECT, env=env, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=900)
    data = read(state)
    pos = data["exploration"]["player"]
    x, _, z = VIEWS[args.view]
    wind = data["animation"]["hair_wind"]
    if (data["api"] != api or data["mode"] != "overworld" or data["asset_loading"]["failures"] or
            data["animation"]["tick"] != end - 1 or data["animation"]["cloth"]["peak_pin_error_m"] > 1e-5 or
            abs(pos[0] - x) + abs(pos[2] - z) > .05 or wind["banks"] != stats["pairs"] or
            wind["independent_feathers"] != stats["ribbons"] or data["render_frame"] != end - 1):
        raise ValueError(f"Unexpected view, asset or frame in {state}")
    if args.capture and not (folder / "image.png").is_file():
        raise ValueError(f"Missing capture in {folder}")
    summary = folder / "summary.json"
    subprocess.run([sys.executable, ENGINE / "tools/render/summarize_frame_profile.py", profile,
                    "--require-view", "field-view", "--warmup", str(args.warmup), "--samples", str(args.samples),
                    "--output", summary], check=True, stdout=subprocess.DEVNULL)
    measured = read(summary)
    row = dict(api=api, mode=mode, run=number, triangles=data["environment"]["scene_preparation"]["player_surface_triangles"],
               camera=data["exploration"]["camera"], gpu_ms=measured["gpu_ms"], cpu_ms=measured["cpu_frame_ms"])
    if not stats["gameplay_total"] <= row["triangles"] <= stats["close_total"]:
        raise ValueError(f"Unexpected player geometry in {state}")
    print(folder.name, row["triangles"], "triangles,", round(row["gpu_ms"]["median"], 2), "ms GPU", flush=True)
    return row, (data["exploration"]["camera"], data["animation"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="station character folder or the guide cooker's output GLB")
    parser.add_argument("output", type=Path, help="fresh directory for both review copies and results")
    parser.add_argument("--bindings", type=Path, help="run the field comparison using Launch-Editor -ExportPreparedEnvironment")
    parser.add_argument("--reference-height", type=int, default=1080)
    parser.add_argument("--reference-fov", type=float, default=45)
    parser.add_argument("--runtime", type=Path, default=PROJECT / "build/RelWithDebInfo/CyberpunkRuntime.exe")
    parser.add_argument("--api", choices=["d3d12", "vulkan"])
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--warmup", type=int, default=30)
    parser.add_argument("--samples", type=int, default=90)
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--view", choices=VIEWS, default="shelf", help="station camera test location")
    parser.add_argument("--pitch", type=float, help="initial camera pitch in radians (default uses the character camera)")
    parser.add_argument("--portrait", action="store_true", help="magnified field camera, 23 degrees vertical")
    parser.add_argument("--capture", action="store_true", help="save final images in a separate visual run")
    args = parser.parse_args()
    if args.height <= 0 or args.height % 9 or args.warmup < 0 or min(args.repeat, args.samples) < 1:
        parser.error("Expected a 16:9 resolution, nonnegative warmup and positive sample and run counts")
    if args.pitch is not None and not math.isfinite(args.pitch):
        parser.error("Expected a finite camera pitch in radians")
    args.output = args.output.resolve()
    args.runtime = args.runtime.resolve()
    stats = prepare(args.source, args.output, args.reference_height, args.reference_fov)
    print(stats, flush=True)
    if not args.bindings:
        return
    env = market_environment(read(args.bindings), args.output, args.view, args.pitch)
    rows = []
    for api in [args.api] if args.api else ["d3d12", "vulkan"]:
        for pair in range(args.repeat):
            modes = ("distance", "projected")
            if pair % 2:
                modes = modes[::-1]
            first, second = [run(args, env, api, mode, pair + 1, stats) for mode in modes]
            if first[1] != second[1]:
                raise ValueError("Camera or animation changed between detail profiles")
            rows.extend((first[0], second[0]))
            write(args.output / "comparison.json", dict(capture=args.capture, height=args.height, portrait=args.portrait,
                  view=args.view, initial_pitch=args.pitch, warmup=args.warmup, samples=args.samples,
                  runtime_sha256=digest(args.runtime), runs=rows))


if __name__ == "__main__":
    main()
