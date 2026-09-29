"""Check Confusion's distinct attack/damage presentation on every native API."""

import argparse
import json
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels


PHASES = ("confusion-lead", "confusion-attack", "confusion-preimpact",
          "confusion-hit-onset", "confusion-damage", "confusion-launch",
          "confusion-recoil", "confusion-recovery")
FRAMES = {"confusion-lead": 105, "confusion-attack": 190,
          "confusion-preimpact": 308, "confusion-hit-onset": 323,
          "confusion-damage": 330, "confusion-launch": 334,
          "confusion-recoil": 350, "confusion-recovery": 380}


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
                                        "move": "Confusion", "target": 2,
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
        source_camera = camera_samples[source_frame]
        # The source trace samples at 30 Hz; the preview evaluates the same
        # eye path at 60 Hz. Compare with adjacent source samples.
        eye_samples = camera_samples[max(0, source_frame - 2):
                                     min(len(camera_samples), source_frame + 3)] \
            if not lead and not attack else [source_camera]
        eye_error = min(max(abs(actual - source / 10)
                            for actual, source in zip(
                                battle["camera"]["position"], sample[:3]))
                        for sample in eye_samples)
        assert eye_error < (.0002 if lead else
                            .006 if phase == "confusion-hit-onset" else .003), \
            (label, eye_error)
        if lead:
            for actual, source in zip(battle["camera"]["target"], source_camera[3:6]):
                assert abs(actual - source / 10) < .0002, label
        elif attack:
            for actual, expected in zip(battle["camera"]["target"],
                                        (-3.370, .354, 2.542)):
                assert abs(actual - expected) < .002, label
        else:
            # The hit camera follows root translation while excluding the
            # head bone's rapid pitch during the backflip.
            focus = {"confusion-preimpact": (3.0616, .4591, 2.6513),
                     "confusion-hit-onset": (3.0734, .46, 2.62),
                     "confusion-damage": (3.1381, .4652, 2.6250),
                     "confusion-launch": (3.7999, .4652, 2.6250),
                     "confusion-recoil": (5.2902, .4652, 2.6250),
                     "confusion-recovery": (5.9757, .4652, 2.6250)}[phase]
            for actual, expected in zip(battle["camera"]["target"], focus):
                assert abs(actual - expected) < \
                    (.06 if phase == "confusion-hit-onset" else .03), label
        assert abs(battle["camera"]["fov"] - source_camera[6]) < \
            (.4 if preimpact else .002), label
        if lead:
            assert rules["party"][2]["hp"] == rules["party"][2]["max_hp"], label
        elif attack:
            assert battle["actors"][1]["animation"] == \
                "pm0196_00_00_00450_rangeattack01" and \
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
        if "opengl" not in args.apis:
            continue
        baseline = captures[aspect, phase, "opengl", host]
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
