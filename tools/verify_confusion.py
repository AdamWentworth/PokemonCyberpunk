"""Check Confusion's distinct attack/damage presentation on every native API."""
from project_renderers import APIS, REFERENCE_API

import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels
from verify_umbreon_battle import native_chest


PHASES = ("confusion-lead", "confusion-attack", "confusion-preimpact",
          "confusion-hit-onset", "confusion-damage", "confusion-launch",
          "confusion-recoil", "confusion-recovery")
FRAMES = {"confusion-lead": 105, "confusion-attack": 190,
          "confusion-preimpact": 308, "confusion-hit-onset": 323,
          "confusion-damage": 330, "confusion-launch": 334,
          "confusion-recoil": 350, "confusion-recovery": 380}

# Binary-derived camera_program_spec replay from the production stream's
# initial seed 64, native model bounds and scene descriptors. Native RAM
# fixtures independently qualify the oracle used to freeze these values.
CONFUSION_CAMERA_PROGRAMS = {
    "attack": {"origin": (-3.5, 0.0, 2.625), "start_delay": 54,
               "radius": 38.68733215332031, "height": 6.729857921600342,
               "yaw": (1.0880861282348633, 1.0880861282348633),
               "duration": 210, "fov": 28.491334915161133,
               "key_frames": ((0, 130), (130, 210)),
               "motion": 3, "pattern": 5, "rng": (63179678, 6)},
    "damage": {"origin": (3.5, 0.0, 2.625), "start_delay": 198,
               "radius": 40.604095458984375, "height": 8.3521728515625,
               "yaw": (-0.9072370529174805, -0.8928919434547424),
               "duration": 190, "fov": 21.91756820678711,
               "key_frames": ((0, 190), (190, 358)),
               "motion": 2, "pattern": 10, "rng": (590274527, 13)},
}

# Native animated-spine integration target approved against the staged render.
# The procedural RNG/eye/FOV program above is independently specified; this
# target is a scene-animation binding golden, not a retail trace identity.
CONFUSION_TARGET_GOLDENS = {
    # Planted forepaws balance the native chest within the SV limb reach.
    "confusion-attack": (-3.6019473076, .2789450586, 2.5771565437),
    "confusion-preimpact": (3.0474450588, .4361276925, 2.6855375767),
    "confusion-hit-onset": (3.0651795864, .4571774006, 2.6353180408),
    "confusion-damage": (3.0683944225, .4600872397, 2.6201725006),
    "confusion-launch": (3.3261682987, .6085423827, 2.6040899754),
    "confusion-recoil": (4.7944273949, .7591302395, 2.6072351933),
    "confusion-recovery": (5.8061614037, .3155696094, 2.5810682774),
}


