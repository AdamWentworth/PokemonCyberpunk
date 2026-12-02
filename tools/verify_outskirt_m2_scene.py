"""Qualify the game's walkable Outskirt scene in runtime and editor."""
from project_renderers import APIS, REFERENCE_API

import argparse
import hashlib
import json
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import (
    ASPECTS, DISPLAY, HOSTS, OVERWORLD_IMPORTS, compare, pixels,
)


PHASES = {"m2-idle": 5, "m2-walk": 45, "m2-run": 25,
          "m2-walk-step-before": 70, "m2-walk-step-up": 75,
          "m2-step-before": 36, "m2-step-up": 38, "m2-ramp": 70,
          "m2-wall": 105, "m2-npc-block": 100, "m2-reset": 130, "m2-focus-lost": 25,
          "m2-resume": 45, "m2-hotplug": 70,
          "m2-mouse-camera": 20, "m2-gamepad-camera": 25,
          "m2-analog-slow": 25, "m2-analog-walk": 25,
          "m2-analog-blend": 25, "m2-analog-run": 25}
# Animation follows measured displacement: ramp contact can briefly add lateral
# velocity to a keyboard walk, and a full stick after hotplug now runs.
ANIMATIONS = {"m2-idle": "idle", "m2-walk": "walk", "m2-run": "run",
              "m2-walk-step-before": "walk", "m2-walk-step-up": "run",
              "m2-step-before": "run", "m2-step-up": "run",
              "m2-ramp": "run", "m2-wall": "idle", "m2-npc-block": "idle", "m2-reset": "idle",
              "m2-focus-lost": "idle", "m2-resume": "walk", "m2-hotplug": "run",
              "m2-mouse-camera": "idle", "m2-gamepad-camera": "idle",
              "m2-analog-slow": "idle", "m2-analog-walk": "walk",
              "m2-analog-blend": "run", "m2-analog-run": "run"}
ANALOG = {"m2-analog-slow": (.2, .5, 1, 2, .625),
          "m2-analog-walk": (.8, 1.6667, 2, -1, 0),
          "m2-analog-blend": (1.5, 3.25, 2, 3, .5),
          "m2-analog-run": (2.0, 4.5, 2, 3, 1.0)}


def visible_content(data: bytes, width: int, height: int) -> dict:
    blue = rust = forecourt = 0
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 3
            r, g, b = data[i:i + 3]
            if .35 * width < x < .65 * width and .3 * height < y < .85 * height:
                blue += b > r * 1.4 and b > g * 1.12 and b > 50
            if .5 * width < x < .95 * width and y < .45 * height:
                rust += r > 90 and r > g * 1.2 and g > b * 1.15
            if .05 * width < x < .32 * width and .6 * height < y < .92 * height:
                forecourt += min(r, g, b) > 115 and max(r, g, b) - min(r, g, b) < 100
    assert blue > 500 and rust > 5000 and forecourt > 5000, (
        width, height, "Wes or Outskirt geometry missing", blue, rust, forecourt)
    return {"wes_blue": blue, "train_rust": rust, "forecourt_light": forecourt}


