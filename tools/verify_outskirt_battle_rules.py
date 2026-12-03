"""Validate the interactive Outskirt battle in runtime/editor on native APIs."""
from project_renderers import APIS, REFERENCE_API

import hashlib
import json
import math
import argparse
from functools import lru_cache
from itertools import product
from pathlib import Path
from PIL import Image

from battle_hud_visual_baseline import BASELINE, PHASES as VISUAL_PHASES, check_visual_baseline
from battle_message_visual import check_message_panel
from verify_outskirt_encounter import ASPECTS, BATTLE_IMPORTS, DISPLAY, HOSTS, compare, pixels

CAPTURE_FRAMES = Path(__file__).resolve().parents[1] / "tests/fixtures/outskirt_battle_rule_captures.json"
FRAME_FIXTURE = json.loads(CAPTURE_FRAMES.read_text(encoding="utf-8"))
PHASES = FRAME_FIXTURE["default_frames"]
EXTRA_PHASES = FRAME_FIXTURE["additional_frames"]
SCREENS = {"command": "command", "command-idle": "command", "second-command": "command",
           "move": "move", "move-second": "move", "target": "target",
           "move-orbit-start": "move", "move-orbit-middle": "move",
           "move-orbit-far": "move", "move-orbit-return": "move",
           "move-idle-dolly": "move", "move-idle-wes-start": "move",
           "move-idle-wes-zoom": "move",
           "move-idle-orbit": "move", "move-idle-return": "move",
           "target-second": "target",
           "resolving": "resolving", "bite-attack": "resolving",
           "bite-damage-start": "resolving", "bite-damage-onset": "resolving", "bite-damage": "resolving",
           "opponent-bite": "resolving",
           "opponent-bite-attack": "resolving", "opponent-bite-damage": "resolving",
           "next-turn": "command"}
RESEARCH_ROOT = Path("D:/Projects/Research/Pokemon/Colosseum")
FACE_ROOT = RESEARCH_ROOT / "BattleHud/colosseum_faces"
FACES = ("umbreon", "espeon", "zigzagoon", "poochyena")
FONT_ROOT = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/status_reference_font")
COMMAND_ROOT = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/retail_fonts/font1")
MOVE_FONT_ROOT = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/retail_fonts/font3")
MESSAGE_FONT_ROOT = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/retail_fonts/font0")
COMMAND_FRAME = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/vanilla/menu_009_upright.png")
TARGET_ATLAS = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/vanilla/menu003_upright.png")
MOVE_TYPE_ATLAS = Path("D:/Projects/Research/Pokemon/Colosseum/BattleHud/vanilla/menu005_upright.png")
STATUS_NAMES = ("UMBREON", "ESPEON", "ZIGZAGOON", "POOCHYENA")
ALL_STATUS_SLOTS = (0, 1, 2, 3)
FOCUSED_STATUS_SLOTS = {
    "resolving": (0,), "bite-attack": (0,),
    "bite-damage-start": (2,), "bite-damage-onset": (2,), "bite-damage": (2,),
    "opponent-bite": (3,), "opponent-bite-attack": (3,), "opponent-bite-damage": (1,),
}
PLAYER_BITE_IMPACTS = ("bite-damage-start", "bite-damage-onset", "bite-damage")

# Frozen from the binary-derived camera_program_spec oracle with seed 64,
# native model bounds, scene flags and templates. The six native RAM replay
# fixtures separately verify that oracle's position/FOV/RNG equations.
BITE_CAMERA_PROGRAMS = {
    "attack": {"origin": (-3.5, 0.0, -2.625), "start_delay": 56,
               "radius": 49.1248893737793, "height": 7.064416885375977,
               "yaw": (1.0880861282348633, 1.0880861282348633),
               "duration": 100, "fov": 39.567081451416016,
               "key_frames": ((0, 72), (72, 100)),
               "motion": 3, "pattern": 6, "rng": (63179678, 6)},
    "damage": {"origin": (3.5, 0.0, 2.625), "start_delay": 161,
               "radius": 38.945884704589844, "height": 8.3521728515625,
               "yaw": (-1.1168770790100098, -1.1111390590667725),
               "duration": 190, "fov": 22.404579162597656,
               "key_frames": ((0, 190), (190, 358)),
               "motion": 2, "pattern": 10, "rng": (590274527, 13)},
}


def native_move_eye(program: dict, action_delay: int) -> tuple[float, float, float]:
    # Native StartWaza publishes the first eye after a two-frame update;
    # the following callbacks advance at 30 Hz independently of render FPS.
    frames = max(0, action_delay - program["start_delay"] + 2)
    progress = min(1.0, frames / program["duration"])
    yaw = program["yaw"][0] + (program["yaw"][1] - program["yaw"][0]) * progress
    x, y, z = program["origin"]
    return (x + math.sin(yaw) * program["radius"] / 10,
            y + program["height"] / 10,
            z + math.cos(yaw) * program["radius"] / 10)


def load_status_font() -> list[int]:
    manifest = json.loads((FONT_ROOT / "manifest.json").read_text())
    expected_atlas = "8ebe2e1bc50a5109dff6f001cdd036a108a4296a8239b6229e717b20b9741ae7"
    assert manifest["atlas_sha256"] == expected_atlas
    assert hashlib.sha256((FONT_ROOT / "status_reference_ascii.png").read_bytes()).hexdigest() == expected_atlas
    needed = set("".join(STATUS_NAMES) + "0123456789/")
    assert needed <= set(manifest["reference_glyphs"]), "status text uses substitute glyphs"
    assert manifest["gender_glyphs"] == {"male": "{", "female": "}"}
    atlas = Image.open(FONT_ROOT / "status_reference_ascii.png").convert("RGBA")
    for char in needed | {"{", "}"}:
        index = ord(char) - 32
        x, y = index % 21 * 24, index // 21 * 24
        assert atlas.crop((x, y, x + 24, y + 24)).getchannel("A").getbbox(), char
    return manifest["advances_ascii"]


@lru_cache(maxsize=1)
def status_atlas() -> Image.Image:
    return Image.open(FONT_ROOT / "status_reference_ascii.png").getchannel("A")


