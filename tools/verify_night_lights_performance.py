"""Matched enabled/disabled local-light cost using the same 1080p binary."""
from project_renderers import APIS, REFERENCE_API
import json
import sys
from pathlib import Path

from verify_night_lights import check_packet
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize


def verify(root):
    report = {"surface": [1920, 1080], "warm_frames": [30, 229],
              "median_delta_budget_ms": 1.0, "renderers": {}}
    for api in APIS:
        result, states = {}, []
        for variant in ("off", "on"):
            path = root/f"perf-{variant}"/f"16x9-night-{api}-runtime.log"
            state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
            assert (state["width"], state["height"]) == (1920, 1080)
            assert state["api"] == api and state["host"] == "runtime"
            if variant == "on":
                check_packet(state["environment"]["point_lights"])
            else:
                assert state["environment"]["point_lights"] == [[0]*4 for _ in range(8)]
            states.append(state)
            gpu = [r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]
            cpu = [r["ms"] for r in rows(path, "[BattlePerformance] ")
                   if r["stage"] == "host-frame" and 30 <= r["tick"] < 230]
            result[variant] = {"gpu": summarize(gpu), "cpu": summarize(cpu)}
        assert states[0]["exploration"] == states[1]["exploration"]
        assert states[0]["environment"]["uniforms"] == states[1]["environment"]["uniforms"]
        result["gpu_median_delta_ms"] = result["on"]["gpu"]["median_ms"]-result["off"]["gpu"]["median_ms"]
        result["gpu_p99_delta_ms"] = result["on"]["gpu"]["p99_ms"]-result["off"]["gpu"]["p99_ms"]
        result["within_budget"] = result["gpu_median_delta_ms"] <= report["median_delta_budget_ms"]
        report["renderers"][api] = result
        print(api, "local-light GPU median delta ms", round(result["gpu_median_delta_ms"], 4))
    (root/"night-light-performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
    assert all(r["within_budget"] for r in report["renderers"].values()), "Local lighting needs performance review"
    print("PASS matched 1080p local-light median GPU cost on all APIs")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
