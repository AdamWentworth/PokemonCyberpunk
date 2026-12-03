"""Check the authored Bite knockout, faint clip and source-timed recall."""
from project_renderers import APIS, REFERENCE_API

import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import ASPECTS, HOSTS, compare, pixels
from verify_outskirt_battle_rules import FRAME_FIXTURE


FRAMES = FRAME_FIXTURE["knockout_frames"]
ACTION_AGES = {"bite-lethal": 202, "bite-faint": 420, "bite-recall": 498, "bite-recall-hidden": 507}
FAINT_CONTACT = 200
FAINT_PLAN = {"complete": 337, "hide": 306, "recall_start": 230,
              "scale_end": 307, "scale_start": 287, "sounds": [230, 306]}


def knockout_image(data: bytes, width: int, height: int, phase: str, label: str) -> None:
    # The knockout camera frames the selected actor in this central region.
    left, right = width * 38 // 100, width * 62 // 100
    top, bottom = height * 40 // 100, height * 70 // 100
    area = (right - left) * (bottom - top)
    dim = blue = 0
    for y in range(top, bottom):
        for x in range(left, right):
            offset = 3 * (y * width + x)
            r, g, b = data[offset:offset + 3]
            dim += max(r, g, b) < 16
            blue += b > 125 and b - r >= 20 and b - g >= 7
    if phase == "bite-lethal":
        assert dim / area > .95, (label, "missing source faint blackout", dim / area)
    else:
        assert dim / area < .10, (label, "faint blackout did not clear", dim / area)
    if phase == "bite-recall":
        assert blue / area > .012, (label, "blue recall halo is missing", blue / area)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("--phase", choices=FRAMES, default="bite-lethal")
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=ASPECTS)
    parser.add_argument("--apis", nargs="+", choices=APIS, default=APIS)
    parser.add_argument("--hosts", nargs="+", choices=HOSTS, default=HOSTS)
    args = parser.parse_args()
    captured = {}
    weather_clock = {}
    phase = args.phase
    age = ACTION_AGES[phase]
    faint_age = age - FAINT_CONTACT
    recall_tick = max(-1, faint_age - FAINT_PLAN["recall_start"])
    impact = phase == "bite-lethal"
    for aspect, api, host in product(args.aspects, args.apis, args.hosts):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((args.root / f"{label}.json").read_text(encoding="utf-8"))
        battle = state["battle"]
        rules = battle["rules"]
        actor = battle["actors"][2]
        camera = battle["camera"]
        event = battle["encounter"]
        assert state["mode"] == "battle" and state["api"] == api and state["host"] == host, label
        assert state["render_frame"] == FRAMES[phase] + (host == "editor"), label
        assert rules["screen"] == "resolving" and rules["action_delay"] == age, label
        assert rules["party"][2]["hp"] == 0 and rules["party"][2]["faint_presentation"] == FAINT_PLAN, label
        action = rules["current_action"]
        assert (action["actor"], action["target"], action["vfx_cue"]) == (0, 2, "bite") and rules["last_move_hit"], label
        assert battle["camera_mode"] == "knockout" and battle["camera_subject"] == 2, label
        x, y, z = actor["position"]
        target = (x, y + actor["focus_height"] * .5, z)
        eye = (x, target[1] + 6 * math.sin(.48), z + 6 * math.cos(.48))
        assert math.dist(camera["target"], target) < .01 and math.dist(camera["position"], eye) < .01, label
        assert abs(camera["fov"] - 45) < .01, label
        assert actor["animation"] == "ziguzaguma_3_Faint" and actor["damage_reaction"] and actor["knockout_reaction"], label
        assert abs(actor["animation_time"] - faint_age / 60) < .001, label
        assert actor["faint_recall_tick"] == recall_tick and actor["faint_recall_active"] == (recall_tick >= 0), label
        scale = 1 - min(1, max(0, (faint_age - FAINT_PLAN["scale_start"]) / 20))
        assert abs(actor["arrival_scale"] - scale) < .001 and actor["visible"] == (faint_age < FAINT_PLAN["hide"]), label
        assert not event["bite_attack_vfx_active"] and event["bite_damage_vfx_active"] == impact, label
        assert event["vfx_active"] == impact, label
        if impact or recall_tick >= 0:
            assert event["audio_voices"] > 0 and event["audio_peak"] > .01, label
        if impact:
            assert rules["message_kind"] == "faint" and actor["faint_screen_alpha"] > .9, label
        width, height = ASPECTS[aspect]
        viewport = state["exploration"]["viewport"] if host == "editor" else [0, 0, width, height]
        data = pixels(args.root / f"{label}.png", viewport)
        knockout_image(data, width, height, phase, label)
        key = (aspect, api, host)
        captured[key] = data
        weather_clock[key] = state["environment"]["precipitation_seconds"]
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
            assert abs(weather_clock[aspect, api, "runtime"] - weather_clock[aspect, api, "editor"]) <= .00002, (aspect, api)
    print(f"PASS {len(captured)} {phase} captures: knockout camera, faint and recall timing, native parity")


if __name__ == "__main__":
    main()
