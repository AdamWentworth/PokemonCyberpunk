"""Stage the temporary Colosseum cast GLBs used by the Outskirt battle."""

import argparse
import hashlib
import shutil
from pathlib import Path


GC_ACTORS = ("zigzagoon", "wes", "willie")


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--game-root", type=Path, required=True)
    parser.add_argument("--gc-cast-root", type=Path, required=True)
    parser.add_argument("--output-root", type=Path, required=True)
    args = parser.parse_args()
    if not (args.game_root / "phlosion.project.json").is_file():
        raise FileNotFoundError("PokemonCyberpunk project descriptor is missing")

    for name in GC_ACTORS:
        source = args.gc_cast_root / name / "output" / f"{name}_engine.glb"
        destination = args.output_root / name / "output" / source.name
        source_hash = sha256(source)
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or sha256(destination) != source_hash:
            shutil.copy2(source, destination)
        print(name, source_hash, "Colosseum temporary")


if __name__ == "__main__":
    main()
