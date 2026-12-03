"""Compact visual regression signatures for the Outskirt battle captures.

The baseline stores only color statistics and difference hashes, never retail
textures or screenshots. Detailed source-asset and text checks live in
verify_outskirt_battle_rules.py.
"""
from project_renderers import APIS

import argparse
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageStat

from verify_outskirt_encounter import ASPECTS, pixels


BASELINE = Path(__file__).resolve().parent.parent / "tests/battle_hud_visual_baseline.json"
PHASES = ("command", "command-idle", "move", "move-second", "target", "target-second",
          "resolving", "bite-attack", "bite-damage-onset", "bite-damage", "next-turn",
          "move-orbit-start", "move-orbit-middle", "move-orbit-far",
          "move-orbit-return", "move-idle-dolly", "move-idle-wes-start",
          "move-idle-wes-zoom",
          "move-idle-orbit", "move-idle-return")


def visual_signature(data: bytes, width: int, height: int) -> dict:
    """Summarize fixed screen regions without retaining recoverable image data."""
    image = Image.frombytes("RGB", (width, height), data)
    scale = min(1, height / 480, width / 640)
    regions = {"frame": (0, 0, width, height),
               "field": (0, round(180 * scale), width,
                         round(height - 160 * scale)),
               "lower": (0, round(height - 170 * scale), width,
                         round(height - 12 * scale))}
    field_top, field_bottom = regions["field"][1], regions["field"][3]
    for index in range(3):
        regions[f"field_{index}"] = (round(index * width / 3), field_top,
                                     round((index + 1) * width / 3), field_bottom)
    for index, (source_x, source_y) in enumerate(
            ((37, 48), (13, 114), (378, 48), (402, 114))):
        x = source_x * scale if index < 2 else width - (640 - source_x) * scale
        regions[f"status_{index}"] = (round(x), round(source_y * scale),
                                      round(x + 225 * scale),
                                      round((source_y + 65) * scale))
    result = {}
    for name, bounds in regions.items():
        crop = image.crop(bounds)
        gray = crop.convert("L").resize((9, 8), Image.Resampling.BILINEAR)
        bits = "".join("1" if gray.getpixel((x, y)) > gray.getpixel((x + 1, y)) + 2
                       else "0" for y in range(8) for x in range(8))
        result[name] = {
            "dhash": f"{int(bits, 2):016x}",
            "mean_rgb": [round(value, 2) for value in ImageStat.Stat(crop).mean],
        }
    return result


def compare_signature(actual: dict, expected: dict, label: str) -> None:
    assert actual.keys() == expected.keys(), (label, "visual regions changed")
    for name, signature in actual.items():
        reference = expected[name]
        hash_distance = (int(signature["dhash"], 16) ^
                         int(reference["dhash"], 16)).bit_count()
        color_difference = max(abs(a - b) for a, b in
                               zip(signature["mean_rgb"], reference["mean_rgb"]))
        # Keep the established four-bit and one-level guards.
        assert hash_distance <= 4 and color_difference <= 1.0, (
            label, name, "visual baseline changed", hash_distance,
            round(color_difference, 2))


def check_visual_baseline(data: bytes, width: int, height: int,
                          aspect: str, phase: str, label: str,
                          baseline: dict) -> None:
    reference = baseline["captures"].get(f"{aspect}-{phase}")
    if reference is not None:
        compare_signature(visual_signature(data, width, height),
                          reference["signature"], label)


def native_reference(signatures: list[dict]) -> dict:
    """Center the reference on enrolled renderers, with the preferred API first."""
    assert signatures and all(value.keys() == signatures[0].keys()
                              for value in signatures)
    result = {}
    for region in signatures[0]:
        hashes = [int(value[region]["dhash"], 16) for value in signatures]
        colors = [value[region]["mean_rgb"] for value in signatures]
        majority = 0
        for position in range(64):
            bit = 1 << position
            votes = sum(bool(value & bit) for value in hashes)
            if votes * 2 > len(hashes) or (votes * 2 == len(hashes) and hashes[0] & bit):
                majority |= bit
        result[region] = {
            "dhash": f"{majority:016x}",
            "mean_rgb": [round((min(channel) + max(channel)) / 2, 2)
                         for channel in zip(*colors)],
        }
    return result


def record(root: Path, phases=PHASES) -> None:
    captures = (json.loads(BASELINE.read_text(encoding="utf-8"))["captures"]
                if tuple(phases) != PHASES else {})
    for aspect in ASPECTS:
        width, height = ASPECTS[aspect]
        for phase in phases:
            labels = [f"{aspect}-{phase}-{api}-runtime"
                      for api in APIS]
            data = []
            for label in labels:
                path = root / f"{label}.png"
                if not path.is_file():
                    raise FileNotFoundError(path)
                data.append(pixels(path, [0, 0, width, height]))
            captures[f"{aspect}-{phase}"] = {
                "source": labels[0],
                "reference_sources": labels,
                "viewport_sha256": hashlib.sha256(data[0]).hexdigest(),
                "signature": native_reference([visual_signature(value, width, height)
                                               for value in data]),
            }
    BASELINE.write_text(json.dumps({
        "schema": "pokemon-cyberpunk-battle-hud-visual-baseline-v1",
        "captures": captures,
    }, indent=2) + "\n", encoding="utf-8")
    print(f"Recorded {len(phases) * len(ASPECTS)} battle HUD visual baselines: {BASELINE}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Capture directory")
    parser.add_argument("--record", action="store_true",
                        help="Record reviewed numerical baselines from captures")
    parser.add_argument("--phases", nargs="+", choices=PHASES,
                        help="Update only these reviewed phases with --record")
    args = parser.parse_args()
    if args.record:
        record(args.root, tuple(args.phases) if args.phases else PHASES)
    else:
        baseline = json.loads(BASELINE.read_text(encoding="utf-8"))
        for aspect in ASPECTS:
            width, height = ASPECTS[aspect]
            for phase in PHASES:
                for api in APIS:
                    for host in ("runtime", "editor"):
                        label = f"{aspect}-{phase}-{api}-{host}"
                        path = args.root / f"{label}.png"
                        state = json.loads((args.root / f"{label}.json").read_text(
                            encoding="utf-8"))
                        viewport = (state["exploration"]["viewport"] if host == "editor"
                                    else [0, 0, width, height])
                        check_visual_baseline(pixels(path, viewport), width, height,
                                              aspect, phase, label, baseline)
        print("PASS battle HUD visual baseline")
