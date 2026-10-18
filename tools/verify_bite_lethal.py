"""Check that a knockout keeps Bite on its original target through the hit."""
from project_renderers import APIS, REFERENCE_API

import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels
from verify_outskirt_battle_rules import bite_visible_pixels


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("--phase", choices=("bite-lethal", "bite-faint"), default="bite-lethal")
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=ASPECTS)
    parser.add_argument("--apis", nargs="+", choices=APIS, default=APIS)
    parser.add_argument("--hosts", nargs="+", choices=HOSTS, default=HOSTS)
    args = parser.parse_args()
    captured = {}
    for aspect, api, host in product(args.aspects, args.apis, args.hosts):
        label = f"{aspect}-{args.phase}-{api}-{host}"
        state = json.loads((args.root / f"{label}.json").read_text(encoding="utf-8"))
        battle = state["battle"]
        rules = battle["rules"]
        assert state["mode"] == "battle" and state["api"] == api and state["host"] == host, label
        assert rules["screen"] == "resolving" and rules["party"][2]["hp"] == 0, label
        assert rules["current_action"]["actor"] == 0 and \
            rules["current_action"]["target"] == 2 and \
            rules["current_action"]["vfx_cue"] == "bite" and \
            rules["last_move_hit"], label
        assert battle["camera_mode"] == ("impact" if args.phase == "bite-lethal" else "faint") and \
            battle["camera_subject"] == 2, label
        assert battle["actors"][2]["animation"] == "ziguzaguma_3_Faint" and \
            battle["actors"][2]["damage_reaction"], label
        assert not battle["encounter"]["bite_attack_vfx_active"], label
        assert battle["encounter"]["bite_damage_vfx_active"] == \
            (args.phase == "bite-lethal"), label
        if args.phase == "bite-lethal":
            assert battle["encounter"]["vfx_active"] and \
                battle["encounter"]["audio_voices"] > 0 and \
                battle["encounter"]["audio_peak"] > .01, label
        else:
            assert not battle["encounter"]["vfx_active"] and \
                battle["actors"][2]["animation_time"] > 4.0, label
            actor = battle["actors"][2]
            focus = [actor["position"][0],
                     actor["position"][1] + actor["focus_height"],
                     actor["position"][2]]
            assert math.dist(battle["camera"]["target"], focus) < .01 and \
                abs(battle["camera"]["fov"] - 38.0) < .01, label
        viewport = state["exploration"]["viewport"] if host == "editor" else \
            [0, 0, *ASPECTS[aspect]]
        data = pixels(args.root / f"{label}.png", viewport)
        if args.phase == "bite-lethal":
            assert bite_visible_pixels(data, *ASPECTS[aspect]) > 250, label
        captured[aspect, api, host] = data
    for aspect, host in product(args.aspects, args.hosts):
        if REFERENCE_API not in args.apis:
            continue
        reference = captured[aspect, REFERENCE_API, host]
        for api in args.apis:
            difference = compare(reference, captured[aspect, api, host])
            assert difference["mae_8bit"] <= 1.0 and \
                difference["changed_over_8_ratio"] <= .05, (aspect, host, api, difference)
    if len(args.hosts) == 2:
        for aspect, api in product(args.aspects, args.apis):
            difference = compare(captured[aspect, api, "runtime"],
                                 captured[aspect, api, "editor"])
            assert difference["changed_over_8_ratio"] == 0, (aspect, api, difference)
    print(f"PASS {len(captured)} {args.phase} captures: locked target, faint, renderer parity")


if __name__ == "__main__":
    main()
