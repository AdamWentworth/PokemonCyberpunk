"""Check Bite remains visible when the editor advances three ticks per image."""

import argparse
import json
from itertools import product
from pathlib import Path

from verify_outskirt_battle_rules import bite_attack_visible_pixels, bite_visible_pixels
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
        assert state["tick"] == 3 * frame - 1 and rules["action_delay"] == delay, label
        assert rules["screen"] == "resolving" and rules["current_action"] == {
            "actor": 0, "kind": "move", "move": "Bite", "target": 2, "vfx_cue": "bite"
        }, label
        if phase == "bite-pace-windup":
            assert not state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "attack" and state["camera_subject"] == 0, label
            assert state["actors"][0]["animation"].endswith("battlewait01_loop"), label
            assert rules["party"][2]["hp"] == 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
        elif phase in ("bite-pace-overlap", "bite-pace-attack"):
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "effect" and state["camera_subject"] == 0, label
            assert rules["party"][2]["hp"] == 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
            assert state["actors"][0]["animation"].endswith("_attack01"), label
        elif phase == "bite-pace-damage-start":
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert abs(state["camera"]["fov"] - 24.4531) < .01, label
            assert rules["party"][2]["hp"] < 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
            assert not state["actors"][2]["damage_reaction"], label
        elif phase in ("bite-pace-damage-onset", "bite-pace-impact"):
            assert state["encounter"]["vfx_active"], label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert abs(state["camera"]["fov"] - 24.4531) < .01, label
            assert rules["party"][2]["hp"] < 52, label
            assert state["actors"][2]["animation"] == "ziguzaguma_2_Damage", label
            assert state["actors"][2]["damage_reaction"], label
        else:
            assert state["encounter"]["vfx_active"] == (phase != "bite-pace-recovery"), label
            assert state["camera_mode"] == "impact" and state["camera_subject"] == 2, label
            assert rules["party"][2]["hp"] < 52, label
        camera = state["camera"]
        native_eye = {
            "bite-pace-windup": (.4865, .9731, -.4933),
            "bite-pace-overlap": (.0749, .7536, -.6789),
            "bite-pace-attack": (-.3778, .7536, -.7004),
        }.get(phase, (.6907, .6223, 4.6508))
        assert max(abs(a - b) for a, b in zip(camera["position"], native_eye)) < .015, label
        native_interest = {
            "bite-pace-windup": (-3.2438, .3904, -2.625),
            "bite-pace-overlap": (-3.2480, .2369, -2.6241),
            "bite-pace-attack": (-3.2480, .2405, -2.6240),
            "bite-pace-damage-start": (3.1738, .3059, 2.6816),
            "bite-pace-damage-onset": (3.1863, .3247, 2.6452),
            "bite-pace-impact": (4.4036, .5174, 2.6138),
            "bite-pace-damage-tail": (5.9613, .2393, 2.5939),
            "bite-pace-recovery": (6.0962, .1562, 2.6188),
        }[phase]
        assert sum((a - b) ** 2 for a, b in
                   zip(camera["target"], native_interest)) ** .5 < .055, label
        if phase == "bite-pace-windup":
            assert abs(camera["fov"] - 38.0125) < .01, label
        elif phase in ("bite-pace-overlap", "bite-pace-attack"):
            assert abs(camera["fov"] - 45.2581) < .01, label
            assert -.4 < camera["position"][0] < .1, label
        else:
            assert max(abs(a - b) for a, b in zip(camera["position"],
                       (.69066, .62225, 4.65077))) < .002, label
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
        assert opening["position"][0] > attack["position"][0] > later_attack["position"][0], (aspect, api)
        start = cameras[(aspect, "bite-pace-damage-start", api)]
        for phase in ("bite-pace-damage-onset", "bite-pace-impact",
                      "bite-pace-damage-tail", "bite-pace-recovery"):
            current = cameras[(aspect, phase, api)]
            assert all(abs(a - b) < 1e-4 for a, b in
                       zip(start["position"], current["position"])), (aspect, phase, api)
    if set(apis) == set(APIS):
        for aspect, phase in product(aspects, phases):
            reference = captures[(aspect, phase, "opengl")]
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
