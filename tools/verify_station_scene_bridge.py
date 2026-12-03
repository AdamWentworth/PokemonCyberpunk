"""Verify a guarded Qt scene arrangement on a disposable Outskirt station layout."""

import argparse
import asyncio
import base64
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import sys

from mcp import Client, StdioServerParameters


PROJECT = Path(__file__).resolve().parents[1]
BOUNDARY = ("south-east", "south-west")


def read_json(path: Path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_json(path: Path, value) -> None:
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def compare_captures(editor: Path, reference: Path, candidate: Path) -> dict:
    result = subprocess.run([str(editor), f"--compare-viewport-images={reference}", str(candidate)],
                            capture_output=True, text=True, timeout=15)
    if result.returncode:
        raise RuntimeError(f"Could not compare {reference.name} and {candidate.name}. {result.stderr.strip()}")
    report = json.loads(result.stdout)
    assert (report["schema"], report["width"], report["height"]) == (
        "phlosion-viewport-image-comparison-v1", 640, 360), report
    return report


def prepare_copy(source: Path, original: bytes, directory: Path) -> tuple[Path, Path]:
    environment = read_json(source)
    locations = read_json(Path(environment["PHLOSION_EDITOR_LOCATIONS_JSON"]))
    station = locations["locations"]["fixture/scene"]
    encounter = read_json(Path(station["encounter"]))
    layout = directory / "station-layout.json"
    layout.write_bytes(original)
    encounter["layout"] = layout.name
    encounter_file = directory / "encounter.json"
    write_json(encounter_file, encounter)
    station["encounter"] = str(encounter_file)
    catalog = directory / "locations.json"
    write_json(catalog, locations)
    environment.update(PHLOSION_EDITOR_LOCATIONS_JSON=str(catalog), PHLOSION_WORLD_ENVIRONMENT="noon",
                       PHLOSION_WORLD_WEATHER="clear", PHLOSION_BATTLE_AUDIO_OUTPUT="0",
                       PHLOSION_WEATHER_AUDIO_OUTPUT="0")
    bindings = directory / "environment.json"
    write_json(bindings, environment)
    return layout, bindings


async def verify(args) -> None:
    original_path = PROJECT / "config/scenes/outskirt_station_layout.json"
    original = original_path.read_bytes()
    directory = args.output.resolve()
    directory.mkdir(parents=True)
    layout, bindings = prepare_copy(args.environment.resolve(strict=True), original, directory)
    suffix = ".exe" if sys.platform == "win32" else ""
    tool = args.engine_binaries.resolve() / f"PhlosionSceneEdit{suffix}"
    qt_editor = args.engine_binaries.resolve() / f"qt-editor/PhlosionQtEditor{suffix}"
    server = args.engine_source.resolve() / "tools/scene_mcp/server.py"
    for path in (tool, qt_editor, server):
        if not path.is_file():
            raise ValueError(f"Missing scene bridge input {path}")
    environment_names = ("PATH", "DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "QT_QPA_PLATFORM",
                         "SDL_VIDEODRIVER", "LD_LIBRARY_PATH", "VK_DRIVER_FILES", "VK_ICD_FILENAMES", "LP_NUM_THREADS")
    host_environment = {name: os.environ[name] for name in environment_names if name in os.environ}
    command = ["-B", str(server), "--tool", str(tool), "--qt-editor", str(qt_editor),
               "--project", str(PROJECT / "phlosion.project.json"), "--scene", "fixture/scene",
               "--environment-file", str(bindings), "--allow-write", "--timeout", str(args.timeout)]
    parameters = StdioServerParameters(command=sys.executable, args=command, env=host_environment)

    try:
        async with Client(parameters, read_timeout_seconds=args.timeout + 5) as client:
            async def request(name, arguments=None):
                result = await client.call_tool(name, arguments)
                assert not result.is_error, result.content
                return result

            async def capture(name, file, arguments=None):
                response = await request(name, {"renderer": args.renderer, **(arguments or {})})
                metadata, image = response.content
                report = json.loads(metadata.text)
                assert (report["renderer"], report["scene_id"], report["width"], report["height"]) == (
                    args.renderer, "fixture/scene", 640, 360)
                png = base64.b64decode(image.data, validate=True)
                path = directory / f"{file}.png"
                path.write_bytes(png)
                return report, path

            inspection = (await request("inspect_scene", {"object_ids": list(BOUNDARY)})).structured_content
            objects = {entry["id"]: entry for entry in inspection["layout_objects"]}
            positions = [objects[point]["translation"][2] for point in BOUNDARY]
            target = (min(positions) + max(positions)) / 2
            assert all(not math.isclose(target, position, abs_tol=0.0001) for position in positions)
            plan = (await request("prepare_arrangement", {
                "object_ids": list(BOUNDARY), "axis": "z", "mode": "midpoint"
            })).structured_content
            write_json(directory / "plan.json", plan)
            _, baseline = await capture("capture_viewport", "baseline")
            observed, preview = await capture("preview_transforms", "preview", {"plan": plan})
            assert all(math.isclose(observed["objects"][point]["translation"][2], target, abs_tol=0.0001)
                       for point in BOUNDARY)
            draft = compare_captures(qt_editor, baseline, preview)
            assert draft["changed_pixels"] > 0 and layout.read_bytes() == original

            applied = (await request("apply_transforms", {"plan": plan})).structured_content
            assert all(math.isclose(applied["objects"][point]["translation"][2], target, abs_tol=0.0001)
                       for point in BOUNDARY)
            saved_bytes = layout.read_bytes()
            assert saved_bytes != original
            stale = await client.call_tool("apply_transforms", {"plan": plan})
            assert stale.is_error and layout.read_bytes() == saved_bytes
            _, saved = await capture("capture_viewport", "saved")
            saved_comparison = compare_captures(qt_editor, preview, saved)
            assert saved_comparison["identical"], saved_comparison

            reverse = applied["reverse"]
            write_json(directory / "reverse.json", reverse)
            restored = (await request("apply_transforms", {"plan": reverse})).structured_content
            for point, position in zip(BOUNDARY, positions):
                assert math.isclose(restored["objects"][point]["translation"][2], position, abs_tol=0.0001)
            _, reopened = await capture("capture_viewport", "restored")
            restored_comparison = compare_captures(qt_editor, baseline, reopened)
            assert restored_comparison["identical"], restored_comparison
            write_json(directory / "report.json", {
                "renderer": args.renderer, "scene": "fixture/scene", "objects": BOUNDARY,
                "before_z": dict(zip(BOUNDARY, positions)), "arranged_z": target, "stale_plan_rejected": True,
                "preview_matches_saved": True, "reverse_matches_baseline": True,
                "capture_comparisons": {"draft": draft, "saved": saved_comparison, "restored": restored_comparison},
                "source_sha256": hashlib.sha256(original).hexdigest(),
            })
    finally:
        if original_path.read_bytes() != original:
            raise RuntimeError("The original station layout changed during verification.")
    print(f"Verified the station arrangement in Qt on {args.renderer}. See {directory}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine-source", type=Path, required=True)
    parser.add_argument("--engine-binaries", type=Path, required=True,
                        help="Directory containing PhlosionSceneEdit and qt-editor")
    parser.add_argument("--environment", type=Path, required=True, help="Prepared Cyberpunk environment JSON")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--renderer", choices=("d3d12", "vulkan"), required=True)
    parser.add_argument("--timeout", type=float, default=120)
    options = parser.parse_args()
    if not 0 < options.timeout <= 900:
        parser.error("--timeout must be greater than zero and at most 900 seconds.")
    asyncio.run(verify(options))
