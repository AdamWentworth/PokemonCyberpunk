"""Verify guarded scene edits on a disposable Outskirt station layout."""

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
    station["layout_override"] = str(layout)
    environment["PHLOSION_OUTSKIRT_ENCOUNTER_JSON"] = str(encounter_file)
    catalog = directory / "locations.json"
    write_json(catalog, locations)
    environment.update(PHLOSION_EDITOR_LOCATIONS_JSON=str(catalog), PHLOSION_WORLD_ENVIRONMENT="noon",
                       PHLOSION_WORLD_WEATHER="clear", PHLOSION_BATTLE_AUDIO_OUTPUT="0",
                       PHLOSION_WEATHER_AUDIO_OUTPUT="0")
    bindings = directory / "environment.json"
    write_json(bindings, environment)
    return layout, bindings


async def verify_freezer(request, apply, reject, directory: Path, layout: Path) -> dict:
    """Check a proposed cabinet move through two attachment levels."""
    parent = "actor/stand-display-freezer-2"
    actors = {a["id"]: a for a in read_json(layout)["scene_actors"]}
    direct = {k for k, a in actors.items() if a.get("attached_to") == parent}
    nested = {k for k, a in actors.items() if a.get("attached_to") in direct}
    lights = {k for k in nested if actors[k]["preset"] == "station/rect-light"}
    assert direct and lights and nested - lights

    async def prepare(key, **changes):
        result = await request("prepare_transforms", {"edits": [{"object_id": key, "update": changes}]})
        return result.structured_content

    destination = [10.65, .19, 3.94]
    original = layout.read_bytes()
    plan = await prepare(parent, translation=destination, rotation_degrees=[0, 104, 0])
    assert set(plan["expected_dependents"]) == direct | nested
    assert layout.read_bytes() == original
    write_json(directory / "move-freezer.json", plan)
    before = plan["expected_dependents"] | {parent: plan["edits"][0]["expected"]}

    # Changing a grandchild must also invalidate a plan that only names the cabinet.
    light = min(lights)
    position = before[light]["translation"].copy()
    position[2] += .0625
    tweak = await apply(await prepare(light, translation=position))
    await reject(plan, "dependent objects")
    await apply(tweak["reverse"])

    def check_motion(objects, origin, yaw):
        assert set(objects) == set(before)
        angle = math.radians(yaw)
        c, s = math.cos(angle), math.sin(angle)
        ox, oy, oz = before[parent]["translation"]
        largest = 0.
        for key, old in before.items():
            item = objects[key]
            dx, dy, dz = (a - b for a, b in zip(old["translation"], (ox, oy, oz)))
            expected = [origin[0] + c * dx + s * dz, origin[1] + dy, origin[2] - s * dx + c * dz]
            error = math.dist(expected, item["translation"])
            assert error < 1.e-5, (key, error)
            largest = max(largest, error)
            for a, b, turn in zip(old["rotation_degrees"], item["rotation_degrees"], (0, yaw, 0)):
                assert abs(math.remainder(b - a - turn, 360)) < 1.e-4, key
            assert old["scale"] == item["scale"] and old["suppressed"] == item["suppressed"]
        return largest

    moved = await apply(plan)
    error = check_motion(moved["objects"], destination, 104 - before[parent]["rotation_degrees"][1])
    snapshot = layout.read_bytes()
    (directory / "doorway.json").write_bytes(snapshot)
    write_json(directory / "move-freezer-back.json", moved["reverse"])
    restored = await apply(moved["reverse"])
    residual = check_motion(restored["objects"], before[parent]["translation"], 0)
    for version in (snapshot, layout.read_bytes()):
        saved = {a["id"]: a for a in json.loads(version)["scene_actors"]}
        assert set(saved) == set(actors)
        for key, old in actors.items():
            assert saved[key].get("attached_to") == old.get("attached_to")
            if key not in before:
                assert saved[key] == old, key
    return {"parent": parent, "direct": len(direct), "nested": len(nested), "lights": len(lights),
            "stale_light_rejected": True, "move_error_m": error, "reverse_error_m": residual,
            "reversed_bytes_match": layout.read_bytes() == original}


