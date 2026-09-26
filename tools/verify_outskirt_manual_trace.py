"""Summarize physical M2 editor checks without treating a user report as telemetry."""

import json
import sys
from pathlib import Path


def first(rows, predicate, start=0):
    return next((i for i in range(start, len(rows)) if predicate(rows[i])), None)


def physical_devices(row):
    return [device for device in row["input"]["devices"]
            if device["name"] != "Phlosion owned replay controller"]


def moved(rows):
    return bool(rows) and (
        max(row["player"][0] for row in rows) - min(row["player"][0] for row in rows) > .15 or
        max(row["player"][2] for row in rows) - min(row["player"][2] for row in rows) > .15)


def analyze(trace: Path):
    rows = [json.loads(line) for line in trace.read_text(encoding="utf-8").splitlines()]
    if not rows or any(row["case"] != "outskirt-encounter" or row["input"]["synthetic"]
                       for row in rows):
        raise ValueError("Expected a physical Outskirt editor trace")
    selected = lambda row: any(device["selected"] for device in physical_devices(row))
    connected = lambda row: bool(physical_devices(row))
    selected_at = first(rows, selected)
    detached_at = first(rows, lambda row: not connected(row),
                        selected_at + 1) if selected_at is not None else None
    reconnected_at = first(rows, connected, detached_at + 1) if detached_at is not None else None
    reselected_at = first(rows, selected, reconnected_at) if reconnected_at is not None else None
    playing_at = first(rows, lambda row: row["input"]["playing"] and
                       not row["input"]["paused"])
    paused_at = first(rows, lambda row: row["input"]["paused"],
                      playing_at + 1) if playing_at is not None else None
    unpaused_at = first(rows, lambda row: row["input"]["playing"] and
                        not row["input"]["paused"], paused_at + 1) if paused_at is not None else None
    stopped_at = first(rows, lambda row: not row["input"]["playing"] and
                       not row["input"]["paused"],
                       playing_at + 1) if playing_at is not None else None
    replayed_at = first(rows, lambda row: row["input"]["playing"] and
                        not row["input"]["paused"],
                       stopped_at + 1) if stopped_at is not None else None
    focused_at = first(rows, lambda row: row["input"]["focus"])
    focus_lost_at = first(rows, lambda row: not row["input"]["focus"],
                          focused_at + 1) if focused_at is not None else None
    focus_back_at = first(rows, lambda row: row["input"]["focus"],
                          focus_lost_at + 1) if focus_lost_at is not None else None
    active_at = first(rows, lambda row: row["input"]["active"])
    scene_at = first(rows, lambda row: not row["input"]["active"],
                     active_at + 1) if active_at is not None else None
    game_at = first(rows, lambda row: row["input"]["active"],
                    scene_at + 1) if scene_at is not None else None
    at_spawn = lambda row: (abs(row["player"][0] + 2) < .02 and
                            abs(row["player"][1] - .9) < .02 and
                            abs(row["player"][2] - 3) < .02 and
                            abs(row["camera"]["yaw"]) < .02)
    reset_at = first(rows, lambda row: row["kind"] == "reset" and
                     row["resets"] > 0 and at_spawn(row))
    restored_at = first(rows, lambda row: row["kind"] == "tick" and at_spawn(row),
                        replayed_at + 1) if replayed_at is not None else None
    physical = [row for row in rows if selected(row) and row["kind"] == "tick"]
    movement = moved(physical)
    after_reconnect = [row for row in rows[reselected_at:] if selected(row) and
                       row["kind"] == "tick"] if reselected_at is not None else []
    after_focus = [row for row in rows[focus_back_at:] if selected(row) and
                   row["kind"] == "tick"] if focus_back_at is not None else []
    orbit = (max(row["camera"]["yaw"] for row in physical) -
             min(row["camera"]["yaw"] for row in physical) > .05) if physical else False
    zoom = (max(row["camera"]["desired"] for row in physical) -
            min(row["camera"]["desired"] for row in physical) > .25) if physical else False
    checks = {
        "physical_selected": selected_at is not None,
        "physical_movement": movement,
        "physical_orbit": orbit,
        "physical_zoom": zoom,
        "focus_loss_and_return": focus_back_at is not None,
        "movement_after_focus_return": moved(after_focus),
        "physical_detach_reselect": reselected_at is not None,
        "movement_after_reconnect": moved(after_reconnect),
        "toolbar_pause_play": unpaused_at is not None,
        "toolbar_stop_play": restored_at is not None,
        "scene_game_switch": game_at is not None,
        "reset_framing": reset_at is not None,
    }
    return {"schema": "pokemon-cyberpunk-outskirt-m2-manual-v1",
              "trace": str(trace), "samples": len(rows), "checks": checks,
              "device_names": sorted({device["name"] for row in rows
                                      for device in physical_devices(row)}),
              "event_rows": {"selected": selected_at, "detached": detached_at,
                             "reconnected": reconnected_at, "reselected": reselected_at,
                             "paused": paused_at, "unpaused": unpaused_at,
                             "stopped": stopped_at, "replayed": replayed_at,
                             "scene": scene_at, "game": game_at,
                             "reset": reset_at, "stop_framing": restored_at}}


def main(traces: list[Path]):
    if not traces:
        raise ValueError("Expected at least one physical editor trace")
    sessions = [analyze(trace) for trace in traces]
    checks = {name: any(session["checks"][name] for session in sessions)
              for name in sessions[0]["checks"]}
    report = {"schema": "pokemon-cyberpunk-outskirt-m2-manual-v1",
              "sessions": sessions, "checks": checks}
    report_path = traces[-1].parent / "manual-qualification.report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    for name, passed in checks.items():
        print(("PASS" if passed else "PENDING"), name)
    print(report_path)
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    sys.exit(main([Path(arg) for arg in sys.argv[1:]]))
