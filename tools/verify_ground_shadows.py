"""Low-sun ground self-shadow regression and independent cast-shadow probes."""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

from verify_directional_shadows import check_probes
from verify_outskirt_encounter import compare
from verify_sky_weather_clock import log_text, rows
from verify_sky_weather_geometry import APIS, HOSTS, capture


def field(root, group, api, host, preset="sunset"):
    path = root / group / f"16x9-{preset}-{api}-{host}"
    state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
    assert (state["api"], state["host"], state["mode"]) == (api, host, "overworld")
    assert not state["exploration"]["world_map"]["active"]
    assert state["environment"]["directional_shadow"]["parameters"][0] > 0
    trace = rows(path.with_suffix(".log"))
    assert trace and all(row["allocation_failures"] == 0 for row in trace), path
    expected_hour = 6.5 if preset == "dawn" else 16.5
    assert all(abs(row["hour"] - expected_hour) < .01 for row in trace), path
    assert not any(error in log_text(path.with_suffix(".log")) for error in
                   ("VUID-", "Validation Error", "DEVICE_REMOVED")), path
    x, y, w, h = state["exploration"]["viewport"]
    image = Image.open(path.with_suffix(".png")).convert("RGB").crop((x, y, x+w, y+h))
    assert image.size == (832, 468), path
    return state, image


def verify(root):
    report = {"parity": {}, "cast_shadow_probes": {}}
    for group, preset in (("fixed-1630", "sunset"), ("fixed-dawn", "dawn")):
        reference = None
        environment = None
        for api in APIS:
            for host in HOSTS:
                state, image = field(root, group, api, host, preset)
                current = dict(state["environment"])
                # Editor fixed-delta enters through float; runtime uses double.
                for key in ("animation_seconds", "precipitation_seconds"):
                    current[key] = round(current[key], 6)
                current["foliage"] = dict(current["foliage"])
                current["foliage"]["seconds"] = round(current["foliage"]["seconds"], 6)
                if environment is None:
                    environment = current
                assert current == environment, (group, api, host, "lighting differs")
                if reference is None:
                    reference = image
                difference = compare(reference.tobytes(), image.tobytes())
                assert difference["mae_8bit"] < 3.5 and difference["changed_over_8_ratio"] < .07, (group, api, host, difference)
                report["parity"][f"{group}/{api}/{host}"] = difference

    before, old = field(root, "before-1630", "d3d12", "runtime")
    after, fixed = field(root, "fixed-1630", "d3d12", "runtime")
    off_path = root / "off-1630" / "16x9-sunset-d3d12-runtime"
    off = json.loads(off_path.with_suffix(".json").read_text(encoding="utf-8-sig"))
    assert off["environment"]["directional_shadow"]["parameters"] == [0] * 4
    assert before["imports"] == after["imports"] == off["imports"]
    assert before["exploration"] == after["exploration"] == off["exploration"]
    unshadowed = Image.open(off_path.with_suffix(".png")).convert("RGB")
    # Clear forecourt left of the actors, above their long westward shadows.
    # Locked camera: yaw pi, pitch .6, player at the saved field spawn.
    assert abs(after["exploration"]["camera"]["pitch"] - .6) < 1e-5
    assert abs(abs(after["exploration"]["camera"]["yaw"]) - 3.14159265) < 1e-5
    roi = (65, 245, 300, 325)
    control = np.asarray(unshadowed.crop(roi), dtype=float)
    old_error = float(np.abs(np.asarray(old.crop(roi), dtype=float) - control).mean())
    new_error = float(np.abs(np.asarray(fixed.crop(roi), dtype=float) - control).mean())
    assert old_error > 2, ("baseline did not reproduce self-shadowing", old_error)
    assert new_error < 1 and new_error < old_error * .15, ("ground grid remains", old_error, new_error)
    report["clear_ground"] = dict(roi=roi, before_mae=old_error, after_mae=new_error)

    for api in APIS:
        for host in HOSTS:
            label = f"16x9-noon-{api}-{host}"
            state, on = capture(root, "calibration", label)
            off_state, no_shadow = capture(root, "calibration-off", label)
            assert state["state"] == off_state["state"]
            report["cast_shadow_probes"][f"{api}/{host}"] = check_probes(state, on, no_shadow)

    report["status"] = "pass"
    (root / "verification.json").write_text(json.dumps(report, indent=2) + "\n")
    print("PASS low-sun grid removed; 12 field API/host views and 6 independent shadow probe pairs")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
