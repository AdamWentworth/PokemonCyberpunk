"""Report matched 1080p full-frame W1 cost; this is not an isolated sky timer."""
from project_renderers import APIS, REFERENCE_API
import json
import argparse
import math
import statistics
from pathlib import Path
from verify_sky_weather_clock import rows


def summarize(values):
    assert len(values) >= 180, "insufficient warm timing samples"
    assert all(math.isfinite(v) and v >= 0 for v in values), "invalid timing data"
    values = sorted(values)
    return {"samples": len(values), "median_ms": statistics.median(values),
            "p99_ms": values[int(len(values)*.99)], "max_ms": values[-1]}


def verify(root, presets=("noon",)):
    report = {"surface": [1920, 1080], "warm_frames": [30, 229],
              "method": "Matched full GPU-frame and CPU host-frame measurements; includes complete environment rendering, not an isolated sky timer.",
              "renderers": {}}
    for api in APIS:
        result, scenes = {}, []
        for preset in ("legacy", *presets):
            path = root/f"perf-{preset}"/f"16x9-{preset}-{api}-runtime.log"
            state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
            assert (state["width"], state["height"]) == (1920, 1080)
            assert state["api"] == api and state["host"] == "runtime"
            scenes.append(state["exploration"])
            gpu = [r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]
            cpu = [r["ms"] for r in rows(path, "[BattlePerformance] ")
                   if r["stage"] == "host-frame" and 30 <= r["tick"] < 230]
            result[preset] = {"gpu": summarize(gpu), "cpu": summarize(cpu)}
        assert all(scene == scenes[0] for scene in scenes[1:]), "performance conditions changed gameplay state"
        result["preset_deltas"] = {preset: {
            "gpu_median_delta_ms": result[preset]["gpu"]["median_ms"]-result["legacy"]["gpu"]["median_ms"],
            "gpu_p99_delta_ms": result[preset]["gpu"]["p99_ms"]-result["legacy"]["gpu"]["p99_ms"]}
            for preset in presets}
        result.update(result["preset_deltas"][presets[0]])
        result["under_provisional_1_5ms_median_target"] = all(r["gpu_median_delta_ms"] <= 1.5 for r in result["preset_deltas"].values())
        report["renderers"][api] = result
        print(api, "GPU median deltas ms", {preset: round(r["gpu_median_delta_ms"],4) for preset,r in result["preset_deltas"].items()})
    (root/"performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
    assert all(r["under_provisional_1_5ms_median_target"] for r in report["renderers"].values()), "Environment needs performance review"
    print("PASS matched 1080p environment median GPU cost target on all three APIs")


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--presets",nargs="+",choices=("noon","dawn","sunset","night"),default=["noon"])
    args=parser.parse_args()
    verify(args.root,tuple(args.presets))
