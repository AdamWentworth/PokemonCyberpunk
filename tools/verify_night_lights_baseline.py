"""Keep immutable D1 appearance controls when local lighting contributes zero."""
import json
import sys
from itertools import product
from pathlib import Path

from verify_night_lights import load
from verify_outskirt_encounter import compare
from verify_sky_weather_geometry import APIS, ASPECTS, HOSTS


def verify(root, baseline):
    report = {}
    for group, aspect, api, host, preset in product(("field", "battle"), ASPECTS, APIS, HOSTS, ("noon", "night")):
        label = f"{aspect}-{preset}-{api}-{host}"
        new, image = load(root, group if preset == "noon" else group+"-off", label)
        old, reference = load(baseline, "outdoor" if group == "field" else "battle", label)
        assert new["imports"] == old["imports"] and new["exploration"] == old["exploration"], (group, label, "baseline content/state changed")
        if group == "battle":
            assert new["battle"] == old["battle"], (label, "baseline battle state changed")
        assert new["environment"]["uniforms"] == old["environment"]["uniforms"], (group, label, "baseline atmosphere changed")
        packet = new["environment"]["point_lights"]
        assert all(v[:3] == [0, 0, 0] for v in packet[1::2]), "nonzero light in baseline control"
        difference = compare(reference, image)
        report[f"{group}/{label}"] = difference
        assert difference["mae_8bit"] < 3.5 and difference["changed_over_8_ratio"] < .07, (group, label, "D1 appearance regression", difference)
    (root/"d1-baseline-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS 48 immutable D1 noon/disabled-night appearance controls")


if __name__ == "__main__":
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