async def verify_market(client, request, directory: Path, layout: Path) -> dict:
    """Run guarded mesh and parent commands without opening a window or a renderer."""
    parent = "actor/stand-market-island"
    row = [f"actor/stand-market-super-potion-{i}" for i in range(1, 8)]
    initial = read_json(layout)
    actors = {a["id"]: a for a in initial["scene_actors"]}
    children = {key for key, item in actors.items() if item.get("attached_to") == parent}
    assert children.issuperset(row)
    lines = layout.read_bytes().splitlines()
    assert len(lines) > len(actors)
    shift = 0.0625

    async def inspect(ids):
        result = await request("inspect_scene", {"object_ids": ids, "measure_meshes": True})
        return {item["id"]: item for item in result.structured_content["layout_objects"]}

    async def apply(plan):
        return (await request("apply_transforms", {"plan": plan})).structured_content

    async def reject(plan, diagnostic):
        before = layout.read_bytes()
        result = await client.call_tool("apply_transforms", {"plan": plan})
        assert result.is_error and any(diagnostic in getattr(item, "text", "") for item in result.content), result.content
        assert layout.read_bytes() == before

    async def fields(actor):
        details = (await request("inspect_actor_details", {"object_id": actor})).structured_content
        return {item["id"] for item in details["fields"]}

    box = {"collision-half-width", "collision-half-height", "collision-half-depth"}
    assert box <= await fields(parent)
    wall = await fields("actor/stand-finished-walls")
    assert "collision" in wall and box.isdisjoint(wall)
    resident = await fields("actor/stand-bartender")
    assert {"facing", "idle-offset"} <= resident and "idle-offset" not in wall
    original = await inspect([parent, *row])
    assert original[parent]["name"] == actors[parent]["name"]
    destination = list(original[parent]["translation"])
    destination[0] += shift
    move = (await request("prepare_transforms", {"edits": [
        {"object_id": parent, "update": {"translation": destination}}
    ]})).structured_content
    assert set(move["expected_dependents"]) == children
    anchor = original[row[0]]
    conflict = {"edits": [
        {"object_id": parent, "update": {"translation": destination}},
        {"object_id": row[0], "update": {"translation": anchor["translation"]}}
    ]}
    blocked = await client.call_tool("prepare_transforms", conflict)
    assert blocked.is_error and any("differently than requested" in getattr(item, "text", "")
                                    for item in blocked.content), blocked.content
    write_json(directory / "move-island.json", move)
    gap = 0.035
    spacing = (await request("prepare_arrangement", {
        "object_ids": row, "axis": "z", "mode": "fixed_gap", "gap": gap
    })).structured_content
    assert not spacing["expected_dependents"]
    write_json(directory / "space-row.json", spacing)
    assert read_json(layout) == initial
    arranged = await apply(spacing)
    assert set(arranged["objects"]) == set(row)
    measured = await inspect(row)
    boxes = [measured[key]["mesh_bounds"] for key in row]
    gaps = [right["minimum"][2] - left["maximum"][2] for left, right in zip(boxes, boxes[1:])]
    assert all(math.isclose(value, gap, abs_tol=0.00001) for value in gaps), gaps
    assert boxes[0] == original[row[0]]["mesh_bounds"]
    await reject(move, "dependent objects")
    await apply(arranged["reverse"])
    restored = await inspect(row)
    assert all(restored[key]["translation"] == original[key]["translation"] for key in row)

    moved = await apply(move)
    assert set(moved["objects"]) == {parent, *children}
    assert set(moved["reverse"]["expected_dependents"]) == children
    for key, before in move["expected_dependents"].items():
        after = moved["objects"][key]
        assert math.isclose(after["translation"][0] - before["translation"][0], shift, abs_tol=1.e-5)
        assert after["translation"][1:] == before["translation"][1:]
    write_json(directory / "move-back.json", moved["reverse"])
    back = await apply(moved["reverse"])
    assert all(back["objects"][key] == state for key, state in move["expected_dependents"].items())
    assert back["objects"][parent]["translation"] == original[parent]["translation"]
    current = layout.read_bytes().splitlines()
    assert len(current) == len(lines)
    changes = [json.loads(before.rstrip(b","))["id"] for before, after in zip(lines, current) if before != after]
    assert set(changes) <= {parent, *children}
    freezer = await verify_freezer(request, apply, reject, directory, layout)
    return {"parent": parent, "attached": len(children), "translation_x": shift, "row": row, "freezer": freezer,
            "other_rows_preserved": True, "stationary_anchor_checked": True, "collision_fields_checked": True,
            "resident_timing_checked": True,
            "gaps": gaps, "stale_dependent_rejected": True, "reverse_restored_transforms": True}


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
    for path in (tool, server) if args.plans_only else (tool, qt_editor, server):
        if not path.is_file():
            raise ValueError(f"Missing scene bridge input {path}")
    environment_names = ("PATH", "DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "QT_QPA_PLATFORM",
                         "SDL_VIDEODRIVER", "LD_LIBRARY_PATH", "VK_DRIVER_FILES", "VK_ICD_FILENAMES", "LP_NUM_THREADS")
    host_environment = {name: os.environ[name] for name in environment_names if name in os.environ}
    command = ["-B", str(server), "--tool", str(tool),
               "--project", str(PROJECT / "phlosion.project.json"), "--scene", "fixture/scene",
               "--environment-file", str(bindings), "--allow-write", "--timeout", str(args.timeout)]
    if not args.plans_only:
        command.extend(["--qt-editor", str(qt_editor)])
    parameters = StdioServerParameters(command=sys.executable, args=command, env=host_environment)

    try:
        async with Client(parameters, read_timeout_seconds=args.timeout + 5) as client:
            async def request(name, arguments=None):
                result = await client.call_tool(name, arguments)
                assert not result.is_error, result.content
                return result

            if args.plans_only:
                report = await verify_market(client, request, directory, layout)
                report["source_sha256"] = hashlib.sha256(original).hexdigest()
                write_json(directory / "report.json", report)
                cabinet = report["freezer"]
                print(f"Verified gaps, {report['attached']} island items and "
                      f"{cabinet['direct'] + cabinet['nested']} freezer attachments. See {directory}")
                return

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
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--renderer", choices=("d3d12", "vulkan"), help="Compare the Qt boundary arrangement captures.")
    mode.add_argument("--plans-only", action="store_true", help="Check shelf and freezer plans with the terminal tool only.")
    parser.add_argument("--timeout", type=float, default=120)
    options = parser.parse_args()
    if not 0 < options.timeout <= 900:
        parser.error("--timeout must be greater than zero and at most 900 seconds.")
    asyncio.run(verify(options))
