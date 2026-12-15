"""Stage the temporary Colosseum cast GLBs used by the Outskirt battle."""

import argparse
from pathlib import Path

from asset_packages import contained
from game_assets import battle_models, check_file, copy_missing


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--game-root", type=Path, required=True)
    parser.add_argument("--gc-cast-root", type=Path, required=True)
    parser.add_argument("--output-root", type=Path, required=True)
    args = parser.parse_args()
    if not (args.game_root / "phlosion.project.json").is_file():
        raise FileNotFoundError("PokemonCyberpunk project descriptor is missing")

    pending = []
    scene = args.game_root / 'config/scenes/outskirt_battle_preview.json'
    for name, digest in battle_models(scene):
        target = contained(args.output_root, name)
        if target.exists():
            check_file(target, digest)
            continue
        source = contained(args.gc_cast_root, name)
        # The reference cast may differ from the revision selected for battle.
        try:
            check_file(source, digest)
        except ValueError as exc:
            raise SystemExit(f'Restore the pinned BattlePreview file from the private depot: {name}') from exc
        pending.append((source, target, digest))
    for source, target, digest in pending:
        copy_missing(source, target, digest)
        print(target.name, digest, 'Colosseum temporary')


if __name__ == "__main__":
    main()