def check_scene_state(state: dict, aspect: str, phase: str, api: str, host: str, aligned_replay: bool = False) -> None:
    label = f"{aspect}-{phase}-{api}-{host}"
    scene = state["exploration"]
    animation = state["animation"]
    assert (state["schema"] == "phlosion-outskirt-encounter-v1" and
            state["mode"] == "overworld" and state["encounter_count"] == 0), label
    assert state["host"] == host and state["api"] == api, label
    frame_offset = 2 if aligned_replay else int(host == "editor")
    assert state["render_frame"] == PHASES[phase] + frame_offset, label
    if aligned_replay:
        assert "environment" not in state and state["precipitation"]["drops"] == 0, (
            label, "Expected the clear legacy lighting fixture")
    assert (state["width"], state["height"]) == ASPECTS[aspect], label
    assert tuple(item["identity"] for item in state["imports"]) == OVERWORLD_IMPORTS, label
    assert scene["case"] == "outskirt-encounter" and scene["ground"] == 0, label
    assert tuple(scene["viewport"][2:]) == ASPECTS[aspect], label
    assert (animation["state"] == ANIMATIONS[phase] and
            animation["tick"] == scene["tick"]), label
    input_state = scene["input"]
    assert (input_state["playing"] and
            input_state["selected"] == (phase != "m2-mouse-camera") and
            input_state["focus"] == (phase != "m2-focus-lost") and
            input_state["enabled"] == (phase != "m2-focus-lost")), label
    if phase in ("m2-focus-lost", "m2-resume", "m2-hotplug", "m2-gamepad-camera") or phase in ANALOG:
        assert (input_state["synthetic"] and input_state["background_controller_input"] and
                any(device["selected"] and device["name"] == "Phlosion owned replay controller"
                    for device in input_state["devices"])), label
    assert not scene["encounter_requested"], label
    assert scene["support"] == (3 if phase in ("m2-walk-step-up", "m2-step-up", "m2-ramp") else 1), label
    assert scene["sensor"] == (phase in ("m2-walk", "m2-run", "m2-step-before",
                                        "m2-step-up", "m2-walk-step-before",
                                        "m2-walk-step-up", "m2-resume", "m2-hotplug",
                                        "m2-analog-blend", "m2-analog-run")), label
    assert scene["resets"] == (phase == "m2-reset"), label
    player, velocity = scene["player"], scene["velocity"]
    if phase in ("m2-idle", "m2-reset", "m2-mouse-camera", "m2-gamepad-camera"):
        assert (abs(player[0] + 2) < .01 and abs(player[1] - .905) < .02 and
                abs(player[2] - 3) < .01 and
                max(abs(v) for v in velocity) < .01), label
    elif phase in ANALOG:
        amount, speed, base, target, weight = ANALOG[phase]
        assert (abs(input_state["motion_amount"] - amount) < .02 and
                abs(velocity[2] + speed) < .06 and
                abs(player[2] - (3 - speed * 15 / 60)) < .06 and
                animation["base_clip"] == base and
                animation["target_clip"] == target and
                abs(animation["weight"] - weight) < .05), label
    elif phase == "m2-focus-lost":
        assert (abs(player[2] - 2.7) < .02 and
                max(abs(v) for v in velocity) < .01 and
                input_state["move"] == [0, 0]), label
    elif phase == "m2-resume":
        assert (2.2 < player[2] < 2.5 and -2.2 < velocity[2] < -1.8 and
                input_state["move"][1] < -.9), label
    elif phase == "m2-hotplug":
        assert (1.3 < player[2] < 1.5 and -4.6 < velocity[2] < -4.4 and
                input_state["move"][1] < -.9), label
    elif phase == "m2-walk-step-before":
        assert (.89 < player[1] < .92 and .95 < player[2] < 1.05 and
                -2.2 < velocity[2] < -1.8 and scene["support"] == 1), label
    elif phase == "m2-walk-step-up":
        assert (1.0 < player[1] < 1.04 and .8 < player[2] < .9 and
                velocity[2] < -1.8 and scene["support"] == 3), label
    elif phase == "m2-step-before":
        assert (.89 < player[1] < .92 and 1.0 < player[2] < 1.1 and
                velocity[2] < -4 and scene["support"] == 1), label
    elif phase == "m2-step-up":
        assert (.97 < player[1] < 1.01 and .8 < player[2] < .95 and
                velocity[2] < -4 and scene["support"] == 3), label
    elif phase == "m2-walk":
        assert 1.5 < player[2] < 2 and -2.2 < velocity[2] < -1.8, label
    elif phase == "m2-run":
        assert 1.5 < player[2] < 2 and velocity[2] < -4, label
    elif phase == "m2-npc-block":
        npc = scene["npc"]
        assert (abs(npc[0] + 5) < .01 and abs(npc[2] - 3) < .01 and
                .69 < player[0] - npc[0] < .78 and
                abs(player[2] - npc[2]) < .05 and
                abs(velocity[0]) < .05 and scene["can_interact"]), label
    elif phase == "m2-ramp":
        assert (1.5 < player[1] < 2 and -1.5 < player[2] < -1 and
                velocity[2] < -3), label
    else:
        assert (.2 < player[0] < .35 and 1.15 < player[2] < 1.3 and
                abs(velocity[2]) < .1), label
    camera = scene["camera"]
    if phase == "m2-mouse-camera":
        assert (abs(camera["yaw"] + .24) < .001 and
                abs(camera["pitch"] - .36) < .001 and
                abs(camera["desired"] - 6.5) < .001), label
    elif phase == "m2-gamepad-camera":
        assert (-.13 < camera["yaw"] < -.08 and
                abs(camera["pitch"] - .48) < .001 and
                abs(camera["desired"] - 7) < .001), label
    elif phase == "m2-idle":
        assert (abs(camera["yaw"]) < .001 and
                abs(camera["pitch"] - .48) < .001 and
                abs(camera["desired"] - 7) < .001), label


