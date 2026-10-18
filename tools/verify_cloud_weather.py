"""W3 weather content, shared field/battle state and existing renderer parity gates."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, BATTLE_IMPORTS, compare, pixels
from verify_sky_weather import PRESETS, check_environment
from verify_sky_weather_battle import actor_region, check_actor_response, check_native_response
from verify_sky_weather_clock import rows, log_text

WEATHER = ("clear", "cloudy", "overcast")
COVERAGE = {"clear": 0, "cloudy": .5, "overcast": .93}


def check_weather(environment, clear, weather):
    coverage = COVERAGE[weather]
    assert environment["enabled"] and environment["cloud_layers_enabled"], "weather rendering disabled"
    assert abs(environment["cloud_coverage"]-coverage) < 1e-6, "wrong cloud coverage"
    assert environment["sun_direction"] == clear["sun_direction"], "weather moved the sun"
    assert environment["moon_direction"] == clear["moon_direction"], "weather moved the moon"
    packet = environment["uniforms"]
    assert len(packet) in (12, 19) and all(len(row) == 4 for row in packet), "obsolete cloud packet"
    assert all(math.isfinite(v) for row in packet for v in row), "non-finite weather packet"
    assert all(v == 0 for row in environment["point_lights"] for v in row), "unplaced fixtures returned"
    if weather == "clear":
        assert packet[9:12] == [[0, 0, 0, 0]]*3, "clear sky retained cloud layers"
    else:
        assert 0 < packet[9][0] <= 1 and 0 < packet[9][1] <= 4
        assert all(0 <= value < 1 for value in packet[10]), "wind displacement lost periodic bounds"
        assert packet[10] == environment["cloud_offsets"], "wind did not reach the renderer"
        assert environment["haze_density"] > clear["haze_density"], "weather haze missing"
        assert environment["ambient"] != clear["ambient"], "weather ambient response missing"
        for source in ("sun_radiance", "moon_radiance"):
            if max(clear[source]) > 0:
                ratio = max(environment[source])/max(clear[source])
                low, high = ((.60, .70) if weather == "cloudy" else (.30, .40))
                assert low < ratio < high, (source, "incoherent weather attenuation", ratio)


def check_cloud_visibility(on, off, weather):
    result = compare(off, on)
    threshold = .02 if weather == "cloudy" else .08
    assert result["changed_over_8_ratio"] > threshold, (weather, "cloud layers missing", result)
    return result


def verify(root):
    states, images = {}, {}
    report = {"schema": "cyberpunk-cloud-weather-w3", "captures": 0, "parity": {},
              "native_night_response": {}, "weather_response": {}}
    for view, weather, aspect, preset, api, host in product(("field", "battle"), WEATHER, ASPECTS, PRESETS, APIS, HOSTS):
        label = f"{aspect}-{preset}-{api}-{host}"
        capture = root/view/weather/label
        state = json.loads(capture.with_suffix(".json").read_text(encoding="utf-8-sig"))
        assert (state["api"], state["host"]) == (api, host), capture
        assert (state["width"], state["height"]) == ASPECTS[aspect], capture
        if view == "battle":
            assert state["mode"] == "battle" and state["battle"]["rules"]["screen"] == "command"
            assert tuple(asset["identity"] for asset in state["imports"]) == BATTLE_IMPORTS
            assert [a["display_name"] for a in state["battle"]["actors"]] == [
                "Umbreon", "Espeon", "Zigzagoon", "Poochyena", "Wes", "Rider Willie"]
        scene = state["battle"] if view == "battle" else state["exploration"]
        states[view, weather, aspect, preset, api, host] = state
        images[view, weather, aspect, preset, api, host] = pixels(capture.with_suffix(".png"), scene["viewport"])
        report["captures"] += 1

    for view, aspect, preset, api, host in product(("field", "battle"), ASPECTS, PRESETS, APIS, HOSTS):
        key = view, "clear", aspect, preset, api, host
        clear = states[key]
        check_environment(clear["environment"], preset)
        for weather in WEATHER:
            other = states[view, weather, aspect, preset, api, host]
            check_weather(other["environment"], clear["environment"], weather)
            assert other["exploration"] == clear["exploration"], "weather changed field gameplay"
            assert other["imports"] == clear["imports"], "weather changed imports"
            if view == "battle":
                assert other["battle"] == clear["battle"], "weather changed battle gameplay"
                field = states["field", weather, aspect, preset, api, host]
                assert other["environment"] == field["environment"], "field/battle weather differs at equal time"
            if weather != "clear":
                response = compare(images[key], images[view, weather, aspect, preset, api, host])
                assert response["changed_over_8_ratio"] > .01, "weather did not change the scene"
                report["weather_response"][f"{view}/{weather}/{aspect}/{preset}/{api}/{host}"] = response

    for weather, aspect, api, host in product(WEATHER, ASPECTS, APIS, HOSTS):
        state = states["battle", weather, aspect, "noon", api, host]
        width, height = ASPECTS[aspect]
        for actor in state["battle"]["actors"]:
            day, night = [actor_region(images["battle", weather, aspect, p, api, host], width, height,
                                      state["battle"]["camera"], actor) for p in ("noon", "night")]
            check_actor_response(day, night)
            if actor["display_name"] in ("Espeon", "Umbreon", "Poochyena"):
                report["native_night_response"][f"{weather}/{aspect}/{api}/{host}/{actor['display_name']}"] = (
                    check_native_response(day, night, actor["display_name"]))

    for view, weather, aspect, preset in product(("field", "battle"), WEATHER, ASPECTS, PRESETS):
        reference = images[view, weather, aspect, preset, REFERENCE_API, "runtime"]
        for api, host in product(APIS, HOSTS):
            result = compare(reference, images[view, weather, aspect, preset, api, host])
            assert result["mae_8bit"] < 3.5 and result["changed_over_8_ratio"] < .07, (view, weather, aspect, preset, api, host, result)
            report["parity"][f"{view}/{weather}/{aspect}/{preset}/{api}/{host}"] = result
    (root/"cloud-weather-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print(f"PASS {report['captures']} W3 captures: weather, shared inputs, native characters and API/host parity")
    return report


def verify_layers(root):
    report = {"schema": "cyberpunk-cloud-layer-controls", "visibility": {}, "parity": {}}
    images = {}
    for weather, aspect, preset, api in product(("cloudy", "overcast"), ASPECTS, PRESETS, APIS):
        label = f"{aspect}-{preset}-{api}-editor"
        states = []
        for variant in ("on", "off"):
            path = root/f"sky-{variant}"/weather/label
            state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
            assert state["environment"]["cloud_layers_enabled"] == (variant == "on")
            states.append(state)
            scene = state.get("exploration", state.get("state"))
            images[weather, aspect, preset, api, variant] = pixels(path.with_suffix(".png"), scene["viewport"])
        assert states[0].get("exploration", states[0].get("state")) == states[1].get("exploration", states[1].get("state")), "cloud controls changed the camera or scene"
        a, b = [dict(s["environment"]) for s in states]
        del a["cloud_layers_enabled"], b["cloud_layers_enabled"]
        assert a == b, "cloud controls changed weather lighting or wind"
        report["visibility"][f"{weather}/{aspect}/{preset}/{api}"] = check_cloud_visibility(
            images[weather, aspect, preset, api, "on"], images[weather, aspect, preset, api, "off"], weather)
    for weather, aspect, preset, variant in product(("cloudy", "overcast"), ASPECTS, PRESETS, ("on", "off")):
        reference = images[weather, aspect, preset, REFERENCE_API, variant]
        for api in APIS:
            result = compare(reference, images[weather, aspect, preset, api, variant])
            assert result["mae_8bit"] < 3.5 and result["changed_over_8_ratio"] < .07, (weather, aspect, preset, api, result)
            report["parity"][f"{weather}/{aspect}/{preset}/{variant}/{api}"] = result
    (root/"cloud-layer-controls-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS 72 cloud-layer controls: visible clouds, identical weather lighting and API parity")


def verify_clock(root, day_seconds=12, weather_seconds=12):
    report = []
    for path in sorted(root.glob("*.log")):
        all_rows = rows(path)
        trace = [r for r in all_rows if r["phase"] != "released"]
        if not trace:
            continue
        assert not any(token in log_text(path) for token in ("VUID-", "Validation Error", "DEVICE_REMOVED"))
        assert {"field", "battle"} <= {r["phase"] for r in trace}, "field/battle/return was not exercised"
        elapsed = ((trace[0]["hour"]-12) % 24)*day_seconds/24
        freezes = 0
        previous = None
        for current in trace:
            assert current["enabled"] and current["cycling"] and current["weather_cycling"]
            assert current["weather_seed"] == 417 and current["allocation_failures"] == 0
            if previous:
                delta = (current["hour"]-previous["hour"]) % 24
                if abs(delta-24) < 1e-8:
                    delta = 0
                assert delta <= 24/day_seconds/60+1e-6, "accepted world time jumped"
                if not current["active"]:
                    assert delta < 1e-8 and current["cloud_coverage"] == previous["cloud_coverage"], "inactive weather advanced"
                    freezes += 1
                elapsed += delta*day_seconds/24
            expected = .93*(.5-.5*math.cos((.15+elapsed/weather_seconds)*math.tau))
            assert abs(current["cloud_coverage"]-expected) < 1e-6, (path, "weather reset or drifted", current, expected)
            previous = current
        assert freezes >= 100 and elapsed > weather_seconds, "pause/focus/full loop coverage missing"
        cover = [r["cloud_coverage"] for r in trace]
        assert min(cover) < .01 and max(cover) > .92, "weather never traversed clear and overcast"
        if path.stem.endswith("runtime"):
            release = [r for r in all_rows if r["phase"] == "released"]
            assert len(release) == 1 and release[0]["pending_scopes"] == 0
            assert release[0]["reclaimed_bytes"] >= 2048*290*4, "layered atmosphere atlas was not reclaimed"
        report.append({"log": path.name, "frames": len(trace), "inactive_frames": freezes,
                       "active_seconds": elapsed, "coverage_range": [min(cover), max(cover)]})
    assert len(report) == 6, "expected all APIs and both hosts for weather clock qualification"
    (root/"weather-clock-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS six weather clock traces: full loop, focus/pause, battle/return and shared time")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--layers", action="store_true")
    parser.add_argument("--clock", action="store_true")
    args = parser.parse_args()
    if args.layers:
        verify_layers(args.root)
    elif args.clock:
        verify_clock(args.root)
    else:
        verify(args.root)
