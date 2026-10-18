"""Check Bite remains visible when the editor advances three ticks per image."""
from project_renderers import APIS, REFERENCE_API

import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_battle_rules import (BITE_CAMERA_PROGRAMS,
    bite_attack_visible_pixels, bite_visible_pixels, native_move_eye)
from verify_outskirt_encounter import APIS, ASPECTS, DISPLAY, compare, pixels


PHASES = {"bite-pace-windup": (50, 48), "bite-pace-overlap": (84, 150),
          "bite-pace-attack": (86, 156), "bite-pace-damage-start": (88, 162),
          "bite-pace-damage-onset": (96, 186), "bite-pace-impact": (102, 204),
          "bite-pace-damage-tail": (114, 240),
          "bite-pace-recovery": (140, 318)}


def verify(root: Path, aspects: list[str], apis: list[str], phases: list[str]) -> None:
    captures = {}
    cameras = {}
    for aspect, phase, api in product(aspects, phases, apis):
        frame, delay = PHASES[phase]
        label = f"{aspect}-{phase}-{api}-editor"
        result = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe") else "utf-8",
                               errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        assert result["schema"] == "phlosion-battle-preview-v1", label
        assert result["host"] == "editor" and result["api"] == api, label
        assert result["render_frame"] == frame, label
        assert (result["width"], result["height"]) == ASPECTS[aspect], label
        state = result["state"]
        rules = state["rules"]
        attack_vfx = state["encounter"]["bite_attack_vfx_active"]
        damage_vfx = state["encounter"]["bite_damage_vfx_active"]
        assert (attack_vfx, damage_vfx) == (
            phase in ("bite-pace-overlap", "bite-pace-attack"),
            phase in ("bite-pace-damage-start", "bite-pace-damage-onset",
                      "bite-pace-impact", "bite-pace-damage-tail")), label
        assert state["encounter"]["camera_active"], label
        assert state["tick"] == 3 * frame and rules["action_delay"] == delay, label
        assert abs(state["camera_presentation_remainder_seconds"]) < 1e-6, label
        assert rules["screen"] == "resolving" and rules["current_action"] == {
            "actor": 0, "kind": "move", "move": "Bite", "target": 2,
            "targets": [2], "vfx_cue": "bite"
        }, label
        if phase == "bite-pace-windup":
            assert not state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "attack" and state["camera_subject"] == 0, label
            assert state["actors"][0]["animation"] == "GC_Umbreon_Idle", label
            assert rules["party"][2]["hp"] == 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
        elif phase in ("bite-pace-overlap", "bite-pace-attack"):
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "effect" and state["camera_subject"] == 0, label
            assert rules["party"][2]["hp"] == 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
            assert state["actors"][0]["animation"] == "GC_Umbreon_Physical", label
        elif phase == "bite-pace-damage-start":
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert rules["party"][2]["hp"] < 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
            assert not state["actors"][2]["damage_reaction"], label
        elif phase in ("bite-pace-damage-onset", "bite-pace-impact"):
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert rules["party"][2]["hp"] < 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_2_Damage", label
            assert state["actors"][2]["damage_reaction"], label
        else:
            assert state["encounter"]["vfx_active"] == (phase != "bite-pace-recovery"), label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert rules["party"][2]["hp"] < 52, label
        camera = state["camera"]
        if phase == "bite-pace-windup":
            assert max(abs(a - b) for a, b in zip(camera["position"],
                       (.4865, .9731, -.4933))) < .015, label
            assert abs(camera["fov"] - 38.0125) < .01, label
        else:
            damage = phase not in ("bite-pace-overlap", "bite-pace-attack")
            program = BITE_CAMERA_PROGRAMS["damage" if damage else "attack"]
            phase_index = int(damage)
            expected_eye = native_move_eye(program, delay)
            assert max(abs(a - b) for a, b in
                       zip(camera["position"], expected_eye)) < .0002, label
            assert abs(camera["fov"] - program["fov"]) < .002, label
            rng = state["move_camera_random"]
            assert (rng["state"], rng["draw_count"], rng["previous_motion"]) == \
                (*program["rng"], program["motion"]), label
            phases_cached = state["move_camera_phases"]
            assert len(phases_cached) == phase_index + 1, label
            shot = phases_cached[phase_index]
            assert (shot["phase"], shot["cue"], shot["turn"],
                    shot["action_index"], shot["subject"],
                    shot["start_delay"], shot["motion"],
                    shot["fov_pattern"], shot["duration_frames"]) == \
                (phase_index, "bite", 1, 1, 2 if damage else 0,
                 program["start_delay"], program["motion"],
                 program["pattern"], program["duration"]), label
            assert abs(shot["fov_initial"] - program["fov"]) < .002 and \
                len(shot["fov_keys"]) == 2, label
            for key, (start, end) in zip(shot["fov_keys"], program["key_frames"]):
                assert (key["start_frame"], key["end_frame"]) == (start, end) and \
                    abs(key["start"] - program["fov"]) < .002 and \
                    abs(key["end"] - program["fov"]) < .002, label
            subject_origin = state["actors"][shot["subject"]]["position"]
            target_from_follow = [a + b for a, b in zip(
                subject_origin, shot["follow"]["current"])]
            assert math.dist(camera["target"], target_from_follow) < .00002, label
        reviewed_interest = {
            "bite-pace-windup": (-3.24584746, .389165014, -2.625),
            "bite-pace-overlap": (-2.37290525, .378550082, -2.60803223),
            "bite-pace-attack": (-2.02674723, .340461195, -2.60585022),
            "bite-pace-damage-start": (3.06155443, .459050089, 2.65125418),
            "bite-pace-damage-onset": (3.30158329, .621989727, 2.60280108),
            "bite-pace-impact": (5.15840006, .842535734, 2.60408092),
            "bite-pace-damage-tail": (6.95005989, .321886420, 2.58035588),
            "bite-pace-recovery": (7.13404417, .224327445, 2.63613915),
        }[phase]
        assert sum((a - b) ** 2 for a, b in
                   zip(camera["target"], reviewed_interest)) ** .5 < .005, label
        viewport = state["viewport"]
        assert viewport[2:] == list(ASPECTS[aspect]), label
        image = pixels(root / f"{label}.png", viewport)
        if phase == "bite-pace-overlap":
            assert bite_attack_visible_pixels(image, *ASPECTS[aspect]) > 250, label
            assert bite_attack_visible_pixels(image, *ASPECTS[aspect], lower=True) > 250, label
        elif phase == "bite-pace-damage-onset":
            assert bite_visible_pixels(image, *ASPECTS[aspect]) > 250, label
        captures[(aspect, phase, api)] = image
        cameras[(aspect, phase, api)] = state["camera"]
    for aspect, api in product(aspects, apis):
        if set(phases) != set(PHASES):
            continue
        opening = cameras[(aspect, "bite-pace-windup", api)]
        attack = cameras[(aspect, "bite-pace-overlap", api)]
        later_attack = cameras[(aspect, "bite-pace-attack", api)]
        assert opening["position"][1] > attack["position"][1] and \
            math.dist(attack["position"], later_attack["position"]) < .0002, (aspect, api)
        start = cameras[(aspect, "bite-pace-damage-start", api)]
        damage_eyes = [start["position"]] + [
            cameras[(aspect, phase, api)]["position"]
            for phase in ("bite-pace-damage-onset", "bite-pace-impact",
                          "bite-pace-damage-tail", "bite-pace-recovery")]
        assert all(a[0] < b[0] and a[2] < b[2]
                   for a, b in zip(damage_eyes, damage_eyes[1:])), (aspect, api)
    if set(apis) == set(APIS):
        for aspect, phase in product(aspects, phases):
            reference = captures[(aspect, phase, REFERENCE_API)]
            for api in ("vulkan", "d3d12"):
                difference = compare(reference, captures[(aspect, phase, api)])
                assert difference["mae_8bit"] <= 1.0 and \
                    difference["changed_over_8_ratio"] <= .05, (
                        aspect, phase, api, difference)
    print(f"PASS {len(captures)} paced Bite editor captures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=list(ASPECTS))
    parser.add_argument("--apis", nargs="+", choices=APIS, default=list(APIS))
    parser.add_argument("--phases", nargs="+", choices=PHASES, default=list(PHASES))
    args = parser.parse_args()
    verify(args.root, args.aspects, args.apis, args.phases)
