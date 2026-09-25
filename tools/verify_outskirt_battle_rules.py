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
FONT_ROOT = Path("D:/ProjectData/Research/PokemonColosseum/BattleHud/status_reference_font")
STATUS_NAMES = ("UMBREON", "ESPEON", "ZIGZAGOON", "POOCHYENA")


def load_status_font() -> list[int]:
    manifest = json.loads((FONT_ROOT / "manifest.json").read_text())
    needed = set("".join(STATUS_NAMES) + "0123456789/")
    assert needed <= set(manifest["reference_glyphs"]), "status text uses substitute glyphs"
    assert manifest["gender_glyphs"] == {"male": "{", "female": "}"}
    atlas = Image.open(FONT_ROOT / "status_reference_ascii.png").convert("RGBA")
    for char in needed | {"{", "}"}:
        index = ord(char) - 32
        x, y = index % 21 * 24, index // 21 * 24
        assert atlas.crop((x, y, x + 24, y + 24)).getchannel("A").getbbox(), char
    return manifest["advances_ascii"]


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
            face_references: dict[str, bytes], font_advances: list[int],
            screen: str = "command",
            target_index: int = -1,
            hp_values: list[tuple[int, int]] | None = None) -> dict:
    scale = min(1, height / 400, width / 640)
    status_scale = min(1, height / 480, width / 640)

    def region(x: float, y: float, w: float, h: float) -> list[tuple[int, int, int]]:
        return [tuple(data[(row * width + col) * 3:(row * width + col) * 3 + 3])
                for row in range(max(0, int(y)), min(height, int(y + h)))
                for col in range(max(0, int(x)), min(width, int(x + w)))]

    portraits = []
    portrait_errors = []
    frame_metal = []
    exp_fill = []
    gender_ink = []
    for index in range(4):
        x = (37, 13, 378, 402)[index]
        origin_x = x * status_scale if index < 2 else width - (640 - x) * status_scale
        origin_y = (48 if index in (0, 2) else 114) * status_scale
        name_x = origin_x + (12 if index < 2 else 69) * status_scale
        name_width = sum(font_advances[ord(c) - 32] + 1
                         for c in STATUS_NAMES[index]) * status_scale
        symbol = region(name_x + name_width - 2 * status_scale,
                        origin_y + 10 * status_scale,
                        15 * status_scale, 15 * status_scale)
        if index == 3:
            colored_symbol = sum(r > g * 1.5 and r > b * 1.3 and r > 95
                                 for r, g, b in symbol)
        else:
            colored_symbol = sum(b > r * 1.3 and b > g * 1.12 and b > 95
                                 for r, g, b in symbol)
        assert colored_symbol >= max(8, round(12 * status_scale)), (
            width, height, index, "gender message glyph missing", colored_symbol)
        gender_ink.append(colored_symbol)
        portrait_x = origin_x + (165 if index < 2 else 2) * status_scale
        portrait_y = origin_y + 2 * status_scale
        face_size = round(42 * status_scale)
        face_x = math.floor(origin_x + (173 if index < 2 else 10) * status_scale + .5)
        face_y = math.floor(origin_y + 10 * status_scale + .5)
        inset = round(8 * status_scale)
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
        border = region(portrait_x + 6 * status_scale, portrait_y + status_scale,
                        42 * status_scale, 5 * status_scale)
        metal = sum(80 < min(color) < 205 and max(color) - min(color) < 40
                    for color in border)
        assert metal > len(border) * .3, (width, height, index, "portrait frame", metal)
        frame_metal.append(metal)
        status_interior = region(origin_x + (120 if index < 2 else 178) * status_scale,
                                 origin_y + 40 * status_scale,
                                 4 * status_scale, 4 * status_scale)
        assert sum(max(color) < 45 for color in status_interior) > len(status_interior) * .75, (
            width, height, index, "status backing missing")
        hp_fill = region(origin_x + (35 if index < 2 else 92) * status_scale,
                         origin_y + 29 * status_scale,
                         115 * status_scale, 5 * status_scale)
        hp, max_hp = hp_values[index] if hp_values else (1, 1)
        if hp * 4 <= max_hp:
            colored = sum(r > 110 and g < 100 and b < 100 for r, g, b in hp_fill)
        elif hp * 2 <= max_hp:
            colored = sum(r > 120 and g > 100 and b < 80 for r, g, b in hp_fill)
        else:
            colored = sum(g > r * 1.5 and g > b * 1.2 and g > 110
                          for r, g, b in hp_fill)
        expected_width = 126 * status_scale * hp / max_hp
        assert (colored > max(8, expected_width * .9) if hp > 0 else colored < 10), (
            width, height, index, "HP fill missing or wrong color", colored)
        if index < 2:
            hp_count = region(origin_x + 30 * status_scale,
                              origin_y + 39 * status_scale,
                              84 * status_scale, 10 * status_scale)
            assert sum(min(color) > 175 for color in hp_count) > 40, (
                width, height, index, "HP count missing or clipped")
            exp_x = origin_x + 33 * status_scale
            exp_y = origin_y + 58 * status_scale
            # Count the longest blue scanline; subpixel placement can add an
            # empty border row at one slot but not its neighboring slot.
            blue = max(sum(b > 210 and r < 100 and g < 140
                           for r, g, b in region(exp_x, row,
                                                 126 * status_scale, 1))
                       for row in range(int(exp_y), int(exp_y + 4 * status_scale)))
            assert blue > 25, (width, height, index, "EXP bar missing", blue)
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
            x = (37, 13, 378, 402)[index]
            origin_x = x * status_scale if index < 2 else width - (640 - x) * status_scale
            origin_y = (48 if index in (0, 2) else 114) * status_scale
            portrait_x = origin_x + (165 if index < 2 else 2) * status_scale
            portrait_y = origin_y + 2 * status_scale
            arrow_x = portrait_x + 58 * status_scale + 2 * scale if index < 2 else portrait_x - 18 * scale
            arrow_y = portrait_y + (58 * status_scale - 15 * scale) / 2 - scale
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
            "gender_ink_pixels": gender_ink,
            "menu_dark": dark,
            "menu_white": white, "menu_red": red, "strip_saturated": saturated}


def main(root: Path) -> None:
    captured = {}
    states = {}
    face_references = load_face_references()
    font_advances = load_status_font()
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
        metrics = content(data, *ASPECTS[aspect], face_references, font_advances,
                          SCREENS[phase], target_index,
                          [(member["hp"], member["max_hp"]) for member in rules["party"]])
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
