"""Check prepared sequence bindings against the shipped portable effects."""
import argparse
import hashlib
import json
import math
from pathlib import Path

def verify(config: dict, library: Path) -> int:
    if config.get("require_sequence_programs") is not True:
        raise ValueError("Production moves must require shared sequence programs")
    programs = config["sequence_programs"]
    checked = 0
    for name, binding in programs.items():
        for phase, resource in enumerate(binding["resources"]):
            ticks = binding["resource_ticks"][phase]
            if resource is None:
                if ticks != 0:
                    raise ValueError(f"{name}: absent resource has a lifetime")
                continue
            relative = Path(resource["path"])
            root = (library / "effects/colosseum").resolve()
            package = (root / relative).resolve()
            if not package.is_relative_to(root):
                raise ValueError(f"{name}: package escapes effect library")
            # Bind to the Git LF representation on every checkout.
            data = package.read_bytes().replace(b"\r\n", b"\n")
            digest = hashlib.sha256(data).hexdigest()
            if digest != resource["sha256"]:
                raise ValueError(f"{name}: regenerate sequence binding for changed package {relative.as_posix()}. "
                                 f"Expected {resource['sha256']}, found {digest}.")
            duration = json.loads(data)["durationMs"]
            if duration != resource["duration_ms"] or ticks != math.ceil(duration * .06):
                raise ValueError(f"{name}: prepared package clock drift")
            checked += 1
    return checked

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("config", type=Path)
    parser.add_argument("library", type=Path)
    args = parser.parse_args()
    print(f"Verified {verify(json.loads(args.config.read_text()), args.library)} package clocks")
