"""Validate the interactive Outskirt battle in runtime/editor on native APIs."""

import hashlib
import json
import math
from itertools import product
from pathlib import Path
import sys
from PIL import Image

from verify_outskirt_encounter import APIS, ASPECTS, BATTLE_IMPORTS, DISPLAY, HOSTS, compare, pixels

PHASES = {"command": 52, "move": 57, "target": 72,
          "resolving": 100, "next-turn": 181}
SCREENS = {"command": "command", "move": "move", "target": "target",
           "resolving": "resolving", "next-turn": "command"}
FACE_ROOT = Path("D:/ProjectData/Research/PokemonColosseum/BattleHud/colosseum_faces")
FACES = ("umbreon", "espeon", "zigzagoon", "poochyena")


def load_face_references() -> dict[str, bytes]:
    references = {species: pixels(FACE_ROOT / f"{species}.png", [0, 0, 42, 42])
                  for species in FACES}
    for species in FACES[:2]:
        source = references[species]
        references[species] = b"".join(
            source[(row * 42 + col) * 3:(row * 42 + col + 1) * 3]
            for row in range(42) for col in range(41, -1, -1))
    return references


def content(data: bytes, width: int, height: int,
            face_references: dict[str, bytes], screen: str = "command",
            target_index: int = -1) -> dict:
    scale = min(1, height / 400, width / 640)

    def region(x: float, y: float, w: float, h: float) -> list[tuple[int, int, int]]:
        return [tuple(data[(row * width + col) * 3:(row * width + col) * 3 + 3])
                for row in range(max(0, int(y)), min(height, int(y + h)))
                for col in range(max(0, int(x)), min(width, int(x + w)))]

    portraits = []
    portrait_errors = []
    frame_metal = []
    exp_fill = []
    for index in range(4):
        margin = (38 if index in (0, 2) else 15) * scale
        top = (53 if index in (0, 2) else 121) * scale
        bar_x = margin if index < 2 else width - margin - 150 * scale
        portrait_x = bar_x + 150 * scale if index < 2 else bar_x - 56 * scale
        face_size = round(42 * scale)
        face_x = math.floor(portrait_x + 7 * scale + .5)
        face_y = math.floor(top - 4 * scale + 7 * scale + .5)
        inset = round(8 * scale)
        interior = face_size - 2 * inset
        candidates = [region(face_x + inset + dx, face_y + inset + dy,
                             interior, interior)
                      for dx in (-1, 0, 1) for dy in (-1, 0, 1)]
        source = face_references[FACES[index]]
        expected = Image.frombytes("RGB", (42, 42), source).resize(
            (face_size, face_size), Image.Resampling.BILINEAR).crop(
                (inset, inset, face_size - inset, face_size - inset)).tobytes()
        comparisons = [compare(bytes(channel for rgb in candidate for channel in rgb),
                               expected) for candidate in candidates]
        best = min(range(len(comparisons)), key=lambda choice: comparisons[choice]["mae_8bit"])
        face = candidates[best]
        distinct = len({(red // 16, green // 16, blue // 16)
                        for red, green, blue in face})
        assert distinct > 45, (width, height, index, distinct)
        portraits.append(distinct)
        comparison = comparisons[best]
        # D3D12's bilinear sampling differs slightly at fractional sprite scales.
        assert comparison["mae_8bit"] <= 5, (
            width, height, FACES[index], "portrait orientation/source", comparison)
        portrait_errors.append(comparison["mae_8bit"])
        border = region(portrait_x + 6 * scale, top - 3 * scale,
                        42 * scale, 5 * scale)
        metal = sum(80 < min(color) < 205 and max(color) - min(color) < 40
                    for color in border)
        assert metal > len(border) * .3, (width, height, index, "portrait frame", metal)
        frame_metal.append(metal)
        hp_recess = region(bar_x + 22 * scale, top + 31 * scale,
                           4 * scale, 2 * scale)
        assert sum(max(color) < 35 for color in hp_recess) > len(hp_recess) * .75, (
            width, height, index, "HP backing missing")
        hp_fill = region(bar_x + 30 * scale, top + 25 * scale,
                         110 * scale, 5 * scale)
        assert sum(g > r * 1.5 and g > b * 1.2 and g > 110
                   for r, g, b in hp_fill) > 35, (
            width, height, index, "HP fill missing")
        if index < 2:
            hp_count = region(bar_x + 36 * scale, top + 33 * scale,
                              108 * scale, 15 * scale)
            assert sum(min(color) > 175 for color in hp_count) > 40, (
                width, height, index, "HP count missing or clipped")
            exp = region(bar_x + 27 * scale, top + 50 * scale,
                         119 * scale, 7 * scale)
            blue = sum(b > 210 and r < 100 and g < 140
                       for r, g, b in exp)
            assert blue > 40, (width, height, index, "EXP bar missing", blue)
            exp_fill.append(blue)
    assert exp_fill[0] > exp_fill[1] * 1.3, (width, height, "EXP progress", exp_fill)

    menu = region(38 * scale, height - 155 * scale, 280 * scale, 116 * scale)
    dark = sum(max(color) < 85 for color in menu)
    white = sum(min(color) > 170 for color in menu)
    red = sum(r > g * 1.45 and r > b * 1.45 and r > 90 for r, g, b in menu)
    if screen != "target":
        assert dark > len(menu) * .11 and white > 80, (
            width, height, screen, dark, white)
    if screen not in ("resolving", "target"):
        assert red > 10, (width, height, screen, red)
    if screen == "target":
        assert target_index in range(4), target_index
        assert dark < len(menu) * .07, (
            width, height, "target menu still visible", dark)
        old_command_edge = region(283 * scale, height - 105 * scale,
                                  60 * scale, 76 * scale)
        assert sum(max(color) < 80 for color in old_command_edge) < len(old_command_edge) * .07, (
            width, height, "command panel still visible while targeting")
        for index in range(4):
            if index // 2 != target_index // 2:
                continue
            margin = (38 if index in (0, 2) else 15) * scale
            top = (53 if index in (0, 2) else 121) * scale
            bar_x = margin if index < 2 else width - margin - 150 * scale
            portrait_x = bar_x + 150 * scale if index < 2 else bar_x - 56 * scale
            arrow_x = portrait_x + 56 * scale + 2 * scale if index < 2 else portrait_x - 18 * scale
            arrow_y = top - 4 * scale + (56 - 15) * scale / 2 - scale
            arrow = region(arrow_x, arrow_y, 20 * scale, 17 * scale)
            arrow_red = sum(r > 200 and g < 65 and b < 60
                            for r, g, b in arrow)
            assert (arrow_red > 20) == (index == target_index), (
                width, height, "target portrait arrow", index, arrow_red)
    if screen == "command":
        right_cell = region(190 * scale, height - 108 * scale,
                            105 * scale, 60 * scale)
        assert sum(min(color) > 170 for color in right_cell) > 45, (
            width, height, "Items/Call column missing")
    if screen == "resolving":
        message_panel = region(35 * scale, height - 103 * scale,
                               222 * scale, 81 * scale)
        assert sum(max(color) < 80 for color in message_panel) > len(message_panel) * .6, (
            width, height, "soft move-message panel missing")
        old_command_edge = region(283 * scale, height - 105 * scale,
                                  60 * scale, 76 * scale)
        assert sum(max(color) < 80 for color in old_command_edge) < len(old_command_edge) * .07, (
            width, height, "command panel still visible during move message")

    strip = region(width / 2 - 90 * scale, height - 44 * scale,
                   180 * scale, 42 * scale)
    saturated = sum(max(color) - min(color) > 65 for color in strip)
    assert saturated < len(strip) * .025, (
        width, height, "old controller strip", saturated)
    return {"portrait_detail": portraits, "portrait_mae": portrait_errors,
            "portrait_frame_metal": frame_metal, "exp_blue_pixels": exp_fill,
            "menu_dark": dark,
            "menu_white": white, "menu_red": red, "strip_saturated": saturated}


def main(root: Path) -> None:
    captured = {}
    states = {}
    face_references = load_face_references()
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
        assert [member["portrait"] for member in rules["party"]] == [
            "umbreon.png", "espeon.png", "zigzagoon.png", "poochyena.png"], label
        assert [member["gender"] for member in rules["party"]] == [
            "male", "male", "male", "female"], label
        assert [member["exp_percent"] for member in rules["party"][:2]] == [70, 40], label
        assert [member["level"] for member in rules["party"]] == [26, 26, 17, 17], label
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
        target_index = -1
        if phase == "target":
            selected = rules["options"][rules["cursor"]]["label"]
            target_index = next(index for index, member in enumerate(rules["party"])
                                if selected.startswith(member["name"] + " "))
        metrics = content(data, *ASPECTS[aspect], face_references,
                          SCREENS[phase], target_index)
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
            # The transparent status edge can inherit two one-step background pixels.
            total_delta = difference["mae_8bit"] * len(captured[(aspect, phase, api, "runtime")])
            assert total_delta <= 2.01 and difference["changed_over_8_ratio"] == 0, (
                aspect, phase, api, difference)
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
