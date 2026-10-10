"""Report matched 1080p full-frame W1 cost; this is not an isolated sky timer."""
import json
import math
import statistics
import sys
from pathlib import Path
from verify_sky_weather_clock import rows


def summarize(values):
    assert len(values) >= 180, "insufficient warm timing samples"
    assert all(math.isfinite(v) and v >= 0 for v in values), "invalid timing data"
    values = sorted(values)
    return {"samples": len(values), "median_ms": statistics.median(values),
            "p99_ms": values[int(len(values)*.99)], "max_ms": values[-1]}


def verify(root):
    report = {"surface": [1920, 1080], "warm_frames": [30, 229],
              "method": "Full GPU-frame and CPU host-frame measurements; includes all W1 relighting, sky and haze.",
              "renderers": {}}
    for api in ("opengl", "vulkan", "d3d12"):
        result, scenes = {}, []
        for preset in ("legacy", "noon"):
            path = root/f"perf-{preset}"/f"16x9-{preset}-{api}-runtime.log"
            state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
            assert (state["width"], state["height"]) == (1920, 1080)
            assert state["api"] == api and state["host"] == "runtime"
            scenes.append(state["exploration"])
            gpu = [r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]
            cpu = [r["ms"] for r in rows(path, "[BattlePerformance] ")
                   if r["stage"] == "host-frame" and 30 <= r["tick"] < 230]
            result[preset] = {"gpu": summarize(gpu), "cpu": summarize(cpu)}
        assert scenes[0] == scenes[1], "performance conditions changed gameplay state"
        result["gpu_median_delta_ms"] = result["noon"]["gpu"]["median_ms"]-result["legacy"]["gpu"]["median_ms"]
        result["gpu_p99_delta_ms"] = result["noon"]["gpu"]["p99_ms"]-result["legacy"]["gpu"]["p99_ms"]
        result["under_provisional_1_5ms_median_target"] = result["gpu_median_delta_ms"] <= 1.5
        report["renderers"][api] = result
        print(api, "GPU median delta ms", round(result["gpu_median_delta_ms"], 4),
              "legacy/noon GPU p99", round(result["legacy"]["gpu"]["p99_ms"], 4),
              round(result["noon"]["gpu"]["p99_ms"], 4))
    (root/"performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
    assert all(r["under_provisional_1_5ms_median_target"] for r in report["renderers"].values()), "W1 needs performance review"
    print("PASS matched 1080p W1 median GPU cost target on all three APIs")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