def check_status_name(data: bytes, width: int, height: int,
                      name: str, index: int, advances: list[int], visible: bool = True) -> None:
    """Match every visible status-name glyph, including the lower-row S and P."""
    scale = min(1, height / 480, width / 640)
    source_x = (37, 13, 378, 402)[index]
    x = source_x * scale if index < 2 else width - (640 - source_x) * scale
    x += (12 if index < 2 else 69) * scale
    y = (48 if index in (0, 2) else 114) * scale + 6 * scale
    symbol = "}" if index == 3 else "{"
    group_width = sum(advances[ord(c) - 32] + 1 for c in name + symbol)
    name_scale = min(scale, (84 * scale - 1) / group_width)
    cell = math.floor(24 * name_scale + .5)
    atlas = status_atlas()
    expected = set()
    for char in name:
        glyph = ord(char) - 32
        left, top = math.floor(x + .5), math.floor(y + .5)
        glyph_expected = set()
        for row in range(cell):
            for col in range(cell):
                alpha = atlas.getpixel((glyph % 21 * 24 + col * 24 // cell,
                                        glyph // 21 * 24 + row * 24 // cell))
                if alpha > 170:
                    glyph_expected.add((left + col, top + row))
        expected.update(glyph_expected)
        if visible and index in (1, 3) and char in "SP":
            white = 0
            for col, row in glyph_expected:
                red, green, blue = data[(row * width + col) * 3:
                                        (row * width + col) * 3 + 3]
                white += min(red, green, blue) > 170 and \
                    max(red, green, blue) - min(red, green, blue) < 30
            assert white >= .96 * len(glyph_expected), (
                width, height, name, char, "lower status glyph top clipped",
                white, len(glyph_expected))
        x += (advances[glyph] + 1) * name_scale
    x0, x1 = min(x for x, _ in expected) - 1, max(x for x, _ in expected) + 1
    y0, y1 = min(y for _, y in expected) - 1, max(y for _, y in expected) + 1
    actual = set()
    for row in range(max(0, y0), min(height, y1 + 1)):
        for col in range(max(0, x0), min(width, x1 + 1)):
            red, green, blue = data[(row * width + col) * 3:(row * width + col) * 3 + 3]
            if min(red, green, blue) > 170 and max(red, green, blue) - min(red, green, blue) < 30:
                actual.add((col, row))
    best = max(len({(x + dx, y + dy) for x, y in expected} & actual)
               for dx in (-1, 0, 1) for dy in (-1, 0, 1))
    matches = best >= .85 * len(expected) and best >= .85 * len(actual)
    assert matches == visible, (width, height, name, "status name visibility or mask differs",
                                visible, best, len(expected), len(actual))


def check_status_text_fit(data: bytes, width: int, height: int,
                          advances: list[int], visible_slots: tuple[int, ...] = ALL_STATUS_SLOTS) -> list[int]:
    """Check real name, symbol, level and HP pixels against retail text fields."""
    scale = min(1, height / 480, width / 640)

    def pixels_where(x: float, y: float, w: float, h: float,
                     predicate) -> list[tuple[int, int]]:
        points = []
        for row in range(max(0, math.floor(y)), min(height, math.ceil(y + h))):
            for col in range(max(0, math.floor(x)), min(width, math.ceil(x + w))):
                rgb = data[(row * width + col) * 3:(row * width + col) * 3 + 3]
                if predicate(*rgb):
                    points.append((col, row))
        return points

    def white_points(x: float, y: float, w: float, h: float) -> list[tuple[int, int]]:
        return pixels_where(x, y, w, h,
                            lambda r, g, b: min(r, g, b) > 170 and
                            max(r, g, b) - min(r, g, b) < 30)

    def check_number_field(x: float, y: float, w: float, h: float, label: str) -> None:
        points = white_points(x - 3, y - 3, w + 6, h + 6)
        assert points, (width, height, label, "number missing")
        assert all(math.ceil(x - 1e-4) <= col < math.floor(x + w + 1e-4) and
                   math.ceil(y - 1e-4) <= row < math.floor(y + h + 1e-4)
                   for col, row in points), (width, height, label, "number outside retail field")

    gender_ink = []
    for index, name in enumerate(STATUS_NAMES):
        visible = index in visible_slots
        check_status_name(data, width, height, name, index, advances, visible)
        if not visible:
            continue
        source_x = (37, 13, 378, 402)[index]
        origin_x = source_x * scale if index < 2 else width - (640 - source_x) * scale
        origin_y = (48 if index in (0, 2) else 114) * scale
        name_x = origin_x + (12 if index < 2 else 69) * scale
        glyph = "}" if index == 3 else "{"
        total_width = sum(advances[ord(c) - 32] + 1 for c in name + glyph)
        name_scale = min(scale, (84 * scale - 1) / total_width)
        name_width = sum(advances[ord(c) - 32] + 1 for c in name) * name_scale
        symbol = pixels_where(name_x + name_width + 1, origin_y + 10 * scale,
                              15 * scale, 15 * scale,
                              (lambda r, g, b: r > g * 1.5 and r > b * 1.3 and r > 95)
                              if index == 3 else
                              (lambda r, g, b: b > r * 1.3 and b > g * 1.12 and b > 95))
        assert len(symbol) >= max(8, round(12 * scale)), (
            width, height, index, "gender message glyph missing", len(symbol))
        name_pixels = white_points(name_x, origin_y + 10 * scale,
                                   84 * scale + 2, 16 * scale)
        assert name_pixels and \
            max(col for col, _ in name_pixels) < min(col for col, _ in symbol), (
                width, height, index, "name and gender overlap")
        assert max(col for col, _ in symbol) < math.ceil(name_x + 84 * scale + 2), (
            width, height, index, "gender outside name field")
        level_x = origin_x + (121 if index < 2 else 178) * scale
        check_number_field(level_x, origin_y + 12 * scale,
                           33 * scale, 14 * scale, f"level {index}")
        if index < 2:
            check_number_field(origin_x + 34 * scale, origin_y + 38 * scale,
                               77 * scale, 14 * scale, f"HP {index}")
        gender_ink.append(len(symbol))
    return gender_ink


@lru_cache(maxsize=1)
def check_hp_strip_source() -> None:
    atlas = Image.open(TARGET_ATLAS).convert("RGBA")
    for left in (0, 32, 64):
        for y in range(36, 43):
            assert all(atlas.getpixel((x, y))[3] == 255
                       for x in range(left, left + 31))
            assert atlas.getpixel((left + 31, y))[3] == 0


def check_full_hp_edges(data: bytes, width: int, height: int,
                        hp_values: list[tuple[float, int]],
                        visible_slots: tuple[int, ...] = ALL_STATUS_SLOTS) -> None:
    check_hp_strip_source()
    scale = min(1, height / 480, width / 640)
    for index, (hp, maximum) in enumerate(hp_values):
        if index not in visible_slots or hp <= 0 or hp != maximum:
            continue
        source_x = (37, 13, 378, 402)[index]
        origin_x = source_x * scale if index < 2 else width - (640 - source_x) * scale
        origin_y = (48 if index in (0, 2) else 114) * scale
        fill_left = 33 if index < 2 else 90
        right = math.floor(origin_x + (fill_left + 126) * scale + .5)
        row = math.floor(origin_y + 32 * scale + .5)
        edge = data[(row * width + right - 1) * 3:(row * width + right) * 3]
        inside_x = right - max(3, math.floor(5 * scale + .5))
        inside = data[(row * width + inside_x) * 3:
                      (row * width + inside_x + 1) * 3]
        assert edge[1] >= .8 * inside[1] and edge[1] > 100, (
            width, height, index, "full HP right edge darkened", edge, inside)


def font_source_path(recorded_path: str) -> Path:
    path = Path(recorded_path)
    published_root = Path("D:/ProjectData/Research/PokemonColosseum")
    if path.is_relative_to(published_root) and not path.is_file():
        return RESEARCH_ROOT / path.relative_to(published_root)
    return path


def check_retail_font(root: Path, font_id: int, expected_hash: str) -> set[str]:
    manifest = json.loads((root / "manifest.json").read_text())
    assert manifest["font_id"] == font_id
    assert manifest["source_sha1"] == "870e8b9693ca780782d80f22a6a4572d8ba9458f"
    assert hashlib.sha1(font_source_path(manifest["source"]).read_bytes()).hexdigest() == \
        manifest["source_sha1"]
    assert hashlib.sha256(font_source_path(manifest["source_rel"]).read_bytes()).hexdigest() == \
        manifest["source_rel_sha256"] == \
        "0c89e679305f5e84eff3c774b542120c727ff350a0841cfc516235b3556df69e"
    assert manifest["encoding"] == "I4 alpha, original GameCube message glyphs"
    assert len(manifest["advances_ascii"]) == 96
    assert len(manifest["source_advances_ascii"]) == 96
    assert all((source == encoded + 1) if source else encoded == 0
               for source, encoded in zip(manifest["source_advances_ascii"],
                                          manifest["advances_ascii"]))
    atlas_path = root / f"font{font_id}_ascii.png"
    assert hashlib.sha256(atlas_path.read_bytes()).hexdigest() == \
        manifest["atlas_sha256"] == expected_hash
    atlas = Image.open(atlas_path).convert("RGBA")
    cell = manifest["cell"][0]
    columns = manifest["columns"]
    assert (cell, columns) == ((32, 16) if font_id == 0 else (24, 21))
    glyphs = set()
    for codepoint in range(32, 128):
        index = codepoint - 32
        x, y = index % columns * cell, index // columns * cell
        if atlas.crop((x, y, x + cell, y + cell)).getchannel("A").getbbox():
            glyphs.add(chr(codepoint))
    return glyphs


def check_command_sources() -> None:
    glyphs = check_retail_font(COMMAND_ROOT, 1,
                               "f5cf7aa15109183b41422b73d7797a793af2793b4de8161436d8dbe56d6e59e9")
    assert set("UMBREONESPEONFIGHTITEMSPKMNCALL0123456789/") <= glyphs
    assert hashlib.sha256(COMMAND_FRAME.read_bytes()).hexdigest() == \
        "7fcce6ce8a59af63d2468f580ab82ae392dcd5d4364069dfb7a01fc312dccc51"
    assert hashlib.sha256(TARGET_ATLAS.read_bytes()).hexdigest() == \
        "a87699426067ab6df556131c4580cce1b02f7e3cf473249b59f62ae7c0093238"
    assert Image.open(TARGET_ATLAS).convert("RGBA").getpixel((224, 220)) == \
        (0, 216, 248, 255)
    assert hashlib.sha256(MOVE_TYPE_ATLAS.read_bytes()).hexdigest() == \
        "39e82e3672456d2a942b740b4c6eb2436f05ffd921a6af18e7275b7d93c58ccc"


def check_move_font_sources() -> set[str]:
    glyphs = check_retail_font(MOVE_FONT_ROOT, 3,
                               "35f6c7fd9afd7f300c0b24fdf6b28be9265c58807a24f1a2505e9241aa229a21")
    assert set("BITEQUICKATTACKSNARLSECRETPOWER") <= glyphs
    return glyphs


def check_message_font_sources() -> None:
    glyphs = check_retail_font(MESSAGE_FONT_ROOT, 0,
                               "6a6a9003060d4023fc0b550087a6b5d5eb5b1594acf61326d41bbfbada008a8d")
    assert set("ESPEON used SWIFT! It's super effective! It's not very effective...") - {" "} <= glyphs


@lru_cache(maxsize=2)
def retail_atlas(font_id: int) -> tuple[Image.Image, list[int]]:
    root = MESSAGE_FONT_ROOT if font_id == 0 else \
        COMMAND_ROOT if font_id == 1 else MOVE_FONT_ROOT
    image = Image.open(root / f"font{font_id}_ascii.png").getchannel("A")
    advances = json.loads((root / "manifest.json").read_text())["advances_ascii"]
    return image, advances


def check_retail_text(data: bytes, width: int, height: int,
                      word: str, font_id: int, source_x: int, source_y: int) -> None:
    """Match capture letter pixels to the DOL mask at the menu-item origin."""
    atlas, advances = retail_atlas(font_id)
    root = MESSAGE_FONT_ROOT if font_id == 0 else \
        COMMAND_ROOT if font_id == 1 else MOVE_FONT_ROOT
    manifest = json.loads((root / "manifest.json").read_text())
    source_cell = manifest["cell"][0]
    columns = manifest["columns"]
    scale = min(1, height / 480, width / 640)
    x = source_x * scale
    y = height - (480 - source_y) * scale
    cell = math.floor(source_cell * scale + .5)
    expected = set()
    for char in word:
        index = ord(char) - 32
        glyph_x = math.floor(x + .5)
        glyph_y = math.floor(y + .5)
        for row in range(cell):
            for col in range(cell):
                opacity = atlas.getpixel((index % columns * source_cell + col * source_cell // cell,
                                          index // columns * source_cell + row * source_cell // cell))
                if opacity > 128:
                    expected.add((glyph_x + col, glyph_y + row))
        x += (advances[index] + 1) * scale
    assert expected, word
    x0, x1 = min(point[0] for point in expected) - 1, max(point[0] for point in expected) + 1
    y0, y1 = min(point[1] for point in expected) - 1, max(point[1] for point in expected) + 1
    actual = set()
    for row in range(max(0, y0), min(height, y1 + 1)):
        for col in range(max(0, x0), min(width, x1 + 1)):
            red, green, blue = data[(row * width + col) * 3:(row * width + col) * 3 + 3]
            if min(red, green, blue) > 170 and max(red, green, blue) - min(red, green, blue) < 30:
                actual.add((col, row))
    best = max((len({(x + dx, y + dy) for x, y in expected} & actual)
                for dx in (-1, 0, 1) for dy in (-1, 0, 1)), default=0)
    assert best >= .85 * len(expected) and best >= .85 * len(actual), (
        width, height, word, font_id, "retail glyph mask differs", best,
        len(expected), len(actual))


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
            hp_values: list[tuple[float, int]] | None = None,
            command_name: str = "UMBREON",
            selected_move_type: str = "",
            selected_move_pp: tuple[int, int] | None = None,
            cursor_index: int = 0,
            message_words: tuple[str, ...] = ("ESPEON used", "SWIFT!"),
            background: bytes | None = None,
            visible_slots: tuple[int, ...] | None = None) -> dict:
    scale = min(1, height / 400, width / 640)
    status_scale = min(1, height / 480, width / 640)

    def region(x: float, y: float, w: float, h: float) -> list[tuple[int, int, int]]:
        return [tuple(data[(row * width + col) * 3:(row * width + col) * 3 + 3])
                for row in range(max(0, int(y)), min(height, int(y + h)))
                for col in range(max(0, int(x)), min(width, int(x + w)))]

    def white_extent(x: float, y: float, w: float, h: float) -> tuple[int, int]:
        points = []
        for row in range(max(0, int(y)), min(height, int(y + h))):
            for col in range(max(0, int(x)), min(width, int(x + w))):
                rgb = data[(row * width + col) * 3:(row * width + col) * 3 + 3]
                if min(rgb) > 180 and max(rgb) - min(rgb) < 30:
                    points.append((col, row))
        assert points, (width, height, "missing white lettering", x, y)
        return max(col for col, _ in points) - min(col for col, _ in points) + 1, \
            max(row for _, row in points) - min(row for _, row in points) + 1

    portraits = []
    portrait_errors = []
    frame_metal = []
    exp_fill = []
    if visible_slots is None:
        visible_slots = (0, 1) if screen == "result" else ALL_STATUS_SLOTS
    gender_ink = check_status_text_fit(data, width, height, font_advances, visible_slots)
    if hp_values:
        check_full_hp_edges(data, width, height, hp_values, visible_slots)
    for index in range(4):
        x = (37, 13, 378, 402)[index]
        origin_x = x * status_scale if index < 2 else width - (640 - x) * status_scale
        origin_y = (48 if index in (0, 2) else 114) * status_scale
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
        comparison = comparisons[best]
        if index not in visible_slots:
            assert comparison["mae_8bit"] > 5, (
                width, height, FACES[index], "hidden portrait remains visible", comparison)
            continue
        face = candidates[best]
        distinct = len({(red // 16, green // 16, blue // 16)
                        for red, green, blue in face})
        assert distinct > 45, (width, height, index, distinct)
        portraits.append(distinct)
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
    if len(exp_fill) == 2:
        assert exp_fill[0] > exp_fill[1] * 1.3, (width, height, "EXP progress", exp_fill)

    menu = (region(37 * status_scale, height - 161 * status_scale,
                   (566 if screen == "move" else 307) * status_scale,
                   122 * status_scale)
            if screen in ("command", "move") else
            region(38 * scale, height - 155 * scale, 280 * scale, 116 * scale))
    dark = sum(max(color) < 85 for color in menu)
    white = sum(min(color) > 170 for color in menu)
    red = sum(r > g * 1.45 and r > b * 1.45 and r > 90 for r, g, b in menu)
    if screen not in ("target", "resolving"):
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
            source_x, source_y = ((232, 61), (208, 127),
                                  (348, 61), (371, 127))[index]
            arrow_x = (source_x * status_scale if index < 2 else
                       width - (640 - source_x) * status_scale)
            arrow_y = source_y * status_scale
            arrow = region(arrow_x, arrow_y, 30 * status_scale, 32 * status_scale)
            cyan = sum(g > 155 and b > 185 and r < 65 and b > g
                       for r, g, b in arrow)
            assert (cyan > 45 * status_scale * status_scale) == (index == target_index), (
                width, height, "retail blue target cursor", index, cyan)
    if screen == "command":
        check_retail_text(data, width, height, command_name, 1, 62, 330)
        for word, x, y in (("FIGHT", 87, 373), ("ITEMS", 227, 373),
                           ("PKMN", 87, 401), ("CALL", 227, 401)):
            check_retail_text(data, width, height, word, 1, x, y)
        right_cell = region(190 * scale, height - 108 * scale,
                            105 * scale, 60 * scale)
        assert sum(min(color) > 170 for color in right_cell) > 45, (
            width, height, "Items/Call column missing")
        # Opaque bevel pixels from the retail menu_009 frame remain source-
        # colored after the viewport transform on every native renderer.
        atlas = Image.open(COMMAND_FRAME).convert("RGB")
        for source_x, source_y in ((4, 10), (8, 20)):
            px = round((37 + source_x) * status_scale)
            py = round(height - (480 - (319 + source_y)) * status_scale)
            actual = data[(py * width + px) * 3:(py * width + px) * 3 + 3]
            expected = atlas.getpixel((source_x, source_y))
            assert max(abs(a - b) for a, b in zip(actual, expected)) < 12, (
                width, height, "retail command frame missing", actual, expected)
        for word, x, y, word_width in ((command_name, 62, 332, 115),
                                       ("FIGHT", 87, 373, 68),
                                       ("ITEMS", 227, 373, 72),
                                       ("PKMN", 87, 401, 68),
                                       ("CALL", 227, 401, 66)):
            text = region(x * status_scale,
                          height - (480 - y) * status_scale,
                          word_width * status_scale, 22 * status_scale)
            bright = sum(min(color) > 170 for color in text)
            assert bright > 25 * status_scale, (
                width, height, "retail command text missing", word, bright)
    if screen == "move":
        check_retail_text(data, width, height, command_name, 1, 62, 330)
        for word, x, y in (("BITE", 87, 373), ("QUICK ATTACK", 87, 401),
                           ("SNARL", 255, 373), ("TACKLE", 255, 401)):
            check_retail_text(data, width, height, word, 3, x, y)
        if selected_move_pp:
            _, advances = retail_atlas(1)
            current, maximum = map(str, selected_move_pp)
            def source_width(value: str) -> int:
                return sum(advances[ord(char) - 32] + 1 for char in value)
            check_retail_text(data, width, height, current, 1,
                              537 - source_width(current), 371)
            check_retail_text(data, width, height, "/", 1, 537, 371)
            check_retail_text(data, width, height, maximum, 1,
                              581 - source_width(maximum), 371)
        title_width, title_height = white_extent(62 * status_scale,
            height - (480 - 332) * status_scale, 120 * status_scale, 24 * status_scale)
        assert title_width >= 95 * status_scale and title_height >= 12 * status_scale, (
            width, height, "Fight title shrank", title_width, title_height)
        pp_width, pp_height = white_extent(503 * status_scale,
            height - (480 - 370) * status_scale, 79 * status_scale, 27 * status_scale)
        assert pp_width >= 60 * status_scale and pp_height >= 13 * status_scale, (
            width, height, "Fight PP figures shrank", pp_width, pp_height)
        pp = region(510 * status_scale,
                    height - (480 - 369) * status_scale,
                    70 * status_scale, 20 * status_scale)
        assert sum(min(color) > 170 for color in pp) > 60 * status_scale, (
            width, height, "selected move PP missing")
        badge = region(502 * status_scale,
                       height - (480 - 393) * status_scale,
                       79 * status_scale, 28 * status_scale)
        brown = sum(r > g * 1.14 and g > b * 1.05 and 60 < r < 180
                    for r, g, b in badge)
        if selected_move_type == "dark":
            assert brown > 250 * status_scale * status_scale, (
                width, height, "retail Dark type badge missing", brown)
        elif selected_move_type == "normal":
            olive = sum(r > 80 and abs(r - g) < 35 and g > b * 1.25 and b < 150
                        for r, g, b in badge)
            assert brown < 40 * status_scale * status_scale, (
                width, height, "retail Normal type badge missing", brown)
            assert olive > 180 * status_scale * status_scale, (
                width, height, "retail Normal type fill missing", olive)
        for word, x, y, w in (("BITE", 87, 373, 65),
                              ("QUICK ATTACK", 87, 401, 145),
                              ("SNARL", 255, 373, 120),
                              ("TACKLE", 255, 401, 105)):
            text = region(x * status_scale,
                          height - (480 - y) * status_scale,
                          w * status_scale, 23 * status_scale)
            assert sum(min(color) > 170 for color in text) > 25 * status_scale, (
                width, height, "move text missing", word)
            _, text_height = white_extent(x * status_scale,
                height - (480 - y) * status_scale, w * status_scale, 23 * status_scale)
            assert text_height >= 12 * status_scale, (
                width, height, "Fight move lettering shrank", word, text_height)
    if screen in ("command", "move") and cursor_index < 4:
        row = cursor_index % 2
        cursor_x = (234 if screen == "move" else 206) if cursor_index >= 2 else 66
        text_x = (255 if screen == "move" else 227) if cursor_index >= 2 else 87
        top = height - (480 - (365 + row * 28)) * status_scale
        left = round(cursor_x * status_scale)
        right = round((cursor_x + 18) * status_scale)
        text_left = round(text_x * status_scale)
        text_right = round((text_x + 80) * status_scale)
        red_y = []
        text_y = []
        for y in range(max(0, round(top)), min(height, round(top + 28 * status_scale))):
            for x in range(left, right):
                r, g, b = data[(y * width + x) * 3:(y * width + x) * 3 + 3]
                if r > 100 and r > g * 1.7 and r > b * 1.3:
                    red_y.append(y)
            for x in range(text_left, text_right):
                r, g, b = data[(y * width + x) * 3:(y * width + x) * 3 + 3]
                if min(r, g, b) > 170 and max(r, g, b) - min(r, g, b) < 30:
                    text_y.append(y)
        assert red_y and text_y and abs(sum(red_y) / len(red_y) -
                                        sum(text_y) / len(text_y)) <= 2.5, (
            width, height, "menu pointer vertically misaligned", cursor_index)
    panel_metrics = None
    if screen == "resolving" and message_words:
        for index, line in enumerate(message_words):
            # This lowercase result's retail ink spans rows [7,25), including
            # the descender in "super"; center it on the one-line panel at 426.
            origin_y = 410 if len(message_words) == 1 else \
                411 - 33 * (len(message_words) - 1 - index)
            check_retail_text(data, width, height, line, 0, 53,
                              origin_y)
        panel_mid = height - (42 + (24 + 33 * (len(message_words) - 1)) / 2) * status_scale
        glyph_rows = []
        for y in range(round(panel_mid - 27 * status_scale),
                       round(panel_mid + 27 * status_scale)):
            for x in range(round(53 * status_scale), round(205 * status_scale)):
                r, g, b = data[(y * width + x) * 3:(y * width + x) * 3 + 3]
                if min(r, g, b) > 170 and max(r, g, b) - min(r, g, b) < 30:
                    glyph_rows.append(y)
        assert glyph_rows and abs((min(glyph_rows) + max(glyph_rows)) / 2 -
                                  panel_mid) <= 2 * status_scale, (
            width, height, "message text block vertically off-center",
            (min(glyph_rows), max(glyph_rows)) if glyph_rows else None, panel_mid)
        assert background is not None, "Resolving captures require the paired background frame"
        panel_metrics = check_message_panel(data, background, width, height, len(message_words))
        old_command_edge = region(283 * scale, height - 105 * scale,
                                  60 * scale, 76 * scale)
        assert sum(max(color) < 80 for color in old_command_edge) < len(old_command_edge) * .07, (
            width, height, "command panel still visible during move message")
    elif screen == "resolving":
        assert background is not None, "Resolving captures require the paired background frame"
        top = height - math.ceil(160 * status_scale)
        right = math.ceil(340 * status_scale)
        for row in range(top, height):
            start = row * width * 3
            end = start + right * 3
            assert data[start:end] == background[start:end], (
                width, height, "an overlay is visible during impact", row)

    strip = region(width / 2 - 90 * scale, height - 44 * scale,
                   180 * scale, 42 * scale)
    # The removed controller strip used green A/red B buttons. Battle models
    # can now pass behind this area; Zigzagoon's brown coat and gold eye must
    # not count as a controller button.
    saturated = sum(
        max(color) - min(color) > 65 and
        ((color[0] > color[1] * 1.3 and color[0] > color[2] * 1.3 and color[0] > 90) or
         (color[1] > color[0] * 1.25 and color[1] > color[2] * 1.25 and color[1] > 90))
        for color in strip)
    assert saturated < len(strip) * .025, (
        width, height, "old controller strip", saturated)
    return {"message_panel": panel_metrics,
            "portrait_detail": portraits, "portrait_mae": portrait_errors,
            "portrait_frame_metal": frame_metal, "exp_blue_pixels": exp_fill,
            "gender_ink_pixels": gender_ink,
            "menu_dark": dark,
            "menu_white": white, "menu_red": red, "strip_saturated": saturated}


def resized_status(root: Path, viewport: str) -> None:
    width, height = (512, 288) if viewport == "compact" else (1280, 720)
    advances = load_status_font()
    captures = {}
    rules = None
    for api in APIS:
        label = f"16x9-command-{api}-runtime"
        state = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe") else "utf-8",
                               errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        assert (state["width"], state["height"]) == (width, height), label
        assert state["api"] == api and state["host"] == "runtime", label
        assert state["battle"]["rules"]["screen"] == "command", label
        if rules is None:
            rules = state["battle"]["rules"]
        else:
            assert state["battle"]["rules"] == rules, label
        data = pixels(root / f"{label}.png", [0, 0, width, height])
        check_status_text_fit(data, width, height, advances)
        check_full_hp_edges(data, width, height,
                            [(member["hp"], member["max_hp"])
                             for member in state["battle"]["rules"]["party"]])
        captures[api] = data
    for api in APIS[1:]:
        difference = compare(captures[REFERENCE_API], captures[api])
        assert difference["mae_8bit"] <= 1.0 and \
            difference["changed_over_8_ratio"] <= .05, (api, difference)
    print(f"PASS 3 {viewport} status captures, text fields and full-HP edges")


def bite_effect_pixel_floor(height: int) -> float:
    # The camera preserves vertical FOV. Compare projected areas at the same height.
    return 250 * (height / ASPECTS["16x9"][1]) ** 2


def bite_visible_pixels(data: bytes, width: int, height: int) -> int:
    count = 0
    for y in range(int(height * .28), int(height * .76)):
        for x in range(int(width * .35), int(width * .80)):
            offset = (y * width + x) * 3
            red, green, blue = data[offset:offset + 3]
            if blue > red + 5 and red > green + 10 and \
                    blue > green + 30 and red > 95:
                count += 1
    return count


def bite_attack_visible_pixels(data: bytes, width: int, height: int,
                               lower: bool = False) -> int:
    count = 0
    start, end = (.46, .72) if lower else (.03, .38)
    for y in range(int(height * start), int(height * end)):
        for x in range(int(width * .25), int(width * .75)):
            offset = (y * width + x) * 3
            red, green, blue = data[offset:offset + 3]
            if blue > red + 5 and red > green + 10 and \
                    blue > green + 30 and red > 95:
                count += 1
    return count


def main(root: Path, phases: dict[str, int] = PHASES,
         hosts: tuple[str, ...] = HOSTS,
         aspects: tuple[str, ...] = tuple(ASPECTS),
         apis: tuple[str, ...] = tuple(APIS)) -> None:
    reference_api = REFERENCE_API if REFERENCE_API in apis else apis[0]
    baseline = json.loads(BASELINE.read_text(encoding="utf-8"))
    assert baseline["schema"] == "pokemon-cyberpunk-battle-hud-visual-baseline-v1"
    assert set(baseline["captures"]) == {
        f"{aspect}-{phase}" for aspect in ASPECTS for phase in VISUAL_PHASES}
    captured = {}
    backgrounds = {}
    states = {}
    face_references = load_face_references()
    font_advances = load_status_font()
    check_command_sources()
    move_glyphs = check_move_font_sources()
    check_message_font_sources()
    report = {"schema": "pokemon-cyberpunk-battle-rules-parity-v1",
              "captures": [], "comparisons": []}
    for aspect, phase, api, host in product(aspects, phases, apis, hosts):
        label = f"{aspect}-{phase}-{api}-{host}"
        state = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe") else "utf-8",
                               errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        assert state["schema"] == "phlosion-outskirt-encounter-v1", label
        assert state["host"] == host and state["api"] == api, label
        assert state["render_frame"] == phases[phase] + (host == "editor"), label
        assert (state["width"], state["height"]) == ASPECTS[aspect], label
        assert state["mode"] == "battle" and state["encounter_count"] == 1, label
        assert tuple(asset["identity"] for asset in state["imports"]) == BATTLE_IMPORTS, label
        battle = state["battle"]
        rules = battle["rules"]
        assert battle["interactive"] and battle["phase"] == "interactive", label
        assert battle["encounter"]["hud_visible"], label
        if phase.startswith("bite-") or phase in ("opponent-bite-attack", "opponent-bite-damage"):
            assert battle["encounter"]["effect_visible"] and \
                battle["encounter"]["vfx_active"], label
            assert (battle["encounter"]["bite_attack_vfx_active"],
                    battle["encounter"]["bite_damage_vfx_active"]) == \
                (phase.endswith("bite-attack"),
                 phase in (*PLAYER_BITE_IMPACTS, "opponent-bite-damage")), label
            if phase == "bite-damage-start":
                assert battle["encounter"]["audio_voices"] == 0 and \
                    battle["encounter"]["audio_peak"] == 0, label
            else:
                assert battle["encounter"]["audio_voices"] > 0 and \
                    battle["encounter"]["audio_peak"] > .01, label
            assert rules["current_action"]["move"] == "Bite" and \
                rules["current_action"]["target"] == (1 if phase.startswith("opponent-") else 2) and \
                rules["current_action"]["vfx_cue"] == "bite", label
        else:
            assert not battle["encounter"]["effect_visible"], label
        assert rules["screen"] == SCREENS[phase] and rules["outcome"] == "none", label
        expected_camera = {
            "resolving": ("attack", 0),
            "bite-attack": ("effect", 0),
            "bite-damage-start": ("impact", 2),
            "bite-damage-onset": ("impact", 2),
            "bite-damage": ("impact", 2),
            "opponent-bite": ("attack", 3),
            "opponent-bite-attack": ("effect", 3),
            "opponent-bite-damage": ("impact", 1),
        }.get(phase)
        if expected_camera:
            assert (battle["camera_mode"], battle["camera_subject"]) == expected_camera, label
            if phase in ("resolving", "bite-attack", *PLAYER_BITE_IMPACTS):
                damage = phase in PLAYER_BITE_IMPACTS
                program = BITE_CAMERA_PROGRAMS["damage" if damage else "attack"]
                phase_index = int(damage)
                eye = native_move_eye(program, rules["action_delay"])
                # The target is the visually reviewed animated spine at these
                # integration frames; the eye/lens come independently
                # from the qualified native generator above.
                interest = {
                    "resolving": (-3.55035281, .41714218, -2.62435269),
                    "bite-attack": (-2.39328408, .37175089, -2.60833907),
                    "bite-damage-start": (3.19424701, .33035928, 2.60507011),
                    "bite-damage-onset": (3.20315051, .34826595, 2.60626078),
                    "bite-damage": (4.40571117, .54283524, 2.60425496),
                }[phase]
                assert max(abs(a - b) for a, b in
                           zip(battle["camera"]["position"], eye)) < .0002, label
                assert math.dist(battle["camera"]["target"], interest) < .005, label
                assert abs(battle["camera"]["fov"] - program["fov"]) < .002, label
                rng = battle["move_camera_random"]
                assert (rng["state"], rng["draw_count"], rng["previous_motion"]) == \
                    (*program["rng"], program["motion"]), label
                cached_phases = battle["move_camera_phases"]
                assert len(cached_phases) == phase_index + 1, label
                shot = cached_phases[phase_index]
                assert (shot["phase"], shot["cue"], shot["turn"],
                        shot["action_index"], shot["subject"],
                        shot["start_delay"], shot["motion"],
                        shot["fov_pattern"], shot["duration_frames"]) == \
                    (phase_index, "bite", 1, 1, 2 if damage else 0,
                     program["start_delay"], program["motion"],
                     program["pattern"], program["duration"]), label
                assert abs(shot["fov_initial"] - program["fov"]) < .002, label
                assert len(shot["fov_keys"]) == 2, label
                for key, (start, end) in zip(shot["fov_keys"], program["key_frames"]):
                    assert (key["start_frame"], key["end_frame"]) == (start, end) and \
                        abs(key["start"] - program["fov"]) < .002 and \
                        abs(key["end"] - program["fov"]) < .002, label
                target_from_follow = [a + b for a, b in zip(
                    battle["actors"][shot["subject"]]["position"],
                    shot["follow"]["current"])]
                assert math.dist(battle["camera"]["target"],
                                 target_from_follow) < .00002, label
        elif phase in ("command-idle", "move-orbit-far",
                       "move-idle-dolly", "move-idle-wes-start",
                       "move-idle-wes-zoom", "move-idle-orbit"):
            assert battle["camera_mode"] == "idle" and 0 <= battle["camera_subject"] < 6, label
        else:
            assert battle["camera_mode"] == "floor" and battle["camera_subject"] == -1, label
        if phase == "command":
            assert battle["camera_motion"] == 0, label
            assert 15 <= battle["camera"]["distance"] < 25, label
        if phase == "command-idle":
            assert battle["camera_subject"] == 0 and battle["camera_motion"] == 1, label
            assert 0 <= battle["camera_idle_frames"] < 200, label
            assert max(abs(actual - expected) for actual, expected in zip(
                battle["camera"]["target"], (-3.251, .386, -2.625))) < .002, label
        if phase == "move-orbit-far":
            assert battle["camera_subject"] == 0 and battle["camera_motion"] == 1, label
        expected_idle = {"move-idle-dolly": (1, 0),
                         "move-idle-wes-start": (4, 1),
                         "move-idle-wes-zoom": (4, 1),
                         "move-idle-orbit": (2, 2)}.get(phase)
        if expected_idle:
            assert (battle["camera_subject"], battle["camera_motion"]) == expected_idle, label
            assert 15 <= battle["camera"]["fov"] <= 85, label
        if phase == "move-idle-dolly":
            assert max(abs(actual - expected) for actual, expected in zip(
                battle["camera"]["target"], (-3.370, .354, 2.542))) < .002, label
        if phase == "command-idle" or phase.startswith(("move-orbit-", "move-idle-")):
            assert battle["camera_floor_frames"] == phases[phase] - 45, label
        if battle["camera_mode"] == "floor":
            camera = battle["camera"]
            # Native Willie HSD eye samples, interpolated between adjacent
            # traced source frames where a replay phase falls between them.
            native_eye = {
                7: (-.15675, 6.99847, 15.68569),
                12: (-.35311, 6.99848, 15.68165),
                13: (-.39239, 6.99848, 15.68085),
                15: (-.47128, 6.99848, 15.67855),
                # Interpolated between the native frames at 15 and 27.
                18: (-.59117, 6.99850, 15.67159),
                27: (-.95082, 6.99856, 15.65072),
                30: (-1.07177, 6.99858, 15.64092),
                # Polar interpolation between native Willie frames 30/105.
                53: (-2.01961, 6.99861, 15.53793),
                54: (-2.06065, 6.99862, 15.53214),
                105: (-4.12566, 6.99869, 15.09470),
                150: (-5.87091, 6.99857, 14.49732),
                395: (-13.39278, 6.99875, 8.11270),
            }
            # This later return is a game regression of the continuing fitted
            # floor clip, not a newly measured retail landmark.
            expected_position = ((15.6694117, 6.9989214, .4770399)
                                 if phase == "move-idle-return" else
                                 native_eye.get(battle["camera_floor_frames"]))
            assert expected_position is not None, (label, "unqualified floor eye phase")
            assert max(abs(actual - expected) for actual, expected in
                       zip(camera["position"], expected_position)) < .025, label
            # Independent synchronized retail Outskirt lens readings at these
            # replay phases (the clip advances one frame per two battle ticks).
            native_fov = {7: 39.0902, 12: 39.0900, 13: 39.0899,
                          15: 39.0898, 18: 39.08958, 27: 39.0889, 30: 39.0885,
                          53: 39.08482, 54: 39.08466,
                          105: 39.0765, 150: 36.7385, 395: 30.3044}
            expected_fov = (39.0514259 if phase == "move-idle-return" else
                            native_fov.get(battle["camera_floor_frames"]))
            assert expected_fov is not None, (label, "unqualified floor lens phase")
            assert abs(camera["fov"] - expected_fov) < .06, label
            assert abs(camera["forward"][1] +
                       1.7888 / math.hypot(4.6053, 1.7888)) < .01, label
            if phase == "move-orbit-return":
                # Midpoint of live Willie eye samples at frames 197/198.
                source_eye = (-13.39278, 6.99875, 8.11270)
                assert max(abs(actual - expected) for actual, expected in
                           zip(camera["position"], source_eye)) < .005, label
        assert len(rules["party"]) == 4 and len(battle["actors"]) == 6, label
        assert [member["name"] for member in rules["party"]] == [
            "Umbreon", "Espeon", "Zigzagoon", "Poochyena"], label
        assert [member["portrait"] for member in rules["party"]] == [
            "umbreon.png", "espeon.png", "zigzagoon.png", "poochyena.png"], label
        assert [member["gender"] for member in rules["party"]] == [
            "male", "male", "male", "female"], label
        assert [member["exp_percent"] for member in rules["party"][:2]] == [70, 40], label
        assert [member["level"] for member in rules["party"]] == [26, 26, 17, 17], label
        for member in rules["party"][:2]:
            for move in member["moves"]:
                assert set(move["name"].upper()) - {" "} <= move_glyphs, (
                    label, "Fight move missing in retail font", move["name"])
        if phase in ("command", "second-command"):
            assert rules["turn"] == 1 and rules["party"][2]["hp"] == 52, label
        if phase == "second-command":
            assert rules["actor"] == 1 and rules["cursor"] == 0, label
        if rules["screen"] == "move":
            assert rules["actor"] == 0 and rules["options"][0]["label"].startswith("Bite"), label
            assert rules["cursor"] == (1 if phase == "move-second" else 0), label
            selected = rules["party"][0]["moves"][rules["cursor"]]
            assert (selected["type"], selected["pp"], selected["max_pp"]) == \
                (("normal", 30, 30) if phase == "move-second" else ("dark", 25, 25)), label
        if phase in ("target", "target-second"):
            assert rules["actor"] == 1 and len(rules["options"]) == 2, label
            assert rules["cursor"] == (1 if phase == "target-second" else 0), label
        if phase == "resolving":
            assert len(rules["history"]) >= 1 and rules["party"][3]["hp"] < 55, label
            assert battle["actors"][0]["animation"] == "GC_Umbreon_Physical" and \
                rules["party"][2]["hp"] == 52, label
        if phase == "bite-attack":
            assert rules["party"][2]["hp"] == 52, label
            assert battle["actors"][0]["animation"] == "GC_Umbreon_Physical" and \
                battle["actors"][2]["animation"] == "ziguzaguma_0_Idle", label
        if phase in ("bite-damage-onset", "bite-damage"):
            assert rules["party"][2]["hp"] < 52, label
            assert rules["party"][2]["hp"] < battle["displayed_hp"][2] < 52, label
            target = battle["actors"][2]
            assert target["animation"] == "ziguzaguma_2_Damage" and target["damage_reaction"], label
            minimum, maximum = (0, .15) if phase == "bite-damage-onset" else (.15, .45)
            assert minimum < target["animation_time"] < maximum, label
        if phase == "bite-damage-start":
            assert rules["action_delay"] == 164 and rules["last_move_hit"] and \
                rules["party"][2]["hp"] < 52 and \
                rules["party"][2]["hp"] < battle["displayed_hp"][2] <= 52 and \
                battle["actors"][2]["animation"] == "ziguzaguma_0_Idle" and \
                not battle["actors"][2]["damage_reaction"], label
        if phase == "opponent-bite":
            assert rules["action_delay"] == 9 and rules["minimum_action_completion_tick"] == 10, label
            assert not rules["last_move_hit"] and rules["history"][-1] == \
                "Zigzagoon USED Headbutt ON Espeon - 18 DAMAGE", (label, "Previous hit attributed to new Bite")
            assert rules["current_action"]["actor"] == 3 and \
                rules["current_action"]["move"] == "Bite" and \
                rules["current_action"]["vfx_cue"] == "bite" and \
                rules["message"].startswith("Poochyena USED Bite"), label
            assert battle["encounter"]["audio_voices"] == 0, label
            assert battle["actors"][0]["animation"] == "GC_Umbreon_Idle" and \
                battle["actors"][1]["animation"] == "GC_Espeon_Idle" and \
                not battle["actors"][1]["damage_reaction"] and \
                battle["displayed_hp"][1] == rules["party"][1]["hp"] == 60, label
        if phase in ("opponent-bite-attack", "opponent-bite-damage"):
            assert rules["effectiveness_message"] == (
                "It's super effective!" if phase.endswith("damage") else ""), label
            assert rules["last_move_effectiveness"] == (2 if phase.endswith("damage") else 1), label
            assert rules["current_action"]["actor"] == 3, label
            attacker, target = battle["actors"][3], battle["actors"][1]
            assert battle["actors"][0]["animation"] == "GC_Umbreon_Idle", label
            if phase == "opponent-bite-attack":
                assert attacker["animation"] == "pm0261_00_00_00400_attack01", label
                assert 0.5 < attacker["animation_time"] < 0.8, label
            else:
                assert target["animation"] == "GC_Espeon_Damage" and target["damage_reaction"], label
                assert rules["party"][3]["moves"][0]["pp"] == 24, label
            shot = battle["move_camera_phases"][-1]
            assert shot["subject"] == (3 if phase.endswith("attack") else 1), label
            assert shot["template_index"] == (2 if phase.endswith("attack") else 8), label
        if phase == "next-turn":
            assert rules["turn"] == 2 and len(rules["history"]) == 4, label
            assert rules["party"][2]["hp"] < 52 and rules["party"][3]["hp"] < 55, label
            assert rules["party"][0]["moves"][0]["pp"] == 24, label
        viewport = state["exploration"]["viewport"] if host == "editor" else [0, 0, *ASPECTS[aspect]]
        assert viewport[2:] == list(ASPECTS[aspect]), label
        data = pixels(root / f"{label}.png", viewport)
        background = None
        if SCREENS[phase] == "resolving":
            paired = json.loads((root / f"{label}-background.json").read_text(encoding="utf-8"))
            assert paired["battle"] == battle, (label, "background battle state differs")
            assert paired["environment"] == state["environment"], (label, "background world state differs")
            paired_viewport = paired["exploration"]["viewport"] if host == "editor" else viewport
            assert paired_viewport == viewport, (label, "background viewport differs")
            background = pixels(root / f"{label}-background.png", paired_viewport)
            backgrounds[(aspect, phase, api, host)] = background
        check_visual_baseline(data, *ASPECTS[aspect], aspect, phase, label, baseline)
        if phase in ("bite-attack", "bite-damage-onset", "opponent-bite-attack", "opponent-bite-damage"):
            width, height = ASPECTS[aspect]
            minimum = bite_effect_pixel_floor(height)
            purple = (bite_attack_visible_pixels(data, width, height)
                      if phase.endswith("bite-attack") else
                      bite_visible_pixels(data, width, height))
            assert purple > minimum, (label, "Bite jaws or impact missing", purple)
            if phase.endswith("bite-attack"):
                lower = bite_attack_visible_pixels(data, width, height, lower=True)
                assert lower > minimum, (label, "Bite lower jaw missing", lower)
        target_index = -1
        if phase in ("target", "target-second"):
            selected = rules["options"][rules["cursor"]]["label"]
            target_index = next(index for index, member in enumerate(rules["party"])
                                if selected.startswith(member["name"] + " "))
        status_slots = FOCUSED_STATUS_SLOTS.get(phase, ALL_STATUS_SLOTS)
        assert battle["status_visible"] == [index in status_slots for index in ALL_STATUS_SLOTS], label
        message_words = (("UMBREON used", "BITE!") if phase in ("resolving", "bite-attack")
                         else () if phase in PLAYER_BITE_IMPACTS
                         else ("It's super effective!",) if phase == "opponent-bite-damage"
                         else ("POOCHYENA used", "BITE!") if phase.startswith("opponent-bite")
                         else ("ESPEON used", "SWIFT!"))
        if SCREENS[phase] == "resolving":
            assert rules["message_lines"] == list(message_words), (label, rules["message_lines"])
        assert len(battle["displayed_hp"]) == len(rules["party"]), label
        metrics = content(data, *ASPECTS[aspect], face_references, font_advances,
                          SCREENS[phase], target_index,
                          [(displayed, member["max_hp"])
                           for displayed, member in zip(battle["displayed_hp"], rules["party"])],
                          rules["party"][rules["actor"]]["name"].upper(),
                          rules["party"][rules["actor"]]["moves"][rules["cursor"]]["type"]
                          if rules["screen"] == "move" else "",
                          (selected["pp"], selected["max_pp"])
                          if rules["screen"] == "move" else None,
                          rules["cursor"], message_words, background=background, visible_slots=status_slots)
        captured[(aspect, phase, api, host)] = data
        states[(aspect, phase, api, host)] = state
        report["captures"].append({"label": label, "screen": rules["screen"],
            "turn": rules["turn"], "viewport_sha256": hashlib.sha256(data).hexdigest(),
            "content": metrics})
    for aspect, phase in product(aspects, phases):
        reference = states[(aspect, phase, reference_api, hosts[0])]["battle"]["rules"]
        for api, host in product(apis, hosts):
            state = states[(aspect, phase, api, host)]["battle"]["rules"]
            assert state == reference, (aspect, phase, api, host, "rules")
        for host in hosts:
            baseline = captured[(aspect, phase, reference_api, host)]
            for api in apis:
                if api == reference_api:
                    continue
                difference = compare(baseline, captured[(aspect, phase, api, host)])
                assert difference["mae_8bit"] <= 1.0 and difference["changed_over_8_ratio"] <= .05, (
                    aspect, phase, host, api, difference)
                report["comparisons"].append({"aspect": aspect, "phase": phase,
                    "host": host, "api": api, **difference})
        if "runtime" in hosts and "editor" in hosts:
            for api in apis:
                left = (aspect, phase, api, "runtime")
                right = (aspect, phase, api, "editor")
                assert math.isclose(states[left]["environment"]["animation_seconds"],
                                    states[right]["environment"]["animation_seconds"],
                                    rel_tol=0, abs_tol=.00002), (aspect, phase, api, "world animation clock")
                for layer, images in (("hud", captured), ("background", backgrounds)):
                    if left not in images:
                        continue
                    difference = compare(images[left], images[right])
                    # The transparent status edge can inherit two one-step background pixels.
                    total_delta = difference["mae_8bit"] * len(images[left])
                    assert total_delta <= 2.01 and difference["changed_over_8_ratio"] == 0, (
                        aspect, phase, api, layer, difference)
                    report["comparisons"].append({"aspect": aspect, "phase": phase,
                        "host": "runtime/editor", "api": api, "layer": layer, **difference})
    if set(aspects) == set(ASPECTS):
        for phase, api, host in product(phases, apis, hosts):
            left = states[("16x9", phase, api, host)]["battle"]["rules"]
            right = states[("21x9", phase, api, host)]["battle"]["rules"]
            assert left == right, (phase, api, host, "aspect rules")
    camera_transition = ("command", "move", "target", "resolving",
                         "bite-attack", "bite-damage-onset", "bite-damage", "next-turn")
    if set(camera_transition) <= set(phases):
        for aspect, api, host in product(aspects, apis, hosts):
            age = [states[(aspect, phase, api, host)]["battle"]["camera_floor_frames"]
                   for phase in camera_transition]
            assert age[0] < age[1] < age[2] <= age[3], (aspect, api, host, age)
            assert age[3] == age[4] == age[5] == age[6] < age[7], (aspect, api, host, age)
    orbit_phases = ("move-orbit-start", "move-orbit-middle",
                    "move-orbit-far", "move-orbit-return")
    if set(orbit_phases) <= set(phases):
        for aspect, api, host in product(aspects, apis, hosts):
            sequence = [states[(aspect, phase, api, host)]["battle"]
                        for phase in orbit_phases]
            age = [state["camera_floor_frames"] for state in sequence]
            assert age == sorted(age) and len(set(age)) == 4, (aspect, api, host, age)
            floor = [state for state in sequence if state["camera_mode"] == "floor"]
            yaw = [state["camera"]["yaw"] for state in floor]
            native_yaw = {13: math.atan2(-.39239, 15.68085),
                          105: math.atan2(-4.12566, 15.09470),
                          395: math.atan2(-13.39278, 8.11270)}
            assert all(abs(value - native_yaw[state["camera_floor_frames"]]) < .002
                       for value, state in zip(yaw, floor)), (aspect, api, host, yaw, age)
            assert yaw == sorted(yaw, reverse=True) and len(set(yaw)) == 3, (
                aspect, api, host, yaw)
            assert all(abs(state["camera"]["distance"] - 19.3334) < .05
                       for state in floor), (aspect, api, host, "orbit zoom changed")
            before = captured[(aspect, orbit_phases[0], api, host)]
            after = captured[(aspect, orbit_phases[2], api, host)]
            assert compare(before, after)["changed_over_8_ratio"] > .08, (
                aspect, api, host, "orbit did not change the image")
    if {"move-idle-wes-start", "move-idle-wes-zoom"} <= set(phases):
        for aspect, api, host in product(aspects, apis, hosts):
            before = states[(aspect, "move-idle-wes-start", api, host)]["battle"]["camera"]
            after = states[(aspect, "move-idle-wes-zoom", api, host)]["battle"]["camera"]
            # Corrected RNG now selects Wes's lateral motion at these same
            # two replay times. Preserve the seed and test its actual program.
            assert after["position"][0] > before["position"][0] + 1.0, (
                aspect, api, host, "Wes lateral eye stopped")
            assert max(abs(a-b) for a,b in zip(before["position"][1:],
                                               after["position"][1:])) < .001, (
                aspect, api, host, "Wes lateral eye changed height/depth")
            assert after["fov"] < before["fov"] - 3, (
                aspect, api, host, "Wes FOV key ramp missing")
            assert max(abs(a - b) for a, b in zip(before["target"],
                                                  after["target"])) > .001, (
                aspect, api, host, "animated camera target stopped")
    if {"move", "move-second"} <= set(phases):
        for aspect, api, host in product(aspects, apis, hosts):
            width, height = ASPECTS[aspect]
            scale = min(1, height / 480, width / 640)
            before = captured[(aspect, "move", api, host)]
            after = captured[(aspect, "move-second", api, host)]
            for region_name, (x, y, w, h), minimum in (
                    ("PP", (502, 368, 80, 22), .10),
                    ("type badge", (502, 393, 79, 28), .30)):
                left = round(x * scale)
                top = round(height - (480 - y) * scale)
                right = round((x + w) * scale)
                bottom = round(height - (480 - y - h) * scale)
                def crop(data: bytes) -> bytes:
                    return b"".join(data[(row * width + left) * 3:
                                         (row * width + right) * 3]
                                    for row in range(top, bottom))
                difference = compare(crop(before), crop(after))
                assert difference["changed_over_8_ratio"] > minimum, (
                    aspect, api, host, "highlighted move did not update " + region_name,
                    difference)
    phase_names = set(phases)
    report_name = ("report.json" if phase_names == set(PHASES) else
                   "report-full-battle-camera.json" if phase_names == set(VISUAL_PHASES)
                   else "report-all-battle-phases.json" if phase_names == set(PHASES).union(EXTRA_PHASES)
                   else "report-" + "-".join(phases) + ".json")
    if len(report_name) > 120:
        digest = hashlib.sha256(report_name.encode("utf-8")).hexdigest()[:12]
        report_name = f"report-battle-phases-{digest}.json"
    (root / report_name).write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(report['captures'])} battle captures, {len(report['comparisons'])} image comparisons")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--status-viewport", choices=("compact", "expanded"))
    parser.add_argument("--phases", nargs="+", choices=(*PHASES, *EXTRA_PHASES),
                        default=list(PHASES))
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=tuple(ASPECTS))
    parser.add_argument("--apis", nargs="+", choices=APIS, default=tuple(APIS))
    hosts = parser.add_mutually_exclusive_group()
    hosts.add_argument("--runtime-only", action="store_true")
    hosts.add_argument("--editor-only", action="store_true")
    args = parser.parse_args()
    all_phases = {**PHASES, **EXTRA_PHASES}
    if args.status_viewport:
        resized_status(args.root, args.status_viewport)
    else:
        main(args.root, {phase: all_phases[phase] for phase in args.phases},
             ("runtime",) if args.runtime_only else ("editor",) if args.editor_only else HOSTS,
             tuple(args.aspects), tuple(args.apis))
