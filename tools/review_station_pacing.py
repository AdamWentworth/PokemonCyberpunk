"""Measure consecutive CPU and GPU frame intervals in two fixed station views."""

import argparse
import math
import platform
import sys
import time
from pathlib import Path

from project_renderers import APIS
from review_station_density import checked_log, run_view, station_environment
from review_wes_detail import ENGINE, PROJECT, VIEWS, digest, read, write

FRAMES = 810
WARMUP = 30
METRICS = ("cpu_interval_ms", "gpu_interval_ms", "cpu_frame_ms", "gpu_ms", "fence_wait_ms", "present_ms")


def schedule(apis, views, builds, rounds):
    for number in range(rounds):
        for view in views:
            for api in (apis if number % 2 == 0 else reversed(apis)):
                for build in (builds if number % 2 == 0 else reversed(builds)):
                    yield api, view, build, number + 1


def workload(state, api, view):
    world, scene = state["environment"], state["exploration"]
    if (state["api"] != api or state["host"] != "runtime" or state["mode"] != "overworld" or
            (state["width"], state["height"], state["render_frame"]) != (1920, 1080, FRAMES - 1) or
            state["asset_loading"]["failures"] or world["rain_intensity"] != 0 or
            world["graphics"]["preset"] != "Medium" or not math.dist(scene["player"], VIEWS[view]) < .02):
        raise ValueError(f"Unexpected scene, player or settings for {api} {view}")
    return dict(device=state["gpu"], camera=scene["camera"], graphics=world["graphics"]["active"],
                objects=world["scene_collection"]["objects"], stock=world["stand_stock"],
                player_triangles=world["scene_preparation"]["player_surface_triangles"])


def checked_frames(profile, api, summarize):
    # Keep the final interval. Timed runs disable readback and detailed phase markers.
    rows = sorted(profile["frames"], key=lambda f: f["frame"])
    if profile["api"] != api or [f["frame"] for f in rows] != list(range(1, FRAMES + 1)):
        raise ValueError("Unexpected backend or missing profile frames")
    stats = summarize(profile, warmup=WARMUP, samples=FRAMES - WARMUP)
    if any(f["spans"] for f in rows) or any(stats.get(field, {}).get("samples") != FRAMES - WARMUP
                                           for field in ("cpu_interval_ms", "gpu_interval_ms", "fence_wait_ms")):
        raise ValueError("Expected totals only with complete adjacent intervals and fence waits")
    for row in rows[WARMUP:]:
        frame, begin, present = (row.get(k) for k in ("cpu_frame_ms", "begin_wait_ms", "present_ms"))
        if (not all(type(t) in (float, int) and math.isfinite(t) and t >= 0 for t in (frame, begin, present)) or
                frame > row["cpu_interval_ms"] + 1e-5 or begin + present > frame + 1e-5):
            raise ValueError(f"Inconsistent host timing at frame {row['frame']}")
    return rows[WARMUP:]


def host_intervals(rows, cutoff):
    """Partition elapsed host time without adding nested waits or overlapping GPU work."""
    groups = {"at_or_below": [], "over": []}
    longest = streak = 0
    previous = None
    for row in rows:
        slow = row["cpu_interval_ms"] > cutoff
        groups["over" if slow else "at_or_below"].append(row)
        if previous is None or row["frame"] != previous + 1:
            streak = 0  # New process in a pooled sample.
        streak = streak + 1 if slow else 0
        longest = max(longest, streak)
        previous = row["frame"]

    def summary(batch):
        if not batch:
            return dict(samples=0)

        def mean(key):
            return math.fsum(row[key] for row in batch) / len(batch)

        interval = mean("cpu_interval_ms")
        frame = mean("cpu_frame_ms")
        begin = mean("begin_wait_ms")
        present = mean("present_ms")
        return dict(samples=len(batch), mean_interval_ms=interval, mean_gpu_ms=mean("gpu_ms"),
                    mean_host_ms=dict(between_frames=interval - frame, begin=begin,
                                      other_in_frame=frame - begin - present, present=present))

    return dict(threshold_ms=cutoff, longest_over=longest,
                at_or_below=summary(groups["at_or_below"]), over=summary(groups["over"]))


