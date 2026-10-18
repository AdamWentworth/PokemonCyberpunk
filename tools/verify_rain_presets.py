"""Validate resolved rain presets, gameplay content, dry controls and renderer parity."""
from project_renderers import APIS, REFERENCE_API
from verify_weather_audio import check_audio_voices
import argparse
import json
import math
from itertools import product
from pathlib import Path
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, BATTLE_IMPORTS, OVERWORLD_IMPORTS, compare
from verify_rain_weather import check_rain, load, visible_rain, rain_for_coverage
from verify_sky_weather_clock import log_text, rows, verify as verify_clocks
from verify_sky_weather_performance import summarize
from verify_sky_weather_battle import actor_region, check_actor_response, check_native_response


def check_resolved(actual, expected):
    assert actual.keys() == expected.keys(), (actual.keys(), expected.keys())
    for field, value in expected.items():
        if isinstance(value, dict):
            check_resolved(actual[field], value)
        else:
            assert abs(actual[field]-value) < 1e-6, (field, actual[field], value)


def check_contacts(rain):
    assert rain['impact_model'] == 'drop-contacts/v1'
    assert rain['impact_atlas'] == 'cyberpunk-rain-dance-contact-v1'
    assert rain['max_impact_quads'] == 1701
    assert rain['max_spray_quads'] == 648 and rain['max_contact_quads'] == 2430
    assert rain['max_glow_quads'] == 81 and rain['max_mist_quads'] == 784
    assert rain['max_queries'] == 1345 and 0 <= rain['queries'] <= 1345
    assert rain['mist_texture'] == 'cyberpunk-rain-dance-mist-v1'
    assert 0 <= rain['glow_quads'] <= rain['impacts']
    assert 0 <= rain['mist_quads'] <= 784
    assert rain['solid_impacts'] + rain['water_impacts'] == rain['impacts']
    assert 0 <= rain['impact_quads'] <= rain['impacts']*21 <= 1701
    assert 0 <= rain['spray_quads'] <= rain['impacts']*8 <= 648
    assert rain['total_contact_quads'] == rain['impact_quads'] + rain['spray_quads'] + rain['glow_quads']
    assert rain['impacts'] <= rain['total_contact_quads'] <= 2430
    if rain['resolved']['visual']['spray_opacity'] == 0:
        assert rain['spray_quads'] == 0
    for role in ('mist', 'glow'):
        if rain['resolved']['visual'][role+'_opacity'] == 0:
            assert rain[role+'_quads'] == 0
    assert 0 <= rain['new_impacts'] <= 81
    contacts = rain['contacts']
    assert len(contacts) == rain['impacts'] and len({hit['id'] for hit in contacts}) == len(contacts)
    assert sum(hit['water'] > 0 for hit in contacts) == rain['water_impacts']
    for hit in contacts:
        assert 0 <= hit['age'] < rain['resolved']['visual']['impact_lifetime']
        assert 0 <= hit['water'] <= 1
        assert len(hit['point']) == len(hit['normal']) == 3
        assert all(math.isfinite(n) for n in (*hit['point'], *hit['normal']))
        assert abs(sum(n*n for n in hit['normal'])-1) < .001 and hit['normal'][1] >= .4


