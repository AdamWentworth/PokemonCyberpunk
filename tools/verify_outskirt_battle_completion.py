"""Check interactive battle victory and return to the overworld."""
import argparse
import json
from itertools import product
from pathlib import Path

from project_renderers import APIS, REFERENCE_API
from verify_outskirt_encounter import ASPECTS, HOSTS, compare, content, pixels
from verify_outskirt_battle_rules import content as battle_content, load_face_references, load_status_font

PHASES = {"result": 3290, "battle-returned": 3306}


def main(root: Path, aligned_replay: bool) -> None:
    face_references = load_face_references()
    font_advances = load_status_font()
    images = {}
    states = {}
    comparisons = []
    for aspect, phase, api, host in product(ASPECTS, PHASES, APIS, HOSTS):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        assert state["api"] == api and state["host"] == host, label
        frame_offset = 2 if aligned_replay else int(host == "editor")
        assert state["render_frame"] == PHASES[phase] + frame_offset, label
        assert (state["width"], state["height"]) == ASPECTS[aspect], label
        assert state["encounter_count"] == 1, label
        if phase == "result":
            rules = state["battle"]["rules"]
            assert state["mode"] == "battle" and state["battle"]["interactive"], label
            assert rules["screen"] == "result" and rules["outcome"] == "victory", label
            assert not rules["complete"] and rules["party"][2]["hp"] == 0 and \
                rules["party"][3]["hp"] == 0, label
            assert state["battle"]["status_visible"] == [True, True, False, False], label
        else:
            assert state["mode"] == "overworld" and state["last_outcome"] == "victory", label
        viewport = state["exploration"]["viewport"] if host == "editor" else [0, 0, *ASPECTS[aspect]]
        data = pixels(root / f"{label}.png", viewport)
        if phase == "result":
            battle_content(data, *ASPECTS[aspect], face_references,
                           font_advances, screen="result",
                           hp_values=[(member["hp"], member["max_hp"])
                                      for member in state["battle"]["rules"]["party"]])
        else:
            content(data, *ASPECTS[aspect], "returned")
        images[(aspect, phase, api, host)] = data
        states[(aspect, phase, api, host)] = state
    for aspect, phase in product(ASPECTS, PHASES):
        for host in HOSTS:
            reference = images[(aspect, phase, REFERENCE_API, host)]
            for api in APIS[1:]:
                difference = compare(reference, images[(aspect, phase, api, host)])
                assert difference["mae_8bit"] <= 1.0 and difference["changed_over_8_ratio"] <= .05, (
                    aspect, phase, host, api, difference)
                comparisons.append({"aspect": aspect, "phase": phase, "host": host,
                                    "api": api, **difference})
        for api in APIS:
            if aligned_replay and phase == "battle-returned":
                runtime = states[(aspect, phase, api, "runtime")]
                editor = states[(aspect, phase, api, "editor")]
                assert runtime["motion_history"] == editor["motion_history"], (aspect, phase, api)
                for field in ("camera", "tick"):
                    assert runtime["exploration"][field] == editor["exploration"][field], (aspect, phase, api, field)
                assert runtime["animation"]["tick"] == editor["animation"]["tick"], (aspect, phase, api)
            difference = compare(images[(aspect, phase, api, "runtime")],
                                 images[(aspect, phase, api, "editor")])
            assert difference["mae_8bit"] == 0, (aspect, phase, api, difference)
            comparisons.append({"aspect": aspect, "phase": phase,
                                "host": "runtime/editor", "api": api, **difference})
    for phase, api, host in product(PHASES, APIS, HOSTS):
        a = states[("16x9", phase, api, host)]
        b = states[("21x9", phase, api, host)]
        if phase == "result":
            assert a["battle"]["rules"] == b["battle"]["rules"], (phase, api, host)
        else:
            assert a["last_outcome"] == b["last_outcome"], (phase, api, host)
    report = {"schema": "pokemon-cyberpunk-battle-completion-parity-v1",
              "aligned_replay": aligned_replay, "captures": len(images), "comparisons": comparisons}
    (root / "completion-report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(images)} victory/return captures, {len(comparisons)} image comparisons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--aligned-replay", action="store_true")
    args = parser.parse_args()
    main(args.root, args.aligned_replay)
