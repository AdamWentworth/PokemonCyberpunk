"""Validate the interactive Outskirt battle in runtime/editor on native APIs."""

import hashlib
import json
from itertools import product
from pathlib import Path
import sys

from verify_outskirt_encounter import APIS, ASPECTS, BATTLE_IMPORTS, DISPLAY, HOSTS, compare, pixels

PHASES = {"command": 52, "move": 57, "target": 72,
          "resolving": 100, "next-turn": 181}
SCREENS = {"command": "command", "move": "move", "target": "target",
           "resolving": "resolving", "next-turn": "command"}


def content(data: bytes, width: int, height: int, require_white: bool = True) -> dict:
    left = (width - min(440, width - 28)) // 2
    top = height - 237
    dark = cyan = white = 0
    for y in range(top, top + 169):
        for x in range(left, left + 440):
            if x >= width:
                break
            i = (y * width + x) * 3
            r, g, b = data[i:i + 3]
            dark += r < 60 and g < 70 and b < 90
            cyan += r < 170 and g > 130 and b > 180
            white += r > 170 and g > 170 and b > 170
    green = sum(data[i] < 120 and data[i + 1] > 130 and data[i + 2] < 160
                for i in range(0, len(data), 3))
    assert dark > 8000 and cyan > 40 and (white > 60 or not require_white) and green > 250, (
        width, height, dark, cyan, white, green)
    return {"menu_dark": dark, "menu_cyan": cyan,
            "menu_white": white, "health_green": green}


def main(root: Path) -> None:
    captured = {}
    states = {}
    report = {"schema": "pokemon-cyberpunk-battle-rules-parity-v1",
              "captures": [], "comparisons": []}
    for aspect, phase, api, host in product(ASPECTS, PHASES, APIS, HOSTS):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe") else "utf-8",
                               errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        assert state["schema"] == "phlosion-outskirt-encounter-v1", label
        assert state["host"] == host and state["api"] == api, label
        assert state["render_frame"] == PHASES[phase] + (host == "editor"), label
        assert (state["width"], state["height"]) == ASPECTS[aspect], label
        assert state["mode"] == "battle" and state["encounter_count"] == 1, label
        assert tuple(asset["identity"] for asset in state["imports"]) == BATTLE_IMPORTS, label
        battle = state["battle"]
        rules = battle["rules"]
        assert battle["interactive"] and battle["phase"] == "interactive", label
        assert battle["encounter"]["hud_visible"] and not battle["encounter"]["effect_visible"], label
        assert rules["screen"] == SCREENS[phase] and rules["outcome"] == "none", label
        assert len(rules["party"]) == 4 and len(battle["actors"]) == 6, label
        assert [member["name"] for member in rules["party"]] == [
            "Umbreon", "Espeon", "Zigzagoon", "Poochyena"], label
        if phase == "command":
            assert rules["turn"] == 1 and rules["party"][2]["hp"] == 52, label
        if phase == "move":
            assert rules["actor"] == 0 and rules["options"][0]["label"].startswith("Bite"), label
        if phase == "target":
            assert rules["actor"] == 1 and len(rules["options"]) == 2, label
        if phase == "resolving":
            assert len(rules["history"]) >= 1 and rules["party"][3]["hp"] < 55, label
        if phase == "next-turn":
            assert rules["turn"] == 2 and len(rules["history"]) == 4, label
            assert rules["party"][2]["hp"] < 52 and rules["party"][3]["hp"] < 55, label
            assert rules["party"][0]["moves"][0]["pp"] == 24, label
        viewport = state["exploration"]["viewport"] if host == "editor" else [0, 0, *ASPECTS[aspect]]
        assert viewport[2:] == list(ASPECTS[aspect]), label
        data = pixels(root / f"{label}.png", viewport)
        metrics = content(data, *ASPECTS[aspect], phase != "resolving")
        captured[(aspect, phase, api, host)] = data
        states[(aspect, phase, api, host)] = state
        report["captures"].append({"label": label, "screen": rules["screen"],
            "turn": rules["turn"], "viewport_sha256": hashlib.sha256(data).hexdigest(),
            "content": metrics})
    for aspect, phase in product(ASPECTS, PHASES):
        reference = states[(aspect, phase, "opengl", "runtime")]["battle"]["rules"]
        for api, host in product(APIS, HOSTS):
            state = states[(aspect, phase, api, host)]["battle"]["rules"]
            assert state == reference, (aspect, phase, api, host, "rules")
        for host in HOSTS:
            baseline = captured[(aspect, phase, "opengl", host)]
            for api in APIS[1:]:
                difference = compare(baseline, captured[(aspect, phase, api, host)])
                assert difference["mae_8bit"] <= 1.0 and difference["changed_over_8_ratio"] <= .05, (
                    aspect, phase, host, api, difference)
                report["comparisons"].append({"aspect": aspect, "phase": phase,
                    "host": host, "api": api, **difference})
        for api in APIS:
            difference = compare(captured[(aspect, phase, api, "runtime")],
                                 captured[(aspect, phase, api, "editor")])
            assert difference["mae_8bit"] == 0, (aspect, phase, api, difference)
            report["comparisons"].append({"aspect": aspect, "phase": phase,
                "host": "runtime/editor", "api": api, **difference})
    for phase, api, host in product(PHASES, APIS, HOSTS):
        left = states[("16x9", phase, api, host)]["battle"]["rules"]
        right = states[("21x9", phase, api, host)]["battle"]["rules"]
        assert left == right, (phase, api, host, "aspect rules")
    (root / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(report['captures'])} battle captures, {len(report['comparisons'])} image comparisons")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
