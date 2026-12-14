"""Measure the same Outskirt doorway walk with extra chairs or animated residents."""

import argparse
import copy
import math
import os
from pathlib import Path
import re
import subprocess
import sys

from project_renderers import APIS
from review_wes_detail import ENGINE, PROJECT, digest, read, write

CASES = ("props-0", "props-12", "props-24", "props-48", "crowd-4", "crowd-12", "crowd-24")
STAGGERED = ("staggered-4", "staggered-12", "staggered-24")
FRAMES = 181


def variant(layout, case):
    if case not in CASES + STAGGERED:
        raise ValueError(f"Unknown station workload {case}")
    result = copy.deepcopy(layout)
    actors = result["scene_actors"]
    if any(a["id"].startswith("actor/stress-") or a["preset"] == "actors/start" for a in actors):
        raise ValueError("Start from the main station without a benchmark or an alternate player start")
    result["player_start"] = dict(offset=[5.25, 6.05], yaw_degrees=0)
    group, count = case.split("-")
    staggered = case in STAGGERED
    if staggered:
        group = "crowd"  # Keep the same actor IDs, geometry and motion histories.
    crowd = group == "crowd"
    if crowd:
        sources = [a for a in actors if a["preset"].startswith("resident/")]
        if any(a.get("idle_offset_seconds", 0) != 0 for a in sources):
            raise ValueError("Use the original residents without idle offsets for the synchronized control")
        columns, start, step = (2.94, 5.16, 3.69, 4.41), 12.38, .78
    else:
        sources = [a for a in actors if a["id"] == "actor/stand-chair-1"]
        columns, start, step = (2.49, 5.61, 3.11, 4.99, 3.74, 4.36), 12.18, .59
    if len(sources) != (4 if crowd else 1) or not all(a["enabled"] for a in sources):
        raise ValueError(f"Station sources changed for {case}. Check the camera and placement grid.")
    for i in range(int(count)):
        actor = copy.deepcopy(sources[i % len(sources)])
        row, column = divmod(i, len(columns))
        actor.update(id=f"actor/stress-{group}-{i}", name=f"Benchmark {i}", folder="Benchmark")
        actor["position"] = [round(start + row * step + .05 * (column % 2), 3),
                             actor["position"][1], columns[column]]
        if crowd:
            if staggered:
                actor["idle_offset_seconds"] = (i + 1) / 16
            actor["settings"]["properties"]["facing"] = -90.0
        else:
            actor["settings"]["properties"]["collision"] = False
        actors.append(actor)
    return result


def check_walk(data, api, case):
    actors = data["exploration"]["actor_runtime"]
    x, y, z = data["exploration"]["player"]
    extras = sum(k.startswith("actor/stress-crowd-") for k in actors["placed"])
    expected = int(case.split("-")[1]) if not case.startswith("props-") else 0
    if (data["api"] != api or data["host"] != "runtime" or data["mode"] != "overworld" or
            (data["width"], data["height"], data["render_frame"]) != (1920, 1080, FRAMES - 1) or
            data["asset_loading"]["failures"] or data["environment"]["rain_intensity"] != 0 or
            not math.dist((x, y, z), (11.54, 1.099, 4.05)) <= .01 or extras != expected or
            actors["follow_zone"] != "actor/stand-entrance-camera" or
            not actors["placed"]["actor/stand-front-door"]["hinge_degrees"] >= 85):
        raise ValueError(f"Unexpected scene, walk or population in {api} {case}")


def check_offsets(state, case):
    if case not in STAGGERED:
        return
    population = int(case.split("-")[1])
    residents = state["animation"]["interior_residents"]
    seconds = {a["id"]: a["sample_seconds"] for a in residents}
    reference = [t for key, t in seconds.items() if not key.startswith("actor/stress-")]
    if (len(seconds) != len(residents) or len(reference) != 4 or len(seconds) != 4 + population or
            len(set(reference)) != 1 or not math.isfinite(reference[0])):
        raise ValueError(f"Unexpected animated population for {case}")
    for i in range(population):
        actual = seconds.get(f"actor/stress-crowd-{i}", -1)
        if not math.isclose(actual, reference[0] + (i + 1) / 16, rel_tol=0, abs_tol=1e-5):
            raise ValueError(f"Wrong animation time for {case} resident {i}")


