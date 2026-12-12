"""Check the temporary Outskirt overworld-to-battle replay on native APIs."""
from project_renderers import APIS, REFERENCE_API

import argparse
import hashlib
import json
import math
from itertools import product
from pathlib import Path
import subprocess


DISPLAY = {"vulkan": "Vulkan", "d3d12": "D3D12", "opengl": "OpenGL"}
ASPECTS = {"16x9": (832, 468), "21x9": (840, 360)}
PHASES = {"too-far": 8, "near": 44, "battle": 50, "impact": 140, "returned": 201}
HOSTS = ("runtime", "editor")
OVERWORLD_IMPORTS = ("7b9777ac4dd0e70a", "2f6285bc5f71ef64", "6b7b126bb7dcb9cc")
BATTLE_IMPORTS = (
    "c7f44d800edc4776",
    "phlo:9adcc206a11a00361425fce2cb660350a603d3b101be2205716599732cacd263",
    "phlo:7116275480aaa6c196a0f32924fc9eb160cd3d2ccff52d35ea9698415aeb8231",
    "57d5931c3757a8ea",
    "phlo:15ce6f25bda29dbaa13b5e15ebd3f7a8a1976771a4f1a5e372c01976da80fcd6",
    "f87f8789bfd22e84", "6b7b126bb7dcb9cc")


def pixels(path: Path, crop: list[int]) -> bytes:
    x, y, width, height = crop
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", str(path), "-vf",
         f"crop={width}:{height}:{x}:{y}", "-frames:v", "1",
         "-pix_fmt", "rgb24", "-f", "rawvideo", "-"],
        capture_output=True, check=True)
    assert len(result.stdout) == width * height * 3, path
    return result.stdout


def compare(a: bytes, b: bytes) -> dict:
    assert len(a) == len(b)
    differences = [abs(x - y) for x, y in zip(a, b)]
    return {"mae_8bit": sum(differences) / len(differences),
            "changed_over_8_ratio": sum(d > 8 for d in differences) / len(differences)}


def projected_point(width: int, height: int, camera: dict, center: list[float]) -> tuple[int, int]:
    relative = [a - b for a, b in zip(center, camera["position"])]
    dot = lambda first, second: sum(a * b for a, b in zip(first, second))
    depth = dot(relative, camera["forward"])
    assert depth > 0
    tangent = math.tan(math.radians(camera["fov"] / 2))
    x = round(width / 2 + dot(relative, camera["right"]) /
              (depth * tangent * camera["aspect"]) * width / 2)
    y = round(height / 2 - dot(relative, camera["up"]) /
              (depth * tangent) * height / 2)
    return x, y


def cast_pixels(data: bytes, width: int, height: int, camera: dict, actor: dict) -> int:
    center = actor["position"][:]
    center[1] += actor["focus_height"]
    x, y = projected_point(width, height, camera, center)
    assert 24 <= x < width - 24 and 28 <= y < height - 28, actor["display_name"]
    checks = {
        "Umbreon": lambda r, g, b: max(r, g, b) < 110,
        "Espeon": lambda r, g, b: r > g + 12 and b > g + 10 and r > 110,
        "Zigzagoon": lambda r, g, b: max(r, g, b) < 110,
        "Poochyena": lambda r, g, b: max(r, g, b) < 110,
        "Wes": lambda r, g, b: b > r * 1.4 and b > g * 1.12 and b > 50,
        "Rider Willie": lambda r, g, b: r > 50 and r > g * 1.1 and g > b * 1.15 and b < 130,
    }
    minimum = {"Umbreon": 100, "Espeon": 100, "Zigzagoon": 50,
               "Poochyena": 20, "Wes": 100, "Rider Willie": 30}
    name = actor["display_name"]
    count = 0
    for row in range(y - 28, y + 29):
        for column in range(x - 24, x + 25):
            i = (row * width + column) * 3
            count += checks[name](*data[i:i + 3])
    assert count > minimum[name], (name, x, y, count)
    return count


def impact_glow(data: bytes, width: int, height: int, battle: dict) -> int:
    center = battle["actors"][3]["position"][:]
    center[1] += .9
    x, y = projected_point(width, height, battle["camera"], center)
    assert 8 <= x < width - 8 and 8 <= y < height - 8
    warm = 0
    for row in range(y - 7, y + 8):
        for column in range(x - 7, x + 8):
            i = (row * width + column) * 3
            r, g, b = data[i:i + 3]
            warm += r > 150 and r > b + 25 and g > b + 15
    assert warm > 20, warm
    return warm


