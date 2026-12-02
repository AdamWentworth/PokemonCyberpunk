"""Verify Confusion's portable Inspector previews on the three native APIs."""
from project_renderers import APIS, REFERENCE_API

import json
import sys
from pathlib import Path

from PIL import Image

from verify_outskirt_encounter import compare


def main(root: Path) -> None:
    report = {"schema": "pokemon-cyberpunk-confusion-inspector-v1", "captures": []}
    for phase in ("attack", "damage"):
        reference = None
        for api in APIS:
            run = root / f"{api}-{phase}"
            metrics = json.loads((run / "metrics.json").read_text(encoding="utf-8"))
            preview = metrics["asset_preview"]
            expected_id = f"vfx/confusion-{phase}"
            expected_path = f"vfxlibrary://confusion/{'attack-3d' if phase == 'attack' else 'damage'}"
            assert metrics["renderer"]["backend"] == api
            assert metrics["capture"]["requested_asset"] == expected_id
            assert preview["ready"] and preview["kind"] == "visual-effect"
            assert preview["id"] == expected_id and preview["path"] == expected_path
            assert preview["active_element_count"] > 0
            assert preview["animation_duration_seconds"] > 2.0
            assets = metrics["project"]["editor_contents"]["assets"]
            for effect in ("attack", "damage"):
                assert any(asset["id"] == f"vfx/confusion-{effect}" and
                           asset["previewable"] for asset in assets)
            image = Image.open(run / "capture.png").convert("RGB")
            if metrics["capture"].get("host") == "qt":
                assert image.size == (272, 197)
                data = image.tobytes()
            else:
                assert image.size == (1440, 900)
                data = image.crop((1160, 120, 1432, 317)).tobytes()
            visible_pixels = sum(max(data[i:i + 3]) > 12
                                 for i in range(0, len(data), 3))
            assert visible_pixels >= 1000, (api, phase, "blank preview")
            difference = compare(reference, data) if reference else None
            if difference:
                assert difference["mae_8bit"] <= 1.5 and \
                    difference["changed_over_8_ratio"] <= .05, \
                    (api, phase, difference)
            else:
                reference = data
            report["captures"].append({"phase": phase, "api": api,
                "active_elements": preview["active_element_count"],
                "visible_pixels": visible_pixels,
                "difference": difference})
    (root / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(report['captures'])} Confusion Inspector captures, routing, simulation and parity")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