def station_environment(bindings):
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PHLOSION_", "CYBERPUNK_"))}
    env.update({k: str(v) for k, v in bindings.items() if v is not None and k.startswith(("PHLOSION_", "CYBERPUNK_"))})
    for key in ("PHLOSION_BACKEND_SCREENSHOT_PATH", "PHLOSION_RENDER_PROFILE_TOTALS_ONLY"):
        env.pop(key, None)
    env.update(SDL_AUDIODRIVER="dummy", PHLOSION_EXPLORATION_AUTOMATION="1", PHLOSION_RAIN_INTENSITY="0",
               PHLOSION_WORLD_ENVIRONMENT="noon", PHLOSION_WORLD_HOUR="21", PHLOSION_WORLD_WEATHER="clear",
               PHLOSION_BATTLE_AUDIO_OUTPUT="0", PHLOSION_WEATHER_AUDIO_OUTPUT="0",
               PHLOSION_EXPLORATION_CAMERA_YAW=str(-math.pi / 2), PHLOSION_EXPLORATION_CAMERA_PITCH="0.18")
    return env


def run_view(environment, runtime, api, replay, folder, frames):
    env = dict(environment, PHLOSION_EXPLORATION_API=api,
               PHLOSION_BACKEND_SCREENSHOT_FRAME=str(frames - 1),
               PHLOSION_OUTSKIRT_ENCOUNTER_JSON=str(folder / "encounter.json"),
               PHLOSION_RENDER_PROFILE_PATH=str(folder / "profile.json"),
               CYBERPUNK_GRAPHICS_SETTINGS_PATH=str(folder / "settings.json"))
    command = [runtime, "--case=outskirt-encounter", "--hidden", f"--api={api}", "--width=1920",
               "--height=1080", "--quality=medium", f"--frames={frames}", f"--input-replay={replay}",
               f"--handshake={folder / 'report.json'}"]
    with (folder / "stdout.log").open("wb") as log:
        subprocess.run(command, cwd=PROJECT, env=env, check=True, stdout=log, stderr=subprocess.STDOUT, timeout=900)


def checked_log(folder):
    log = (folder / "stdout.log").read_text(encoding="utf-8", errors="replace")
    if any(marker in log for marker in ("VUID-", "Validation Error", "DEVICE_REMOVED")):
        raise ValueError(f"Renderer failure in {folder}")
    return log


def measure(folder, api, case, profiler):
    state = read(folder / "report.json")
    check_walk(state, api, case)
    check_offsets(state, case)
    log = checked_log(folder)
    packets = re.findall(r"\[WorldRecording\].*?packets=(\d+)", log)
    summary = folder / "summary.json"
    subprocess.run([sys.executable, profiler, folder / "profile.json", "--require-view", "field-view",
                    "--warmup", "30", "--samples", str(FRAMES - 30), "--output", summary],
                   check=True, stdout=subprocess.DEVNULL)
    timings = read(summary)
    if timings["api"] != api or timings["last_frame"] != FRAMES:
        raise ValueError(f"Unexpected profile in {folder}")
    collection = state["environment"]["scene_collection"]
    phases = timings["phases"]
    return dict(device=state["gpu"], packets=int(packets[-1]) if packets else None,
                objects=collection["objects"], requests=collection["requests"],
                cpu=timings["cpu_frame_ms"], gpu=timings["gpu_ms"],
                pose_samples=state["environment"]["scene_preparation"]["gltf_pose_samples"],
                cpu_interval_ms=timings.get("cpu_interval_ms"), gpu_interval_ms=timings.get("gpu_interval_ms"),
                collect_cpu=phases["field-view/scene-collect"]["cpu_ms"],
                actor_cpu=phases["field-view/actor-prepare"]["cpu_ms"],
                view_plan_cpu=phases["field-view/view-plan"]["cpu_ms"],
                actor_draw_cpu=phases["view-geometry/actors"]["cpu_ms"])


