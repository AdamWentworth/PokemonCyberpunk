"""Matched cloud-layer cost with identical weather lighting, geometry and clocks."""
from project_renderers import APIS, REFERENCE_API
import json
import sys
from pathlib import Path
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize


def verify(root):
    report = {"surface": [1920, 1080], "warm_frames": [30, 229],
              "median_delta_budget_ms": 1.5, "captures": {}}
    for preset in ("noon", "night"):
        for api in APIS:
            result, states = {}, []
            for variant in ("off", "on"):
                path = root/f"perf-{variant}"/f"16x9-{preset}-{api}-runtime.log"
                state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
                assert (state["width"], state["height"]) == (1920, 1080)
                assert state["environment"]["cloud_layers_enabled"] == (variant == "on")
                assert state["environment"]["cloud_coverage"] > .9
                states.append(state)
                gpu = [r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]
                timing = rows(path, "[BattlePerformance] ")
                assert not any(r["stage"] == "trace-overflow" for r in timing), "incomplete CPU trace"
                cpu = [r["ms"] for r in timing if r["stage"] == "host-frame" and 30 <= r["tick"] < 230]
                result[variant] = {"gpu": summarize(gpu), "cpu": summarize(cpu)}
            assert states[0]["exploration"] == states[1]["exploration"]
            a, b = [dict(s["environment"]) for s in states]
            del a["cloud_layers_enabled"], b["cloud_layers_enabled"]
            assert a == b, "cloud timing pairs changed weather or lighting"
            result["gpu_median_delta_ms"] = result["on"]["gpu"]["median_ms"]-result["off"]["gpu"]["median_ms"]
            result["within_budget"] = result["gpu_median_delta_ms"] <= report["median_delta_budget_ms"]
            report["captures"][f"{preset}/{api}"] = result
            print(preset, api, "cloud GPU median delta ms", round(result["gpu_median_delta_ms"], 4))
    (root/"cloud-weather-performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
    assert all(r["within_budget"] for r in report["captures"].values()), "Cloud layers need performance review"
    print("PASS matched 1080p cloud GPU cost on all APIs")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