def native_move_eye(program: dict, action_delay: int) -> tuple[float, float, float]:
    frames = max(0, action_delay - program["start_delay"] + 2)
    progress = min(1.0, frames / program["duration"])
    yaw = program["yaw"][0] + (program["yaw"][1] - program["yaw"][0]) * progress
    x, y, z = program["origin"]
    return (x + math.sin(yaw) * program["radius"] / 10,
            y + program["height"] / 10,
            z + math.cos(yaw) * program["radius"] / 10)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("--phases", nargs="+", choices=PHASES, default=PHASES)
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=ASPECTS)
    parser.add_argument("--apis", nargs="+", choices=APIS, default=APIS)
    parser.add_argument("--hosts", nargs="+", choices=HOSTS, default=HOSTS)
    args = parser.parse_args()
    report = {"schema": "pokemon-cyberpunk-confusion-parity-v1",
              "captures": [], "comparisons": []}
    camera_asset = Path(__file__).resolve().parents[1] / \
        "config/scenes/outskirt_confusion_camera.json"
    camera_record = json.loads(camera_asset.read_text(encoding="utf-8"))
    camera_samples = camera_record["samples"]
    assert camera_record["source_trace_sha256"] == \
        "b9285b0951dd95e514d8591e1b2bd58e2f2b21a6603a35b27a5ec44b84c23221"
    assert len(camera_samples) == 430
    assert camera_samples[52][6] > 63 and camera_samples[53][6] < 37
    assert camera_samples[196][3] < 0 and camera_samples[197][3] > 0
    captures = {}
    states = {}
    for aspect, phase, api, host in product(
            args.aspects, args.phases, args.apis, args.hosts):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((args.root / f"{label}.json").read_text(encoding="utf-8"))
        battle = state["battle"]
        rules = battle["rules"]
        encounter = battle["encounter"]
        assert state["mode"] == "battle" and state["api"] == api and \
            state["host"] == host and state["render_frame"] == \
            FRAMES[phase] + (host == "editor"), label
        assert rules["screen"] == "resolving" and \
            rules["current_action"] == {"actor": 1, "kind": "move",
                                        "move": "Confusion", "target": 2, "targets": [2],
                                        "vfx_cue": "confusion"}, label
        lead = phase == "confusion-lead"
        attack = phase == "confusion-attack"
        preimpact = phase == "confusion-preimpact"
        assert (encounter["confusion_attack_vfx_active"],
                encounter["confusion_damage_vfx_active"]) == \
            (attack, not lead and not attack), label
        assert encounter["vfx_active"] == (not lead), label
        if not lead:
            assert encounter["audio_voices"] > 0 and \
                encounter["audio_peak"] > .01, label
        assert battle["camera_subject"] == (1 if lead or attack else 2) and \
            battle["camera_mode"] == ("attack" if lead else
                                      "effect" if attack else "impact"), label
        if not lead:
            assert battle["camera_motion"] == (3 if attack else 2), label
        source_frame = rules["action_delay"] - 1
        if attack:
            shot = battle['move_camera_phases'][-1]
            callback = rules['action_delay']-(rules['action_delay']-shot['start_delay']) % 2
            actor = battle['actors'][1]
            expected = [a-b for a,b in zip(native_chest('GC_Espeon_Attack',
                (callback-54)/60, actor), actor['position'])]
            assert math.dist(expected, shot['follow']['end']) < .0002, (label,'native chest follow')
        source_camera = camera_samples[source_frame]
        if lead:
            eye_error = max(abs(actual - source / 10)
                            for actual, source in zip(
                                battle["camera"]["position"], source_camera[:3]))
            assert eye_error < .0002, (label, eye_error)
            for actual, source in zip(battle["camera"]["target"], source_camera[3:6]):
                assert abs(actual - source / 10) < .0002, label
            assert abs(battle["camera"]["fov"] - source_camera[6]) < .002, label
        else:
            program = CONFUSION_CAMERA_PROGRAMS["attack" if attack else "damage"]
            expected_eye = native_move_eye(program, rules["action_delay"])
            eye_error = max(abs(actual - expected) for actual, expected in
                            zip(battle["camera"]["position"], expected_eye))
            assert eye_error < .0002, (label, eye_error)
            assert abs(battle["camera"]["fov"] - program["fov"]) < .002, label
            rng = battle["move_camera_random"]
            assert (rng["state"], rng["draw_count"], rng["previous_motion"]) == \
                (*program["rng"], program["motion"]), label
            phase_index = int(not attack)
            cached = battle["move_camera_phases"]
            assert len(cached) == phase_index + 1, label
            shot = cached[phase_index]
            assert (shot["phase"], shot["cue"], shot["turn"],
                    shot["action_index"], shot["subject"],
                    shot["start_delay"], shot["motion"],
                    shot["fov_pattern"], shot["duration_frames"]) == \
                (phase_index, "confusion", 1, 0, 1 if attack else 2,
                 program["start_delay"], program["motion"],
                 program["pattern"], program["duration"]), label
            assert abs(shot["fov_initial"] - program["fov"]) < .002 and \
                len(shot["fov_keys"]) == 2, label
            for key, (start, end) in zip(shot["fov_keys"], program["key_frames"]):
                assert (key["start_frame"], key["end_frame"]) == (start, end) and \
                    abs(key["start"] - program["fov"]) < .002 and \
                    abs(key["end"] - program["fov"]) < .002, label
            target_from_follow = [a + b for a, b in zip(
                battle["actors"][shot["subject"]]["position"],
                shot["follow"]["current"])]
            assert math.dist(battle["camera"]["target"],
                             target_from_follow) < .00002, label
        if phase in CONFUSION_TARGET_GOLDENS:
            assert math.dist(battle["camera"]["target"],
                             CONFUSION_TARGET_GOLDENS[phase]) < \
                (.002 if attack else .005), label
        elif not lead:
            raise AssertionError((label, "missing reviewed animated-spine target"))
        if lead:
            assert rules["party"][2]["hp"] == rules["party"][2]["max_hp"], label
        elif attack:
            assert battle["actors"][1]["animation"] == \
                "GC_Espeon_Attack" and \
                0 < battle["actors"][1]["animation_time"] < 2 and \
                rules["party"][2]["hp"] == rules["party"][2]["max_hp"], label
        elif preimpact or phase == "confusion-hit-onset":
            assert rules["action_delay"] == (233 if preimpact else 248) and \
                rules["last_move_hit"] and \
                rules["party"][2]["hp"] < rules["party"][2]["max_hp"] and \
                battle["actors"][2]["animation"] == "ziguzaguma_0_Idle" and \
                not battle["actors"][2]["damage_reaction"], label
        elif phase == "confusion-damage":
            assert rules["last_move_hit"] and \
                rules["party"][2]["hp"] < rules["party"][2]["max_hp"] and \
                rules["action_delay"] == 255 and \
                battle["actors"][2]["animation"] == "ziguzaguma_2_Damage" and \
                battle["actors"][2]["damage_reaction"] and \
                0 < battle["actors"][2]["animation_time"] < .04, label
        else:
            age_low, age_high = {
                "confusion-launch": (.08, .13),
                "confusion-recoil": (.40, .49),
                "confusion-recovery": (1.0, 1.12)}[phase]
            assert rules["last_move_hit"] and \
                rules["party"][2]["hp"] < rules["party"][2]["max_hp"] and \
                rules["action_delay"] == (259 if phase == "confusion-launch" else
                                          275 if phase == "confusion-recoil" else 305) and \
                battle["actors"][2]["animation"] == "ziguzaguma_2_Damage" and \
                battle["actors"][2]["damage_reaction"] and \
                age_low < battle["actors"][2]["animation_time"] < age_high, label
        viewport = state["exploration"]["viewport"] if host == "editor" else \
            [0, 0, *ASPECTS[aspect]]
        data = pixels(args.root / f"{label}.png", viewport)
        # Each phase must draw scene content rather than a blank viewport.
        assert len(set(data[::300])) > 30, label
        if phase == "confusion-attack":
            width, height = viewport[2:]
            visible_ring = sum(
                min(data[(y * width + x) * 3:(y * width + x) * 3 + 3]) > 225
                for y in range(int(height * .12), int(height * .78))
                for x in range(int(width * .28), int(width * .65)))
            assert visible_ring > width * height * .02, (label, visible_ring)
        elif phase in ("confusion-preimpact", "confusion-hit-onset", "confusion-damage"):
            width, height = viewport[2:]
            bright_impact = sum(
                min(data[(y * width + x) * 3:(y * width + x) * 3 + 3]) > 225
                for y in range(int(height * .22), int(height * .82))
                for x in range(int(width * .35), int(width * .68)))
            assert (bright_impact < width * height * .002 if preimpact else
                    bright_impact > width * height *
                    ((.0045 if aspect == "16x9" else .0038)
                     if phase == "confusion-hit-onset" else .008)), \
                (label, bright_impact)
        captures[aspect, phase, api, host] = data
        states[aspect, phase, api, host] = rules
        report["captures"].append({"label": label,
            "action_delay": rules["action_delay"],
            "camera_mode": battle["camera_mode"],
            "camera_eye": battle["camera"]["position"],
            "camera_fov": battle["camera"]["fov"],
            "actor_animation": battle["actors"][1]["animation"],
            "target_animation": battle["actors"][2]["animation"],
            "audio_peak": encounter["audio_peak"]})
    for aspect, phase, host in product(args.aspects, args.phases, args.hosts):
        if REFERENCE_API not in args.apis:
            continue
        baseline = captures[aspect, phase, REFERENCE_API, host]
        for api in args.apis:
            difference = compare(baseline, captures[aspect, phase, api, host])
            assert difference["mae_8bit"] <= 1.0 and \
                difference["changed_over_8_ratio"] <= .05, \
                (aspect, phase, host, api, difference)
            report["comparisons"].append({"aspect": aspect, "phase": phase,
                "host": host, "api": api, **difference})
    if len(args.hosts) == 2:
        for aspect, phase, api in product(args.aspects, args.phases, args.apis):
            difference = compare(captures[aspect, phase, api, "runtime"],
                                 captures[aspect, phase, api, "editor"])
            assert difference["changed_over_8_ratio"] == 0, \
                (aspect, phase, api, difference)
            report["comparisons"].append({"aspect": aspect, "phase": phase,
                "api": api, "hosts": "runtime-editor", **difference})
    for aspect, phase in product(args.aspects, args.phases):
        reference = states[aspect, phase, args.apis[0], args.hosts[0]]
        for api, host in product(args.apis, args.hosts):
            assert states[aspect, phase, api, host] == reference, \
                (aspect, phase, api, host, "rules")
    (args.root / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(captures)} Confusion captures: animation, audio, "
          "sequential VFX, target recoil, renderer/editor parity")


if __name__ == "__main__":
    main()
