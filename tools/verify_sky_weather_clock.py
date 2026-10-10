"""Check native world-clock continuity, inactive play and managed resources."""
import argparse
import json
from pathlib import Path


def log_text(path):
    raw = path.read_bytes()
    return raw.decode("utf-16" if raw.startswith(b"\xff\xfe") else "utf-8", errors="replace")


def rows(path, marker="[WorldEnvironment] "):
    log = log_text(path)
    return [json.loads(line.split(marker, 1)[1]) for line in log.splitlines() if marker in line]


def verify(root, cycle_seconds=None, phases=(), require_freezes=False):
    reports = []
    for path in sorted(root.glob("*.log")):
        trace = rows(path)
        if not trace:
            continue
        assert not any(x in log_text(path) for x in ("VUID-", "Validation Error", "DEVICE_REMOVED")), path
        draws = [r for r in trace if r["phase"] != "released"]
        assert draws and all(r["allocation_failures"] == 0 for r in trace), path
        assert all(p in {r["phase"] for r in draws} for p in phases), (path, "missing transition", phases)
        freezes = advances = 0
        for previous, current in zip(draws, draws[1:]):
            delta = (current["hour"]-previous["hour"]) % 24
            if abs(delta-24) < 1e-8:
                delta = 0
            if not current["active"] or not current["cycling"] or not current["enabled"]:
                assert delta < 1e-8, (path, "inactive clock advanced", previous, current)
                freezes += 1
            elif cycle_seconds:
                assert delta <= 24/cycle_seconds/60+1e-6, (path, "clock reset/jump", previous, current)
                advances += delta > 1e-8
        if cycle_seconds:
            assert advances > 10, (path, "cycle did not advance")
        if require_freezes:
            assert freezes >= 30, (path, "focus/pause/inactive intervals not exercised")
        release = [r for r in trace if r["phase"] == "released"]
        if path.stem.endswith("runtime"):
            assert len(release) == 1, (path, "release evidence missing")
            assert release[0]["live_scopes"] < draws[-1]["live_scopes"] and release[0]["pending_scopes"] == 0, (path, "scope not reclaimed")
            assert release[0]["reclaimed_bytes"] >= 262144, (path, "atlas not reclaimed")
        reports.append({"log": path.name, "frames": len(draws), "advances": advances,
                        "freezes": freezes, "phases": sorted({r["phase"] for r in draws}),
                        "release": release})
    assert reports, "no native clock/resource traces"
    (root/"clock-resource-report.json").write_text(json.dumps(reports, indent=2)+"\n")
    print(f"PASS {len(reports)} native clock/resource traces")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--cycle-seconds", type=float)
    parser.add_argument("--phases", nargs="*", default=[])
    parser.add_argument("--require-freezes", action="store_true")
    args = parser.parse_args()
    verify(args.root, args.cycle_seconds, args.phases, args.require_freezes)
