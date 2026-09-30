"""Verify the actual damage clip completes before the next action/camera cut."""

import argparse
import json
import math
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels

PHASES = {
    "confusion-return": (575, 500),
    "confusion-reaction-last": (613, 538),
    "confusion-reaction-end": (614, 539),
    "confusion-handoff": (616, 1),
}


def verify(root, aspects, apis, hosts, phases):
    captures = {}
    states = {}
    for aspect, api, host, phase in product(aspects, apis, hosts, phases):
        label = f"{aspect}-{phase}-{api}-{host}"
        result = json.loads((root / f"{label}.json").read_text())
        state = result["battle"]
        rules = state["rules"]
        actor = state["actors"][2]
        frame, delay = PHASES[phase]
        assert result["render_frame"] == frame + (host == "editor"), label
        assert rules["screen"] == "resolving" and rules["action_delay"] == delay, label
        assert rules["party"][2]["hp"] > 0, label
        assert actor["reaction_playback_rate"] == 1.25, (label, "reaction speed changed")
        assert abs(actor["damage_duration_seconds"] - 356 / 60) < 1e-5, label
        if phase != "confusion-handoff":
            assert rules["current_action"]["vfx_cue"] == "confusion", label
            assert rules["minimum_action_completion_tick"] == 540, label
            assert (state["camera_mode"], state["camera_subject"]) == ("impact", 2), label
            assert state["move_camera_random"]["draw_count"] == 13, label
        else:
            assert rules["current_action"]["vfx_cue"] == "bite", label
            assert rules["minimum_action_completion_tick"] == 0, label
            assert (state["camera_mode"], state["camera_subject"]) == ("attack", 0), label
        if phase in ("confusion-return", "confusion-reaction-last"):
            assert actor["damage_reaction"] and actor["animation"] == "ziguzaguma_2_Damage", label
            assert abs(actor["animation_time"] - (delay - 254) / 60 * 1.25) < 1e-5, label
            assert actor["animation_time"] < actor["damage_duration_seconds"], label
        else:
            assert not actor["damage_reaction"] and actor["animation"] == "ziguzaguma_0_Idle", label
        assert all(math.isfinite(x) for x in state["camera"]["target"]), label
        viewport = result["exploration"]["viewport"] if host == "editor" else [0, 0, *ASPECTS[aspect]]
        captures[aspect, api, host, phase] = pixels(root / f"{label}.png", viewport)
        states[aspect, api, host, phase] = state
    comparisons = []
    for aspect, phase in product(aspects, phases):
        reference = aspect, apis[0], hosts[0], phase
        for api, host in product(apis, hosts):
            key = aspect, api, host, phase
            for field in ("rules", "camera", "move_camera_random", "actors"):
                assert states[key][field] == states[reference][field], (key, field)
            delta = compare(captures[reference], captures[key])
            assert delta["mae_8bit"] <= 1 and delta["changed_over_8_ratio"] <= .05, (key, delta)
            comparisons.append({"capture": key, **delta})
    report = {"passed": True, "captures": len(captures), "comparisons": comparisons}
    (root / "reaction-completion-report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"PASS {len(captures)} complete-reaction captures")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--aspects", nargs="+", choices=list(ASPECTS), default=list(ASPECTS))
    parser.add_argument("--apis", nargs="+", choices=APIS, default=APIS)
    parser.add_argument("--hosts", nargs="+", choices=HOSTS, default=HOSTS)
    parser.add_argument("--phases", nargs="+", choices=list(PHASES), default=list(PHASES))
    args = parser.parse_args()
    verify(args.root, args.aspects, args.apis, args.hosts, args.phases)