def content(data: bytes, width: int, height: int, phase: str) -> dict:
    result = {"wes_blue": 0, "train_rust": 0, "willie_warm": 0,
              "ally_health": 0, "opponent_health": 0}
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 3
            r, g, b = data[i:i + 3]
            if phase in ("too-far", "near", "returned"):
                if width * .35 < x < width * .65 and height * .3 < y < height * .82:
                    if b > r * 1.4 and b > g * 1.12 and b > 50:
                        result["wes_blue"] += 1
                if width * .5 < x < width * .95 and y < height * .45:
                    if r > g * 1.2 and g > b * 1.15 and r > 90:
                        result["train_rust"] += 1
                if width * .12 < x < width * .46 and height * .3 < y < height * .82:
                    if r > 65 and r > b * 1.3 and .28 * r < g < .9 * r:
                        result["willie_warm"] += 1
            else:
                if width * .07 < x < width * .38 and height * .28 < y < height * .75:
                    if b > r * 1.4 and b > g * 1.12 and b > 50:
                        result["wes_blue"] += 1
                if width * .30 < x < width * .98 and y < height * .45:
                    if r > g * 1.2 and g > b * 1.15 and r > 90:
                        result["train_rust"] += 1
                if 35 < x < 190 and height - 48 < y < height - 20:
                    if r < 90 and g > 150 and b < 110:
                        result["ally_health"] += 1
                if width - 190 < x < width - 35 and 72 < y < 100:
                    if r > 165 and 80 < g < 180 and b < 110:
                        result["opponent_health"] += 1
    assert result["wes_blue"] > 50 and result["train_rust"] > 1000, (phase, result)
    if phase in ("too-far", "near", "returned"):
        assert result["willie_warm"] > 100, (phase, result)
    else:
        assert result["ally_health"] > 400 and result["opponent_health"] > 400, (phase, result)
    return result