def main(root: Path, phases: tuple[str, ...] = tuple(PHASES), *, aligned_replay: bool = False) -> None:
    assert phases and all(phase in PHASES for phase in phases)
    scene_path = Path(__file__).resolve().parent.parent / "config/scenes/outskirt_overworld_preview.json"
    scene = json.loads(scene_path.read_text(encoding="utf-8"))
    assert scene["schema"] == "pokemon-cyberpunk-outskirt-encounter-v4"
    assert scene["locomotion"] == {"walk_speed": 2.0, "run_speed": 4.5}
    assert scene["camera"] == {
        "pivot_offset": [0.0, 0.45, 0.0], "distance": 7.0,
        "pitch_radians": 0.48, "yaw_radians": 0.0,
        "follow_half_life_seconds": 0.08, "far_plane": 100.0}
    assert len(scene["collision"]["mesh_nodes"]) == 4
    assert {box["name"] for box in scene["collision"]["boxes"]} == {
        "approach", "train-right", "train-left"}
    audit_path = Path("D:/Projects/Research/Pokemon/Colosseum/OutskirtStand/outdoor_collision_audit.json")
    audit_bytes = audit_path.read_bytes()
    samples = json.loads(audit_bytes)["samples"]
    assert all(hit["object"] != "S1_out_mesh_0.002" for hit in samples["-2.0,-0.8"])
    ramp = next(hit["z"] for hit in samples["-2.0,-0.6"]
                if hit["object"] == "S1_out_mesh_0.002")
    forecourt = next(hit["z"] for hit in samples["-2.0,-0.6"]
                     if hit["object"] == "S1_out_mesh_007")
    assert .12 < ramp - forecourt < .18
    report = {"schema": "pokemon-cyberpunk-outskirt-m2-scene-v1",
              "aligned_replay": aligned_replay,
              "scene_sha256": hashlib.sha256(scene_path.read_bytes()).hexdigest(),
              "source_audit_sha256": hashlib.sha256(audit_bytes).hexdigest(),
              "ramp_lip_height": ramp - forecourt,
              "captures": [], "comparisons": []}
    if aligned_replay:
        report["lighting"] = "clear-legacy"
        report["reflections"] = "static"
    captures = {}
    states = {}
    for aspect, phase, api, host in product(ASPECTS, phases, APIS, HOSTS):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        check_scene_state(state, aspect, phase, api, host, aligned_replay)
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe")
                               else "utf-8", errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        viewport = (state["exploration"]["viewport"] if host == "editor"
                    else [0, 0, *ASPECTS[aspect]])
        data = pixels(root / f"{label}.png", viewport)
        metrics = visible_content(data, *ASPECTS[aspect])
        if phase == "m2-npc-block":
            width, height = ASPECTS[aspect]
            warm = 0
            for y in range(int(height * .45), int(height * .78)):
                for x in range(int(width * .37), int(width * .48)):
                    r, g, b = data[(y * width + x) * 3:(y * width + x) * 3 + 3]
                    warm += r > 65 and r > b * 1.3 and .28 * r < g < .9 * r
            assert warm > 600, (label, "Willie missing from blocking frame", warm)
            metrics["willie_warm"] = warm
        captures[(aspect, phase, api, host)] = data
        states[(aspect, phase, api, host)] = state
        report["captures"].append({"label": label,
            "viewport_sha256": hashlib.sha256(data).hexdigest(),
            "player": state["exploration"]["player"],
            "support": state["exploration"]["support"],
            "animation": state["animation"]["state"], "content": metrics})
    for aspect, phase in product(ASPECTS, phases):
        reference = states[(aspect, phase, REFERENCE_API, "runtime")]
        for api, host in product(APIS, HOSTS):
            state = states[(aspect, phase, api, host)]
            for key in ("player", "velocity", "ground", "support", "sensor",
                        "enter", "stay", "exit", "resets", "camera"):
                assert state["exploration"][key] == reference["exploration"][key], (
                    aspect, phase, api, host, key)
            assert state["animation"] == reference["animation"], (
                aspect, phase, api, host, "animation")
        for host in HOSTS:
            baseline = captures[(aspect, phase, REFERENCE_API, host)]
            for api in APIS[1:]:
                difference = compare(baseline, captures[(aspect, phase, api, host)])
                assert (difference["mae_8bit"] <= 1 and
                        difference["changed_over_8_ratio"] <= .05), (
                        aspect, phase, host, api, difference)
                report["comparisons"].append(
                    {"aspect": aspect, "phase": phase, "host": host, "api": api,
                     **difference})
        for api in APIS:
            runtime = captures[(aspect, phase, api, "runtime")]
            editor = captures[(aspect, phase, api, "editor")]
            difference = compare(runtime, editor)
            max_delta = 0 if runtime == editor else max(abs(a - b) for a, b in zip(runtime, editor))
            difference["max_channel_delta_8bit"] = max_delta
            if aligned_replay and api == "vulkan":
                # Isolated one-value changes also occur across repeated native runs.
                assert max_delta <= 1 and difference["mae_8bit"] <= .001, (aspect, phase, api, difference)
            else:
                assert max_delta == 0, (aspect, phase, api, difference)
            report["comparisons"].append(
                {"aspect": aspect, "phase": phase, "host": "runtime/editor",
                 "api": api, **difference})
    report_name = "report.json" if len(phases) == len(PHASES) else f"report-{'-'.join(phases)}.json"
    (root / report_name).write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(report['captures'])} M2 scene captures, "
          f"{len(report['comparisons'])} image comparisons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("phases", nargs="*")
    parser.add_argument("--aligned-replay", action="store_true", help="Check matching startup frames with the Qt field fixture.")
    args = parser.parse_args()
    if any(phase not in PHASES for phase in args.phases):
        parser.error("Unknown M2 capture phase.")
    main(args.root, tuple(args.phases) or tuple(PHASES), aligned_replay=args.aligned_replay)
