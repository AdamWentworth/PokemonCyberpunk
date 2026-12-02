"""Check the project-owned Bite Inspector simulation on each native renderer."""
from project_renderers import APIS, REFERENCE_API

import json
import sys
from pathlib import Path

from PIL import Image

from verify_outskirt_encounter import compare


def main(root: Path) -> None:
    report = {"schema": "pokemon-cyberpunk-bite-inspector-v1", "captures": []}
    for phase in ("attack", "damage"):
        reference = None
        for api in APIS:
            run = root / f"{api}-{phase}"
            metrics = json.loads((run / "metrics.json").read_text(encoding="utf-8"))
            preview = metrics["asset_preview"]
            assert metrics["renderer"]["backend"] == api
            assert metrics["capture"]["requested_asset"] == f"vfx/bite-{phase}"
            assert preview["ready"] and preview["kind"] == "visual-effect"
            assert preview["id"] == f"vfx/bite-{phase}"
            assert preview["path"] == f"vfxlibrary://bite/{phase}"
            assert preview["active_element_count"] > 0
            assert preview["animation_duration_seconds"] > 1.0
            assets = metrics["project"]["editor_contents"]["assets"]
            for effect in ("attack", "damage"):
                assert any(asset["id"] == f"vfx/bite-{effect}" and
                           asset["previewable"] for asset in assets)
            image = Image.open(run / "capture.png").convert("RGB")
            if metrics["capture"].get("host") == "qt":
                assert image.size == (272, 197)
                crop = image
            else:
                assert image.size == (1440, 900)
                crop = image.crop((1160, 120, 1432, 317))
            pixels = crop.tobytes()
            purple = sum(b > g + 25 and r > g + 5 and b > r + 5
                         for r, g, b in zip(pixels[0::3], pixels[1::3], pixels[2::3]))
            assert purple > 200, (api, phase, "visible preview missing", purple)
            difference = compare(reference, pixels) if reference else None
            if difference:
                assert difference["mae_8bit"] <= 1.5 and \
                    difference["changed_over_8_ratio"] <= .05, (api, phase, difference)
            else:
                reference = pixels
            report["captures"].append({"phase": phase, "api": api,
                "active_elements": preview["active_element_count"],
                "purple_pixels": purple, "difference": difference})
    model = json.loads((root / f"{REFERENCE_API}-model/metrics.json").read_text(encoding="utf-8"))
    preview = model["asset_preview"]
    assert preview["ready"] and preview["kind"] == "model"
    assert preview["id"].endswith("0196_Espeon_SV.phlo")
    assert preview["vertex_count"] > 0 and preview["triangle_count"] > 0
    assert any(asset["id"] == "vfx/bite-attack" for asset in
               model["project"]["editor_contents"]["assets"])
    report["model_preview"] = {"id": preview["id"],
                               "vertices": preview["vertex_count"]}
    (root / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"PASS {len(report['captures'])} Bite Inspector captures and cooked model routing")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
