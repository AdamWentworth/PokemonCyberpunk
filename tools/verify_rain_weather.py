"""Cloud/rain policy, precipitation content, dry controls and matched cost."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
import math
from itertools import product
from pathlib import Path
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels
from verify_sky_weather import PRESETS
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize


def rain_for_coverage(coverage):
    t = max(0, min(1, (coverage-.60)/.33))
    return t*t*(3-2*t)


def check_rain(state, weather, disabled=False):
    environment, volume = state["environment"], state["precipitation"]
    amount = environment["rain_intensity"]
    assert math.isfinite(amount) and 0 <= amount <= 1, "invalid rain intensity"
    assert abs(amount-rain_for_coverage(environment["cloud_coverage"])) < 1e-6, "cloud/rain mismatch"
    assert 0 <= environment["precipitation_seconds"] < 8192, "unbounded rain clock"
    assert environment["precipitation_wind"] == [18, 5] and environment["precipitation_seed"] == 417
    assert volume["enabled"] == (not disabled), "stale rain control"
    assert 0 < volume["cover_triangles"] <= 1_000_000, "missing solid cover"
    assert volume["max_drops"] == 1215 and volume["max_impacts"] == 81
    assert 0 <= volume["drops"] <= 1215 and 0 <= volume["impacts"] <= 81, "unbounded precipitation"
    assert 0 <= volume["queries"] <= (1345 if volume.get("mist_texture") == "cyberpunk-rain-dance-mist-v1" else 1296), "unbounded cover work"
    if weather != "overcast" or disabled:
        assert amount == (1 if weather == "overcast" else 0)
        assert volume["drops"] == volume["impacts"] == volume["queries"] == 0, "dry control retained rain"
    else:
        assert amount == 1 and volume["drops"] > 10 and volume["impacts"] > 0, "rain/impacts absent"


def visible_rain(on, off):
    change = compare(off, on)
    assert change["mae_8bit"] > .005 and change["changed_over_8_ratio"] > .0001, ("rain invisible", change)
    return change


def load(path):
    state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
    scene = state.get("battle", state.get("exploration", state.get("state", {})))
    return state, pixels(path.with_suffix(".png"), scene["viewport"])


def matrix(root):
    report = {"captures": 288, "visibility": {}, "control_parity": {}}
    for view, weather, aspect, preset, api, host in product(
            ("field", "battle"), ("clear", "cloudy", "overcast"), ASPECTS, PRESETS, APIS, HOSTS):
        label = f"{aspect}-{preset}-{api}-{host}"
        state, image = load(root/"native"/view/weather/label)
        check_rain(state, weather)
        if weather != "overcast":
            continue
        control, dry_image = load(root/"controls"/view/label)
        check_rain(control, weather, True)
        assert state["environment"] == control["environment"], "rain control changed clouds/lighting/clock"
        for key in ("exploration", "imports", "animation", "battle"):
            assert state.get(key) == control.get(key), (key, "rain changed gameplay")
        report["visibility"][f"{view}/{label}"] = visible_rain(image, dry_image)
    for view, aspect, preset in product(("field", "battle"), ASPECTS, PRESETS):
        _, reference = load(root/"controls"/view/f"{aspect}-{preset}-{REFERENCE_API}-runtime")
        for api, host in product(APIS, HOSTS):
            _, image = load(root/"controls"/view/f"{aspect}-{preset}-{api}-{host}")
            error = compare(reference, image)
            assert error["mae_8bit"] < 3.5 and error["changed_over_8_ratio"] < .07, "rain control parity failed"
            report["control_parity"][f"{view}/{aspect}/{preset}/{api}/{host}"] = error
    (root/"rain-weather-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS cloud-correlated rain, surface impacts, unchanged gameplay and original parity: 288 captures")


def performance(root):
    report = {"surface": [1920, 1080], "gpu_delta_budget_ms": 1.5, "cpu_delta_budget_ms": 2, "captures": {}}
    for preset, api in product(("noon", "night"), APIS):
        result, states = {}, []
        for variant in ("off", "on"):
            path = root/f"perf-{variant}"/f"16x9-{preset}-{api}-runtime.log"
            state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
            check_rain(state, "overcast", variant == "off")
            assert (state["width"], state["height"]) == (1920, 1080)
            states.append(state)
            gpu = [r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]
            timing = rows(path, "[BattlePerformance] ")
            assert not any(r["stage"] == "trace-overflow" for r in timing)
            cpu = [r["ms"] for r in timing if r["stage"] == "host-frame" and 30 <= r["tick"] < 230]
            result[variant] = {"gpu": summarize(gpu), "cpu": summarize(cpu)}
        assert states[0]["environment"] == states[1]["environment"]
        assert states[0]["exploration"] == states[1]["exploration"]
        for kind in ("gpu", "cpu"):
            delta = result["on"][kind]["median_ms"]-result["off"][kind]["median_ms"]
            result[f"{kind}_median_delta_ms"] = delta
            assert delta <= report[f"{kind}_delta_budget_ms"], (preset, api, kind, "rain needs performance review", delta)
        report["captures"][f"{preset}/{api}"] = result
        print(preset, api, "rain GPU/CPU median delta ms", result["gpu_median_delta_ms"], result["cpu_median_delta_ms"])
    (root/"rain-performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS matched 1080p rain cost on all APIs")


def clock(root):
    report = {}
    for api, host in product(APIS, HOSTS):
        path = root/f"16x9-cycle-{api}-{host}.log"
        trace = [r for r in rows(path) if r["phase"] in ("field", "battle")]
        assert {r["phase"] for r in trace} == {"field", "battle"}, "rain clock missed gameplay transition"
        assert min(r["rain_intensity"] for r in trace) == 0 and max(r["rain_intensity"] for r in trace) > .99
        assert sum(not r["active"] for r in trace) >= 120, "missing rain pause/focus check"
        for i, row in enumerate(trace):
            assert abs(row["rain_intensity"]-rain_for_coverage(row["cloud_coverage"])) < 1e-6
            assert math.isfinite(row["precipitation_seconds"])
            if i:
                delta = row["precipitation_seconds"]-trace[i-1]["precipitation_seconds"]
                assert 0 <= delta < .02, "rain clock jumped during gameplay transition"
                if not row["active"]:
                    assert delta == 0, "paused rain advanced"
        report[f"{api}/{host}"] = {"frames": len(trace), "inactive": sum(not r["active"] for r in trace),
            "seconds": trace[-1]["precipitation_seconds"]}
    (root/"rain-clock-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS cloud/rain cycle, pause/focus and shared battle/field clock on all APIs/hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--matrix", action="store_true")
    group.add_argument("--performance", action="store_true")
    group.add_argument("--clock", action="store_true")
    args = parser.parse_args()
    (clock if args.clock else performance if args.performance else matrix)(args.root)
