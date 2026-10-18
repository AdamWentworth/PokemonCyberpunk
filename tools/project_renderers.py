"""Renderer enrollment shared by capture content/parity validators."""
import json
import sys
from pathlib import Path


def project_renderers(platform=None):
    platform = platform or {"win32": "windows", "linux": "linux", "darwin": "macos"}.get(sys.platform, "other")
    policy = json.loads((Path(__file__).resolve().parents[1] / "phlosion.project.json").read_text(encoding="utf-8-sig"))["rendering"]
    apis = policy.get(platform, [])
    if not apis or len(set(apis)) != len(apis) or any(a not in ("vulkan", "d3d12", "opengl") for a in apis):
        raise ValueError(f"Invalid or missing renderer enrollment for {platform}")
    if platform != "windows" and "d3d12" in apis:
        raise ValueError("D3D12 is Windows-only")
    return tuple(apis)


APIS = project_renderers()
REFERENCE_API = APIS[0]
