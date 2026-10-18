"""Check the isolated CP2077 preview's native renderer/audio evidence."""
from project_renderers import APIS, REFERENCE_API
import array
import json
from pathlib import Path
import sys
import wave

root = Path(sys.argv[1])
results = []
for api in APIS:
    for host in ("runtime", "editor"):
        stem = f"16x9-night-{api}-{host}"
        state = json.loads((root / (stem + ".json")).read_text(encoding="utf-8-sig"))
        rain, audio = state["precipitation"], state["weather_audio"]
        assert (state["api"], state["host"]) == (api, host)
        assert state["mode"] == "overworld" and len(state["imports"]) == 3
        assert rain["style"] == "cp2077-v4" and rain["intensity"] == 1
        assert rain["source_near_triangles"] == 21845 and rain["source_far_triangles"] == 15000
        assert rain["mist_quads"] == rain["spray_quads"] == rain["glow_quads"] == 0
        assert rain["impact_quads"] > 0 and not rain["splash_disabled"]
        assert audio["source"] == "cp2077-original-rain/v1"
        assert audio["sound_ids"] == [75260803, 115524181]
        assert audio["voices"] == audio["bed_voices"] == audio["max_voices"] == 2
        assert audio["local_voices"] == audio["wind_gain"] == 0
        assert not audio["local_enabled"] and audio["sample_frames"] > 0
        with wave.open(str(root / (stem + ".wav"))) as source:
            assert source.getnchannels() == 2 and source.getframerate() == 48000
            samples = array.array("h", source.readframes(source.getnframes()))
            assert len(samples) > 16000 and max(abs(x) for x in samples) > 100
        png = root / (stem + ".png")
        assert png.stat().st_size > 20000
        failures = []
        log = (root / (stem + ".log")).read_text(encoding="utf-16")
        for line in log.splitlines():
            marker = "[WorldEnvironment] "
            if marker in line:
                diagnostic = json.loads(line.split(marker, 1)[1])
                failures.append(diagnostic["allocation_failures"])
        assert failures and max(failures) == 0, (stem, failures)
        results.append(dict(api=api, host=host, rain=rain["style"], source=audio["source"],
                            pcm_frames=len(samples)//2, allocation_failures=0, image=str(png)))
(root / "verification.json").write_text(json.dumps(dict(passed=True, cases=results), indent=2)+"\n")
print(f"PASS {len(results)} runtime/editor previews: CP2077 particles and original rain loops only; no resource failures.")