def verify(root, times=("noon", "sunset", "night"), profiles=("light", "steady", "heavy"), aspects=ASPECTS):
    config = json.loads((Path(__file__).resolve().parents[1]/"config/environment/rain_presets.json").read_text())
    report = {"captures": 0, "parity": {}, "profile_response": {}}
    states, images = {}, {}
    for view, profile, aspect, time, api, host in product(
            ("field", "battle"), (*profiles, "dry"), aspects, times, APIS, HOSTS):
        label = f"{aspect}-{time}-{api}-{host}"
        path = root/view/profile/label
        state, image = load(path)
        assert (state["api"], state["host"]) == (api, host), "wrong host/backend"
        assert not any(x in log_text(path.with_suffix(".log")) for x in ("VUID-", "Validation Error", "DEVICE_REMOVED"))
        rain = state["precipitation"]
        expected = "steady" if profile == "dry" else profile
        assert rain["preset"] == expected, (view, label, expected, rain["preset"], "wrong selected rain preset")
        # C++ floats are compared numerically against authored JSON decimal values.
        check_resolved(rain["resolved"],config["presets"][expected])
        check_rain(state, "clear" if profile == "dry" else "overcast")
        check_contacts(rain)
        if profile == 'dry':
            assert rain['mist_quads'] == rain['glow_quads'] == 0
        elif profile in ('steady', 'heavy'):
            assert rain['mist_quads'] > 0 and rain['glow_quads'] > 0
        bands=rain["band_drops"]
        assert len(bands)==3 and sum(bands)==rain["drops"] and all(0<=n<=405 for n in bands)
        assert rain["streak_atlas"]=="cyberpunk-rain-dance-streak-v1"
        check_audio_voices(state["weather_audio"])
        assert state["weather_audio"]["sample_frames"] > 0
        if view == "battle":
            assert state["mode"] == "battle"
            assert tuple(asset["identity"] for asset in state["imports"]) == BATTLE_IMPORTS
            assert len(state["battle"]["actors"]) >= 4
            assert state["animation"]["base_clip"] >= 0 and state["animation"]["tick"] > 0, "battle handoff lost the field animation pose"
        else:
            assert state["mode"] == "overworld" and tuple(asset["identity"] for asset in state["imports"]) == OVERWORLD_IMPORTS, "field content absent"
        key = (view, profile, aspect, time, api, host)
        states[key], images[key] = state, image
        report["captures"] += 1
    for view, aspect, time, api, host in product(("field", "battle"), aspects, times, APIS, HOSTS):
        dry = states[view, "dry", aspect, time, api, host]
        for profile in profiles:
            key = (view, profile, aspect, time, api, host)
            state = states[key]
            for field in ("battle", "exploration", "animation", "imports"):
                assert state.get(field) == dry.get(field), (key, "profile changed gameplay/content", field)
            report["profile_response"]["/".join(key)] = visible_rain(images[key], images[view, "dry", aspect, time, api, host])
        if all(p in profiles for p in ("light", "steady", "heavy")):
            counts = [states[view, p, aspect, time, api, host]["precipitation"]["drops"] for p in ("light", "steady", "heavy")]
            assert 0 < counts[0] < counts[1] < counts[2], ("density ordering", counts)
            assert counts[0] < counts[1]*.55 and counts[2] > counts[1]*1.4, ("profiles need clearer population contrast", counts)
            difference = compare(images[view, "steady", aspect, time, api, host], images[view, "heavy", aspect, time, api, host])
            assert difference["mae_8bit"] > .005, "heavy profile indistinguishable"
    for profile, aspect, time, api, host in product((*profiles, "dry"), aspects, times, APIS, HOSTS):
        field = states["field", profile, aspect, time, api, host]
        battle = states["battle", profile, aspect, time, api, host]
        assert field["environment"] == battle["environment"], "field/battle weather differs at equal time"
        assert field["precipitation"]["resolved"] == battle["precipitation"]["resolved"]
    if "noon" in times and "night" in times:
        for profile, aspect, api, host in product(profiles, aspects, APIS, HOSTS):
            state = states["battle", profile, aspect, "noon", api, host]
            width, height = ASPECTS[aspect]
            for actor in state["battle"]["actors"]:
                day, night = [actor_region(images["battle", profile, aspect, time, api, host], width, height,
                                          state["battle"]["camera"], actor) for time in ("noon", "night")]
                check_actor_response(day, night)
                if actor["display_name"] in ("Espeon", "Umbreon", "Poochyena"):
                    check_native_response(day, night, actor["display_name"])
    for view, profile, aspect, time in product(("field", "battle"), (*profiles, "dry"), aspects, times):
        reference = images[view, profile, aspect, time, REFERENCE_API, "runtime"]
        for api, host in product(APIS, HOSTS):
            key = (view, profile, aspect, time, api, host)
            error = compare(reference, images[key])
            assert error["mae_8bit"] < 3.5 and error["changed_over_8_ratio"] < .07, (key, error)
            report["parity"]["/".join(key)] = error
    (root/"rain-presets-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print(f"PASS {report['captures']} rain preset captures: configuration, bounds, content, dry controls and API/host parity")
    return report


def check_weather_strength(row):
    if row['weather_cycling']:
        period, phase = row['weather_cycle_seconds'], row['weather_cycle_position']
        assert period > 0 and 0 <= phase < period
        expected = .5-.5*math.cos(phase/period*math.tau)
        assert abs(row['rain_intensity']-expected) < 1e-9, 'rain cycle strength/phase mismatch'
        assert abs(row['cloud_coverage']-.93*expected) < 1e-9, 'rain cycle cloud/phase mismatch'
    else:
        assert abs(row['rain_intensity']-rain_for_coverage(row['cloud_coverage'])) < 1e-6


def state_cases(root, profile="heavy", interior=False):
    config = json.loads((Path(__file__).resolve().parents[1]/"config/environment/rain_presets.json").read_text())["presets"][profile]
    report = {}
    phases = ("entry", "returned") if interior else ("clock",)
    for phase, api, host in product(phases, APIS, HOSTS):
        path = root/phase/f"16x9-resolving-{api}-{host}" if interior else root/f"16x9-cycle-{api}-{host}"
        state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
        trace = [r for r in rows(path.with_suffix(".log")) if r["phase"] != "released"]
        assert trace and all(r["rain_preset"] == profile for r in trace), "selection lost across phases"
        assert state["precipitation"]["preset"] == profile
        check_contacts(state["precipitation"])
        for row in trace:
            check_resolved(row["rain_resolved"],config)
            check_weather_strength(row)
            assert 0 <= row["surface_wetness"] <= 1 and 0 <= row["puddle_amount"] <= 1
            a = row["weather_audio"];shelter = a["shelter"];rain = row["rain_intensity"]
            expected = config["audio"]
            if a["sample_frames"] == 0:
                assert a["voices"] == 0 and a["rain_gain"] == a["wash_gain"] == 0
                continue
            check_audio_voices(a)
            assert abs(a["rain_gain"]-rain**expected["detail_exponent"]*(1-shelter)*expected["detail_gain"]*expected["mix_gain"]) < 1e-6
            assert abs(a["wash_gain"]-rain**expected["body_exponent"]*(1-shelter)*expected["body_gain"]*expected["mix_gain"]) < 1e-6
            assert abs(a["muffled_gain"]-rain**expected["detail_exponent"]*shelter*expected["muffled_detail_gain"]*expected["mix_gain"]) < 1e-6
            assert abs(a["muffled_wash_gain"]-rain**expected["body_exponent"]*shelter*expected["muffled_body_gain"]*expected["mix_gain"]) < 1e-6
        for previous, current in zip(trace, trace[1:]):
            delta = current["precipitation_seconds"]-previous["precipitation_seconds"]
            assert 0 <= delta < .02, "shared precipitation clock jumped"
            if not current["active"]:
                assert delta == 0 and current["surface_wetness"] == previous["surface_wetness"]
                assert current["weather_audio"]["sample_frames"] == previous["weather_audio"]["sample_frames"]
        if interior:
            inside = state["exploration"]["interior"]["inside"]
            assert inside == (phase == "entry")
            a = state["weather_audio"]
            if inside:
                assert state["precipitation"]["drops"] == state["precipitation"]["impacts"] == 0
                assert state["precipitation"]["spray_quads"] == 0
                assert state["precipitation"]["mist_quads"] == state["precipitation"]["glow_quads"] == 0
                assert not state.get("environment", {}).get("enabled", False)
                assert a["muffled_gain"] > a["rain_gain"]
            else:
                assert state["precipitation"]["drops"] > 0 and state["surfaces"]["visible_amount"] > 0
                assert state["precipitation"]["mist_quads"] > 0 and state["precipitation"]["glow_quads"] > 0
                assert a["rain_gain"] > a["muffled_gain"]
        else:
            assert {"field", "battle"} <= {r["phase"] for r in trace}
            assert sum(not r["active"] for r in trace) >= 60, "missing focus/pause cases"
            assert min(r["rain_intensity"] for r in trace) < 1e-9 and max(r["rain_intensity"] for r in trace) > 1-1e-9
        report[f"{phase}/{api}/{host}"] = {"frames": len(trace), "profile": profile}
    if not interior:
        verify_clocks(root,120,("field", "battle"),True)
    (root/"rain-preset-state-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"PASS {len(report)} {profile} rain selection/audio/clock cases" + (" with interior/return suppression" if interior else " with field/battle and focus/pause"))
    return report


def transitions(root):
    config=json.loads((Path(__file__).resolve().parents[1]/"config/environment/rain_presets.json").read_text())["presets"]
    report={}
    for api,host in product(APIS,HOSTS):
        path=root/f"16x9-noon-{api}-{host}"
        state=json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
        trace=[r for r in rows(path.with_suffix(".log")) if r["phase"]!="released"]
        assert trace[0]["rain_preset"]=="steady"
        changes=[i for i in range(1,len(trace)) if trace[i]["rain_preset"]!=trace[i-1]["rain_preset"]]
        assert len(changes)==1 and trace[changes[0]]["rain_preset"]=="heavy", (api,host,"shortcut/guards failed",changes)
        assert any(r["rain_transitioning"] for r in trace) and not trace[-1]["rain_transitioning"]
        check_resolved(trace[-1]["rain_resolved"],config["heavy"])
        frozen=0
        for a,b in zip(trace,trace[1:]):
            assert 0<=b["precipitation_seconds"]-a["precipitation_seconds"]<.02
            assert b["rain_resolved"]["visual"]["density_scale"]>=a["rain_resolved"]["visual"]["density_scale"]
            if not b["active"]:
                frozen+=1
                assert a["rain_resolved"]==b["rain_resolved"] and a["precipitation_seconds"]==b["precipitation_seconds"]
            audio=b["weather_audio"];settings=b["rain_resolved"]["audio"]
            check_audio_voices(audio, allow_stopped=True)
            assert 0<=audio["peak"]<.4
            if audio["active"]:
                assert abs(audio["rain_gain"]-(1-audio["shelter"])*settings["detail_gain"]*settings["mix_gain"])<1e-6
        assert frozen>=60 and state["precipitation"]["preset"]=="heavy"
        check_resolved(state["precipitation"]["resolved"],config["heavy"])
        report[f"{api}/{host}"]={"frames":len(trace),"frozen_frames":frozen,"selection_changes":len(changes)}
    (root/"rain-transition-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print("PASS six native Ctrl+Delete transitions with repeat/text/focus guards, pause/focus freezing and coordinated audio")
    return report


def profile_cost(root, preserve_steady=False, baseline_phase="w4"):
    failures, reports = [], {}
    # Read raw captures on every run; a failed rerun must not reuse an older pass report.
    for profile in ("committed-steady", "light", "steady", "heavy"):
        report = {"surface": [1920, 1080], "warm_frames": [30, 229], "gpu_delta_budget_ms": 1.5,
                  "cpu_delta_budget_ms": 2, "captures": {}}
        for time, api in product(("noon", "night"), APIS):
            entry, states = {}, []
            for variant in ("off", "on"):
                path = root/profile/f"perf-{variant}"/f"16x9-{time}-{api}-runtime.log"
                state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
                check_rain(state, "overcast", variant == "off")
                assert (state["width"], state["height"], state["api"], state["host"]) == (1920, 1080, api, "runtime")
                states.append(state)
                timing = rows(path, "[BattlePerformance] ")
                assert not any(r["stage"] == "trace-overflow" for r in timing), path
                assert not any(x in log_text(path) for x in ("VUID-", "Validation Error", "DEVICE_REMOVED")), path
                entry[variant] = {
                    "gpu": summarize([r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30 <= r["frame"] < 230]),
                    "cpu": summarize([r["ms"] for r in timing if r["stage"] == "host-frame" and 30 <= r["tick"] < 230])}
            for field in ("environment", "exploration", "animation", "imports", "weather_audio"):
                assert states[0][field] == states[1][field], (profile, time, api, field, "on/off conditions changed")
            for kind in ("gpu", "cpu"):
                delta = entry["on"][kind]["median_ms"]-entry["off"][kind]["median_ms"]
                entry[f"{kind}_median_delta_ms"] = delta
                if delta > report[f"{kind}_delta_budget_ms"]:
                    failures.append({"profile": profile, "capture": f"{time}/{api}", "gate": f"{kind}_on_off", "delta_ms": delta})
                for variant in ("on", "off"):
                    if entry[variant][kind]["max_ms"] >= 50:
                        failures.append({"profile": profile, "capture": f"{time}/{api}", "gate": f"{kind}_hitch", "variant": variant,
                                         "max_ms": entry[variant][kind]["max_ms"]})
            report["captures"][f"{time}/{api}"] = entry
        report["passed"] = not any(f["profile"] == profile for f in failures)
        (root/profile/"rain-performance-report.json").write_text(json.dumps(report, indent=2)+"\n")
        reports[profile] = report
    baseline = reports.pop("committed-steady")
    config = json.loads((Path(__file__).resolve().parents[1]/"config/environment/rain_presets.json").read_text())["presets"]
    result = {"baseline": "committed W4 steady", "engine": "5c14320233c043c078db99cd056747135472c9bd",
              "game": "2fb2bff35e9c37f4ab9fed6a53e11283700256b7", "profiles": {}, "steady_calibration": {}, "gpu_budget_ms": 1.5, "cpu_budget_ms": 2}
    if baseline_phase == "r2":
        result.update(baseline="committed R2 steady", engine="01dee02546ca5ff2fdcf3a67e932525529941b49",
                      game="2688c84c658bd8bd587702e592df97cd13f6e6c3")
    result.update(captures=48, warm_frames=[30, 229], hitch_budget_ms=50,
                  preserve_steady=preserve_steady,
                  method="Raw matched full GPU-frame and CPU host-frame captures; reports are regenerated even when timing gates fail.")
    for time, api in product(("noon", "night"), APIS):
        label = f"16x9-{time}-{api}-runtime"
        old, reference = load(root/"committed-steady/perf-on"/label)
        state, image = load(root/"steady/perf-on"/label)
        fields=("environment", "exploration", "animation", "imports")+(("weather_audio",) if preserve_steady else ())
        for field in fields:
            assert state[field] == old[field], (label, field, "steady baseline state changed")
        error = compare(reference, image)
        if preserve_steady:
            assert error["mae_8bit"] == 0, (label, "steady baseline pixels changed", error)
        result["steady_calibration"][f"{time}/{api}"] = error
    for profile, time, api in product(reports, ("noon", "night"), APIS):
        key = f"{time}/{api}";entry = reports[profile]["captures"][key]
        steady = baseline["captures"][key]
        for variant in ("on", "off"):
            state = json.loads((root/profile/f"perf-{variant}"/f"16x9-{time}-{api}-runtime.json").read_text(encoding="utf-8-sig"))
            assert state["precipitation"]["preset"] == profile
            check_resolved(state["precipitation"]["resolved"],config[profile])
        deltas = {}
        for kind in ("gpu", "cpu"):
            delta = entry["on"][kind]["median_ms"]-steady["on"][kind]["median_ms"]
            if delta > result[f"{kind}_budget_ms"]:
                failures.append({"profile": profile, "capture": key, "gate": f"{kind}_versus_committed", "delta_ms": delta})
            deltas[f"{kind}_median_delta_ms"] = delta
        result["profiles"][f"{profile}/{key}"] = deltas
    result["passed"], result["failures"] = not failures, failures
    (root/"rain-profile-cost-report.json").write_text(json.dumps(result,indent=2)+"\n")
    assert not failures, ("Rain timing qualification failed; see rain-profile-cost-report.json", failures)
    print(f"PASS all profile increments against {result['baseline']}, on/off budgets and 50 ms warm-frame hitch gate")
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--times", nargs="+", choices=("noon", "sunset", "night"), default=("noon", "sunset", "night"))
    parser.add_argument("--profiles", nargs="+", choices=("light", "steady", "heavy"), default=("light", "steady", "heavy"))
    parser.add_argument("--aspects", nargs="+", choices=tuple(ASPECTS), default=tuple(ASPECTS))
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--clock", action="store_true")
    group.add_argument("--interior", action="store_true")
    group.add_argument("--performance", action="store_true")
    group.add_argument("--transitions", action="store_true")
    parser.add_argument("--profile", choices=("light", "steady", "heavy"), default="heavy")
    parser.add_argument("--preserve-steady", action="store_true", help="Require exact W4 steady pixels/audio for the initial R1 calibration")
    parser.add_argument("--baseline-phase", choices=("w4", "r2"), default="w4",
                        help="Committed source baseline used for the matched performance captures")
    args = parser.parse_args()
    if args.performance:
        profile_cost(args.root,args.preserve_steady,args.baseline_phase)
    elif args.transitions:
        transitions(args.root)
    elif args.clock or args.interior:
        state_cases(args.root, args.profile, args.interior)
    else:
        verify(args.root, args.times, args.profiles, args.aspects)
