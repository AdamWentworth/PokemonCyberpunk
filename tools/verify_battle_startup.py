"""Qualify cold editor Play with the real clock, without replay fast-forward."""

import argparse
import json
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import (
    APIS, ASPECTS, BATTLE_IMPORTS, DISPLAY, cast_pixels, pixels,
)


def verify(root: Path, aspects: list[str], apis: list[str], clock_only=False) -> None:
    report = []
    for aspect, api in product(aspects, apis):
        ticks = []
        for phase, frame, limit in (("startup-loaded", 2, 6), ("startup-running", 12, 90),
                                    ("startup-restarted", 16, 90), ("startup-transition", 30, 120)):
            label = f"{aspect}-{phase}-{api}-editor"
            result = json.loads((root / f"{label}.json").read_text(encoding="utf-8"))
            raw_log = (root / f"{label}.log").read_bytes()
            log = raw_log.decode("utf-16" if raw_log.startswith(b"\xff\xfe") else "utf-8",
                                 errors="replace")
            assert f"[ParityContract][{DISPLAY[api]}] PASS" in log, label
            transition = phase == 'startup-transition'
            assert result["schema"] == ('phlosion-outskirt-encounter-v1' if transition else 'phlosion-battle-preview-v1'), label
            assert result["api"] == api and result["host"] == "editor", label
            assert result["render_frame"] == frame, label
            assert tuple(item["identity"] for item in result["imports"]) == BATTLE_IMPORTS, label
            state = result['battle'] if transition else result["state"]
            if transition:
                assert result['mode'] == 'battle' and result['encounter_count'] == 1, label
            trace = [json.loads(line.split('[BattleStartup] ',1)[1]) for line in log.splitlines()
                     if '[BattleStartup] ' in line]
            assert len(trace) >= 2, (label, 'missing early-frame evidence')
            assert trace[0]['tick'] == 0 and trace[-1]['tick'] > 0, (label, trace)
            for sample in trace:
                assert sample['mode'] == 'floor' and sample['subject'] == -1, (label, sample)
                assert sample['random']['state'] == 64 and sample['random']['draw_count'] == 0, (label,sample)
            if transition:
                assert trace[0]['encounters'] == 1 and trace[0]['load_ms'] > 0, (label, trace[0])
            if phase == 'startup-restarted':
                assert any(b['tick'] < a['tick'] for a,b in zip(trace,trace[1:])), (label,'reset not exercised')
            # Cold upload must not consume the initial shot. These deliberately
            # loose real-time limits distinguish startup debt from normal work
            # on this machine; exact clock semantics are covered by CPU tests.
            assert 0 <= state["tick"] <= limit, (label, "startup debt", state["tick"])
            assert state["camera_mode"] == "floor" and state["camera_subject"] == -1, label
            assert state["camera_floor_frames"] == state["tick"], label
            assert state["rules"]["screen"] == "command" and state["rules"]["turn"] == 1, label
            assert state["rules"]["history"] == [] and state["rules"]["current_action"] is None, label
            assert state["actors"][0]["animation"] == "GC_Umbreon_Idle", label
            assert not state["encounter"]["vfx_active"], label
            assert 0 <= state["camera_presentation_remainder_seconds"] < 1 / 60, label
            width, height = result["width"], result["height"]
            assert abs(width / height - state["camera"]["aspect"]) < .001, label
            # The first editor image precedes its saved viewport layout; the
            # later image must have settled to the requested aspect and size.
            visible = {}
            if phase == "startup-running":
                assert (width, height) == ASPECTS[aspect], label
                data = pixels(root / f"{label}.png", state["viewport"])
                if not clock_only:
                    visible = {actor["display_name"]: cast_pixels(
                        data, width, height, state["camera"], actor) for actor in state["actors"]}
            ticks.append(state["tick"])
            report.append({"capture": label, "tick": state["tick"], "actor_pixels": visible, 'trace':trace})
        assert ticks[1] > ticks[0], (aspect, api, "clock did not resume", ticks)
    (root / ("clock-report.json" if clock_only else "report.json")).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"PASS {len(report)} real-time startup captures: no loading debt, initial shot retained, clock advancing")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--aspects", nargs="+", choices=ASPECTS, default=list(ASPECTS))
    parser.add_argument("--apis", nargs="+", choices=APIS, default=list(APIS))
    parser.add_argument("--clock-only", action="store_true", help="Check original clock/pose/state limits; qualify a new atmosphere's pixels with its separate visual matrix")
    args = parser.parse_args()
    verify(args.root, args.aspects, args.apis, args.clock_only)