def main(root: Path, aligned_replay: bool = False):
    report = {"schema": "pokemon-cyberpunk-outskirt-encounter-native-v1",
              "captures": [], "comparisons": [], "aspect_state_pairs": []}
    captured = {}
    states = {}
    host_mismatches = []
    for aspect, phase, api, host in product(ASPECTS, PHASES, APIS, HOSTS):
        label = f"{aspect}-{phase}-{api}-{host}"
        handshake = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
        png = root / f"{label}.png"
        log_bytes = (root / f"{label}.log").read_bytes()
        log = log_bytes.decode("utf-16" if log_bytes.startswith(b"\xff\xfe") else "utf-8", errors="replace")
        assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
        assert f"[Screenshot][{DISPLAY[api]}] WROTE {png.as_posix()}" in log, label
        assert handshake["schema"] == "phlosion-outskirt-encounter-v1", label
        assert handshake["host"] == host and handshake["api"] == api, label
        offset = 2 if aligned_replay else int(host == "editor")
        assert handshake["render_frame"] == PHASES[phase] + offset, label
        if aligned_replay:
            assert handshake["exploration"]["tick"] == {"too-far": 8, "near": 44, "battle": 45,
                                                        "impact": 45, "returned": 50}[phase], label
        assert (handshake["width"], handshake["height"]) == ASPECTS[aspect], label
        assert handshake["exploration"]["case"] == "outskirt-encounter", label
        assert handshake["exploration"]["ground"] == 0, label
        if phase in ("too-far", "near", "returned"):
            assert handshake["mode"] == "overworld" and len(handshake["imports"]) == 3, label
            assert tuple(asset["identity"] for asset in handshake["imports"]) == OVERWORLD_IMPORTS, label
            assert handshake["exploration"]["can_interact"] == (phase != "too-far"), label
            if phase == "too-far":
                assert handshake["encounter_count"] == 0, label
                assert handshake["exploration"]["player"][0] > -2.1, label
            elif phase == "near":
                assert handshake["encounter_count"] == 0, label
                assert handshake["exploration"]["player"][0] < -3.0, label
            else:
                assert handshake["encounter_count"] == 1 and handshake["last_outcome"] == "completed", label
        else:
            battle = handshake["battle"]
            assert handshake["mode"] == "battle" and handshake["encounter_count"] == 1, label
            assert len(handshake["imports"]) == 7 and len(battle["actors"]) == 6, label
            assert tuple(asset["identity"] for asset in handshake["imports"]) == BATTLE_IMPORTS, label
            assert [actor["display_name"] for actor in battle["actors"]] == [
                "Umbreon", "Espeon", "Zigzagoon", "Poochyena", "Wes", "Rider Willie"], label
            assert battle["encounter"]["vfx_adapter"] and battle["encounter"]["hud_visible"], label
            assert battle["encounter"]["effect_visible"] == (phase == "impact"), label
            assert battle["encounter"]["vfx_active"] == (phase == "impact"), label
        viewport = handshake["exploration"]["viewport"] if host == "editor" else [0, 0, *ASPECTS[aspect]]
        assert viewport[2:] == list(ASPECTS[aspect]), label
        data = pixels(png, viewport)
        metrics = content(data, *ASPECTS[aspect], phase)
        if phase == "battle":
            metrics["cast"] = {actor["display_name"]: cast_pixels(data, *ASPECTS[aspect],
                handshake["battle"]["camera"], actor) for actor in handshake["battle"]["actors"]}
        if phase == "impact":
            metrics["impact_glow"] = impact_glow(data, *ASPECTS[aspect], handshake["battle"])
        captured[(aspect, phase, api, host)] = data
        states[(aspect, phase, api, host)] = handshake
        report["captures"].append({"label": label, "mode": handshake["mode"],
            "encounter_count": handshake["encounter_count"], "simulation_tick": handshake["exploration"]["tick"],
            "viewport_sha256": hashlib.sha256(data).hexdigest(), "content": metrics})
    for aspect, phase in product(ASPECTS, PHASES):
        reference = states[(aspect, phase, REFERENCE_API, "runtime")]
        for api, host in product(APIS, HOSTS):
            state = states[(aspect, phase, api, host)]
            for key in ("mode", "encounter_count", "last_outcome"):
                assert state[key] == reference[key], (aspect, phase, api, host, key)
            for key in ("tick", "player", "velocity", "ground", "support", "npc",
                        "sensor", "can_interact", "enter", "stay", "exit", "resets", "camera"):
                assert state["exploration"][key] == reference["exploration"][key], (aspect, phase, api, host, key)
            if phase in ("battle", "impact"):
                assert state["battle"]["encounter"] == reference["battle"]["encounter"], (aspect, phase, api, host)
                assert state["battle"]["actors"] == reference["battle"]["actors"], (aspect, phase, api, host)
        for host in HOSTS:
            baseline = captured[(aspect, phase, REFERENCE_API, host)]
            for api in APIS[1:]:
                comparison = compare(baseline, captured[(aspect, phase, api, host)])
                assert comparison["mae_8bit"] <= 1.0 and comparison["changed_over_8_ratio"] <= .05, (aspect, phase, host, api, comparison)
                report["comparisons"].append({"aspect": aspect, "phase": phase, "host": host,
                    "reference": REFERENCE_API, "api": api, **comparison})
        for api in APIS:
            runtime = captured[(aspect, phase, api, "runtime")]
            editor = captured[(aspect, phase, api, "editor")]
            comparison = compare(runtime, editor)
            if runtime != editor:
                deltas = [abs(a - b) for a, b in zip(runtime, editor, strict=True)]
                changed = len(deltas) - deltas.count(0)
                pixels_changed = sum(any(deltas[i:i+3]) for i in range(0, len(deltas), 3))
                peak = max(deltas)
                host_mismatches.append(
                    f"{aspect}-{phase}-{api} changed_rgb_channels={changed} "
                    f"changed_pixels={pixels_changed} peak_delta={peak}/255")
            report["comparisons"].append({"aspect": aspect, "phase": phase,
                "host": "runtime/editor", "api": api, **comparison})
    for phase, api, host in product(PHASES, APIS, HOSTS):
        left = states[("16x9", phase, api, host)]
        right = states[("21x9", phase, api, host)]
        for key in ("mode", "encounter_count", "last_outcome"):
            assert left[key] == right[key], (phase, api, host, key)
        for key in ("tick", "player", "npc", "can_interact"):
            assert left["exploration"][key] == right["exploration"][key], (phase, api, host, key)
        report["aspect_state_pairs"].append({"phase": phase, "api": api, "host": host})
    for aspect, api, host in product(ASPECTS, APIS, HOSTS):
        near = states[(aspect, "near", api, host)]["exploration"]
        returned = states[(aspect, "returned", api, host)]["exploration"]
        assert near["npc"] == returned["npc"], (aspect, api, host)
        assert abs(near["player"][0] - returned["player"][0]) < .01, (aspect, api, host)
        assert abs(near["player"][2] - returned["player"][2]) < .01, (aspect, api, host)
    if host_mismatches:
        raise AssertionError("Runtime and editor must match exactly.\n" + "\n".join(host_mismatches))
    destination = root / "native_capture_report.json"
    destination.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {len(report['captures'])} captures, {len(report['comparisons'])} parity comparisons, "
          f"{len(report['aspect_state_pairs'])} aspect-state pairs: {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--aligned-replay", action="store_true", help="Check matched Qt and standalone startup frames")
    args = parser.parse_args()
    main(args.root, args.aligned_replay)
