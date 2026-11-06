"""Prepare the approved Badlands wind palette; decoded private PCM stays outside Git."""
import argparse
from array import array
import hashlib
import json
import math
from pathlib import Path
import sys
import wave

GROUPS = (
    ("storm", (68424786, 768041517, 994624350), .12),
    ("wind", (415475375, 675738230, 575929442, 915160340), .04),
)

def fnv(raw):
    value = 14695981039346656037
    for byte in raw:
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return f"{value:016x}"

def prepare(decoded, output):
    if output.exists():
        raise ValueError("Use a new output folder to preserve earlier audio evidence")
    output.mkdir(parents=True)
    manifest = {
        "schema": "phlosion.sandstorm-audio/v2",
        "event": 2782438136, "event_name": "amb_bl_g_wind_quad_01_FL",
        "storm_container": 422143623, "wind_containers": [832131407, 863501127],
        "rtpc": 38032056, "wind_rtpc": 855296609,
        "crossfade_seconds": 1, "avoid_repeat": 2,
        "binding": "User-approved Badlands storm and outdoor wind, with game-authored level balance. Wind remains under the strong storm. Colosseum cues are separate.",
        "layers": [],
    }
    for kind, identifiers, target_rms in GROUPS:
        layer = {"kind": kind, "clips": []}
        for identifier in identifiers:
            source = decoded / f"{identifier}.wav"
            with wave.open(str(source)) as wav:
                channels, frames = wav.getnchannels(), wav.getnframes()
                if wav.getframerate() != 48000 or wav.getsampwidth() != 2 or channels not in (1, 2) or not 96000 < frames < 1920000:
                    raise ValueError(f"Unsupported wind PCM: {source}")
                samples = array("h", wav.readframes(frames))
            if sys.byteorder != "little":
                samples.byteswap()
            rms = math.sqrt(sum((v / 32768) ** 2 for v in samples) / len(samples))
            peak = max(abs(v) for v in samples) / 32768
            if rms <= 0:
                raise ValueError(f"Silent wind clip: {source}")
            gain = min(target_rms / rms, .65 / peak, 16)
            balanced = array("h", (round(v * gain) for v in samples))
            if channels == 1:
                balanced = array("h", (v for value in balanced for v in (value, value)))
            if sys.byteorder != "little":
                balanced.byteswap()
            path = output / source.name
            with wave.open(str(path), "wb") as wav:
                wav.setnchannels(2)
                wav.setsampwidth(2)
                wav.setframerate(48000)
                wav.writeframes(balanced.tobytes())
            raw = path.read_bytes()
            layer["clips"].append({
                "id": identifier, "file": path.name, "frames": frames,
                "sha256": hashlib.sha256(raw).hexdigest(), "fnv64": fnv(raw),
                "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
                "source_channels": channels, "balance_gain": gain,
            })
        manifest["layers"].append(layer)
    (output / "audio.json").write_text(json.dumps(manifest, indent=2) + "\n")
    return manifest

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("decoded", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = prepare(args.decoded, args.output)
    print(f"Prepared {sum(len(layer['clips']) for layer in result['layers'])} approved Badlands clips")
