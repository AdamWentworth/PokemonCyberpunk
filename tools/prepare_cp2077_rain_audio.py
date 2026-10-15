"""Stage/verify private CP2077 rain PCM; never substitute another sound palette."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import wave


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fnv(data):
    value = 14695981039346656037
    for byte in data:
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return f"{value:016x}"


def verify(root):
    manifest = json.loads((root / "audio.json").read_text())
    assert manifest["schema"] == "cyberpunk.cp2077-rain-audio/v1"
    assert [x["id"] for x in manifest["layers"]] == [75260803, 115524181]
    for layer, frames in zip(manifest["layers"], [576000, 696000]):
        assert layer["file"] == f'{layer["id"]}.wav'
        path = root / layer["file"]
        assert sha(path) == layer["sha256"] and fnv(path.read_bytes()) == layer["fnv64"]
        with wave.open(str(path)) as audio:
            assert (audio.getframerate(), audio.getnchannels(), audio.getsampwidth(), audio.getnframes()) == (48000, 1, 2, frames)
    print("Verified CP2077 original rain layers; no Rain Dance/Unreal audio; Wwise mix remains adapted.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path("D:/Projects/Research/CyberpunkRainResearch/evidence/cp2077-audio/source.json"))
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / ".phlosion/cp2077-rain/audio-v1")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    if not args.verify_only:
        source = json.loads(args.source.read_text())
        assert source["schema"] == "cyberpunk.rain-audio-source/v1"
        assert [x["id"] for x in source["layers"]] == [75260803, 115524181]
        args.output.mkdir(parents=True, exist_ok=True)
        layers = []
        for layer in source["layers"]:
            original = Path(layer["wav"])
            assert sha(original) == layer["sha256"]
            target = args.output / f'{layer["id"]}.wav'
            if target.exists() and sha(target) != layer["sha256"]:
                raise RuntimeError(f"Refusing to replace changed audio: {target}")
            if not target.exists():
                shutil.copyfile(original, target)
            layers.append(dict(id=layer["id"], file=target.name, frames=layer["frames"],
                               sha256=layer["sha256"], fnv64=fnv(target.read_bytes())))
        manifest = dict(schema="cyberpunk.cp2077-rain-audio/v1", event=source["event"],
                        source_manifest=str(args.source), source_sha256=sha(args.source), layers=layers,
                        mix="Two original mono loops at equal gain; linear intensity and 450ms shelter gain are Phlosion preview adapters, not measured Wwise parity.")
        (args.output / "audio.json").write_text(json.dumps(manifest, indent=2) + "\n")
    verify(args.output)


if __name__ == "__main__":
    main()
