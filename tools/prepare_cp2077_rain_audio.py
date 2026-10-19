"""Stage/verify private CP2077 rain PCM; never substitute another sound palette."""
import argparse
import hashlib
import json
from pathlib import Path
from asset_packages import read_lock, transfer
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
    parser.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / ".phlosion/cp2077-rain/audio-v1")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    entry = next(e for e in read_lock() if e['id'] == 'cp2077-rain-audio-v1')
    transfer(entry, verify_only=args.verify_only, target=args.output)
    verify(args.output)


if __name__ == "__main__":
    main()
