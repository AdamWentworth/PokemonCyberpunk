"""Check native contact persistence after moving the player/camera and pausing."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path
from itertools import product
from verify_outskirt_encounter import APIS, HOSTS, compare
from verify_rain_weather import load
from verify_rain_presets import check_contacts


def verify(root):
    report, images = {}, {}
    for api, host in product(APIS, HOSTS):
        label = f"16x9-noon-{api}-{host}"
        a, first = load(root/"frame-126"/label)
        b, second = load(root/"frame-140"/label)
        c, resumed = load(root/"frame-180"/label)
        images[api, host] = (first, second, resumed)
        for state in (a, b, c):
            check_contacts(state["precipitation"])
            assert state["precipitation"]["impacts"] > 0
            assert state["precipitation"]["spray_quads"] > 0, "heavy contact spray absent"
            assert state["precipitation"]["mist_quads"] > 0 and state["precipitation"]["glow_quads"] > 0
            assert state["precipitation"]["queries"] <= 1345
        assert a["environment"] == b["environment"], "paused environment advanced"
        # Input polling remains live while simulation and presentation freeze.
        for field in a["exploration"]:
            if field != "input_frame":
                assert a["exploration"][field] == b["exploration"][field], ("paused state changed", field)
        assert a["precipitation"] == b["precipitation"], "paused contacts changed"
        assert a["precipitation"]["new_impacts"] == 0, "paused view spawned contacts"
        frozen_error = compare(first, second)
        assert frozen_error["mae_8bit"] == 0, (label, "paused image changed", frozen_error)
        assert c["environment"]["precipitation_seconds"] > b["environment"]["precipitation_seconds"]
        assert c["precipitation"]["contacts"] != b["precipitation"]["contacts"], "resumed contacts froze"
        report[f"{api}/{host}"] = {"paused_impacts": a["precipitation"]["impacts"],
                                   "resumed_impacts": c["precipitation"]["impacts"], "pause_pixels": frozen_error,
                                   "player": a["exploration"]["player"], "camera": a["exploration"]["camera"],
                                   "resumed_pixels": compare(second, resumed)}
    for key, frames in images.items():
        errors = [compare(reference, frame) for reference, frame in zip(images[REFERENCE_API, "runtime"], frames)]
        assert all(e["mae_8bit"] < 3.5 and e["changed_over_8_ratio"] < .07 for e in errors), (key, errors)
        report["/".join(key)]["parity"] = errors
    (root/"rain-contact-motion-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS 18 native contact captures: moving camera/player, pause pixels/state and resumed impacts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    verify(parser.parse_args().root)
