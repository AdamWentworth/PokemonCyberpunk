"""Check real SDL playback plus focus/pause cutoff without replaying held inputs."""
import argparse
import json
from pathlib import Path


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("root", type=Path)
    p.add_argument("--null-output", action="store_true")
    p.add_argument("--pda", action="store_true")
    a = p.parse_args(); rows = []
    for phase in ("playing", "focus-lost", "paused", "resumed"):
        for host in ("runtime", "editor"):
            path = a.root / phase / f"16x9-resolving-d3d12-{host}.json"
            s = json.loads(path.read_text())["exploration"]
            audio = s["field_audio"]; menu = s["field_menu"]
            assert audio["peak"] > .01, (path, "silent PCM")
            assert audio["output_requested"] != a.null_output and audio["device_opened"] != a.null_output, (path, "device did not open")
            if a.pda:
                expected = dict(open=1, move=1, confirm=1)
                if phase != "paused": expected["pda-open"] = 1
                assert audio["counts"] == expected and menu["screen"] == "pda", (path,"device cue timing/count", audio)
            elif phase in ("playing", "focus-lost"):
                assert audio["counts"] == {"open": 1} and menu["screen"] == "root", (path, "held confirmation leaked")
            else:
                assert audio["counts"] == dict(open=1, confirm=1) and menu["screen"] == "party", (path, "missing or duplicated fresh confirm")
            if phase == "playing":
                assert (audio["voices"] > 0 or audio["queued_frames"] > 0) and audio["device_ready"] != a.null_output, (path, "no active playback")
                if not a.null_output:
                    assert audio["queued_frames"] > 0, (path, "PCM not queued to SDL")
            else:
                assert audio["voices"] == 0 and audio["queued_frames"] == 0 and not audio["device_ready"], (path, "audio survived focus/pause")
            rows.append(dict(phase=phase, host=host, audio=audio, passed=True))
    (a.root / "qualification.json").write_text(json.dumps(dict(passed=True, null_output=a.null_output, cases=rows), indent=2)+"\n")
    print(f"PASS {len(rows)} field audio device/focus/pause cases")


if __name__ == "__main__":
    main()