def check_population(runs, api, require_shared=False, cases=CASES):
    # Static chairs do not appear in the runtime's interactive actor list.
    baseline = runs[f"{api}-props-0"]
    for case in cases:
        row = runs[f"{api}-{case}"]
        if require_shared:
            poses = baseline["pose_samples"] + (int(case.split("-")[1]) if case in STAGGERED else 0)
            if baseline["pose_samples"] <= 0 or row["pose_samples"] != poses:
                raise ValueError(f"Unexpected pose sample count in {api} {case}. "
                                 f"Expected {poses}, got {row['pose_samples']}")
        expected = baseline["objects"] + int(case.split("-")[1])
        if row["device"] != baseline["device"] or row["objects"] != expected:
            raise ValueError(f"Unexpected device or object count in {api} {case}. "
                             f"Expected {baseline['device']} and {expected} objects, "
                             f"got {row['device']} and {row['objects']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for scratch layouts, profiles and results")
    parser.add_argument("--bindings", type=Path, required=True, help="Launch-Editor -ExportPreparedEnvironment JSON")
    parser.add_argument("--runtime", type=Path, default=PROJECT / "build/RelWithDebInfo/CyberpunkRuntime.exe")
    parser.add_argument("--engine", type=Path, default=ENGINE)
    parser.add_argument("--api", choices=APIS, help="default runs all enrolled renderers")
    parser.add_argument("--require-shared-poses", action="store_true",
                        help="verify that duplicating synchronized residents adds no pose samples")
    parser.add_argument("--include-staggered", action="store_true",
                        help="repeat each crowd with different idle offsets for the added residents")
    args = parser.parse_args()
    bindings = read(args.bindings)
    if bindings["PHLOSION_OUTSKIRT_LOCATION"] != "station":
        parser.error("Export the Outskirt Station environment")
    source = Path(bindings["PHLOSION_OUTSKIRT_ENCOUNTER_JSON"])
    encounter = read(source)
    layout = source.parent / encounter["layout"]
    inputs = {p: digest(p) for p in (layout, source, args.bindings, args.runtime,
                                      args.engine / "tools/render/summarize_frame_profile.py")}
    base = read(layout)
    cases = CASES + STAGGERED if args.include_staggered else CASES
    fixtures = {case: variant(base, case) for case in cases}
    runtime = args.runtime.resolve(strict=True)
    profiler = (args.engine / "tools/render/summarize_frame_profile.py").resolve(strict=True)
    out = args.output.resolve()
    out.mkdir(parents=True)
    replay = out / "walk.json"
    write(replay, dict(schema="phlosion-sdl-replay-v1", events=[
        dict(frame=1, type="state", focus=True, hover=True, viewport_focus=True),
        dict(frame=7, type="key", key="W", down=True),
        dict(frame=FRAMES, type="key", key="W", down=False)]))
    env = station_environment(bindings)
    env["PHLOSION_BACKEND_SCREENSHOT_FRAME"] = str(FRAMES - 1)
    runs = {}
    for index, api in enumerate((args.api,) if args.api else APIS):
        for case in cases if index % 2 == 0 else reversed(cases):
            folder = out / f"{api}-{case}"
            folder.mkdir()
            write(folder / "layout.json", fixtures[case])
            write(folder / "encounter.json", dict(encounter, layout="layout.json"))
            run_view(env, runtime, api, replay, folder, FRAMES)
            row = measure(folder, api, case, profiler)
            runs[folder.name] = row
            print(folder.name, "CPU / GPU p50 ms", round(row["cpu"]["median"], 2),
                  round(row["gpu"]["median"], 2), "packets", row["packets"], flush=True)
        check_population(runs, api, args.require_shared_poses, cases)
    if any(digest(path) != checksum for path, checksum in inputs.items()):
        raise ValueError("Benchmark inputs changed during the run")
    write(out / "density.json", dict(runtime_sha256=inputs[args.runtime], layout_sha256=inputs[layout],
                                     frames=FRAMES, warmup=30, runs=runs))


if __name__ == "__main__":
    main()