def measure(rows, distribution):
    result = {field: distribution([f[field] for f in rows]) for field in METRICS}
    result["samples"] = len(rows)
    limits = {"over_25_ms": 25, "over_30_ms": 30, "over_30fps_budget": 1000 / 30}
    result["host_intervals"] = {name: host_intervals(rows, ms) for name, ms in limits.items()}
    for key in ("cpu_interval_ms", "gpu_interval_ms"):
        for name, ms in limits.items():
            result[key][name] = sum(f[key] > ms for f in rows)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for scratch scenes, profiles and pacing.json")
    parser.add_argument("--bindings", type=Path, required=True, help="Launch-Editor -ExportPreparedEnvironment JSON")
    parser.add_argument("--runtime", type=Path, default=PROJECT / "build/RelWithDebInfo/CyberpunkRuntime.exe")
    parser.add_argument("--reference", type=Path, help="optional other runtime using the same content and shaders")
    parser.add_argument("--api", choices=APIS)
    parser.add_argument("--view", choices=VIEWS)
    parser.add_argument("--rounds", type=int, default=2, help="runs per view, renderer and build, alternating order")
    parser.add_argument("--cooldown-seconds", type=int, default=0,
                        help="idle before each run, including the first (default 0)")
    parser.add_argument("--engine", type=Path, default=ENGINE)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("Use at least one round")
    if args.cooldown_seconds < 0:
        parser.error("Cooldown must be zero or positive")
    bindings = read(args.bindings)
    if bindings["PHLOSION_OUTSKIRT_LOCATION"] != "station":
        parser.error("Export the Outskirt Station environment")
    source = Path(bindings["PHLOSION_OUTSKIRT_ENCOUNTER_JSON"])
    encounter = read(source)
    layout = source.parent / encounter["layout"]
    scene = read(layout)
    if any(a["preset"] == "actors/start" or a["id"].startswith(("actor/benchmark-", "actor/stress-"))
           for a in scene["scene_actors"]):
        parser.error("Use the main station without benchmark actors or a player marker")
    builds = {"current": args.runtime.resolve(strict=True)}
    if args.reference:
        builds["reference"] = args.reference.resolve(strict=True)
    profiler = (args.engine / "tools/render/summarize_frame_profile.py").resolve(strict=True)
    sys.path.insert(0, str(profiler.parent))
    from summarize_frame_profile import summarize, distribution

    inputs = {p: digest(p) for p in (source, layout, args.bindings, profiler, *builds.values())}
    out = args.output.resolve()
    out.mkdir(parents=True)
    replay = out / "idle.json"
    write(replay, dict(schema="phlosion-sdl-replay-v1", events=[
        dict(frame=1, type="state", focus=True, hover=True, viewport_focus=True)]))
    env = station_environment(bindings)
    env["PHLOSION_RENDER_PROFILE_TOTALS_ONLY"] = "1"
    views = (args.view,) if args.view else tuple(VIEWS)
    apis = (args.api,) if args.api else APIS
    runs, workloads, groups = {}, {}, {}
    for api, view, build, number in schedule(apis, views, builds, args.rounds):
        key = f"{api}-{view}"
        folder = out / f"{key}-{build}-{number}"
        folder.mkdir()
        marker = dict(id="actor/benchmark-start", name="Benchmark", folder="Testing", position=VIEWS[view],
                      format="components-v1", enabled=True, preset="actors/start",
                      settings=dict(marker="player", properties=dict(facing=0)))
        write(folder / "layout.json", dict(scene, scene_actors=[*scene["scene_actors"], marker]))
        write(folder / "encounter.json", dict(encounter, layout="layout.json"))
        if args.cooldown_seconds:
            print(folder.name, "cooling for", args.cooldown_seconds, "seconds", flush=True)
            time.sleep(args.cooldown_seconds)
        run_view(env, builds[build], api, replay, folder, FRAMES)
        checked_log(folder)
        active = workload(read(folder / "report.json"), api, view)
        if workloads.setdefault(key, active) != active:
            raise ValueError(f"Device, camera, settings or workload changed at {folder}")
        samples = checked_frames(read(folder / "profile.json"), api, summarize)
        groups.setdefault(f"{key}-{build}", []).extend(samples)
        runs[folder.name] = row = measure(samples, distribution)
        print(folder.name, "GPU median ms", round(row["gpu_ms"]["median"], 2),
              "CPU interval p95 ms", round(row["cpu_interval_ms"]["p95"], 2), flush=True)
    if any(digest(path) != checksum for path, checksum in inputs.items()):
        raise ValueError("Benchmark inputs changed during the run")
    write(out / "pacing.json", dict(
        host=platform.node(), layout_sha256=inputs[layout], warmup=WARMUP, frames=FRAMES,
        cooldown_seconds=args.cooldown_seconds,
        runtime_sha256={k: inputs[v] for k, v in builds.items()}, workloads=workloads, runs=runs,
        groups={k: measure(rows, distribution) for k, rows in groups.items()}))


if __name__ == "__main__":
    main()
