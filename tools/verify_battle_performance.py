"""Validate full-render traces; fixed simulation steps do not replace wall timing."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from pathlib import Path


def verify(root, reentry=False):
    reports=[]
    expected={f"16x9-resolving-{api}-{host}.log" for api in APIS for host in ("runtime","editor")}
    for path in sorted(root.glob("*.log")):
        raw=path.read_bytes()
        log=raw.decode("utf-16" if raw.startswith(b"\xff\xfe") else "utf-8",errors="replace")
        rows=[json.loads(line.split("[BattlePerformance] ",1)[1]) for line in log.splitlines() if "[BattlePerformance] " in line]
        if not rows:
            continue
        assert not any(r['stage']=='trace-overflow' for r in rows), (path, 'incomplete timing trace')
        assert path.name in expected, path
        api,host=path.stem.split('-')[-2:]
        state=json.loads(path.with_suffix('.json').read_text(encoding='utf-8-sig'))
        assert state['api']==api and state['requested_api']==api and state['host']==host, path
        def stage(name):
            return [r for r in rows if r["stage"]==name]
        assert len(stage("load-battle"))==len(stage("prewarm-battle"))==1, path
        activation=stage("activate-battle")
        assert len(activation)==(2 if reentry else 1) and all(r["ms"]<16.667 for r in activation), (path,activation)
        draw=stage("draw-battle")
        # Standalone spends tick zero rendering the outgoing field snapshot.
        # The editor resets its Game clock after that snapshot is presented.
        first_tick = 1 if host == "runtime" else 0
        draw_ticks = {r["tick"] for r in draw}
        missing = set(range(first_tick, 1446)) - draw_ticks
        assert not missing, (path, "skipped rendered ticks", len(missing), sorted(missing)[:10])
        assert max(r["ms"] for r in draw)<50, (path,"battle draw hitch",max(draw,key=lambda r:r["ms"]))
        first=[]
        assert rows.index(stage("prewarm-battle")[0])<rows.index(activation[0]), (path,"prepared during encounter")
        for actor in (0,1,2,3):
            native=[r for r in stage("draw-actor" if actor==2 else "draw-native") if r["actor"]==actor]
            assert native and native[0]["tick"]=={0:1094,1:1290,2:557,3:753}[actor], (path,actor)
            assert native[0]["ms"]<16.667, (path,native[0])
            first.append(native[0])
        first_shadow=[]
        if stage("shadow-native") or stage("shadow-actor"):
            for actor in (0,1,2,3):
                native=[r for r in stage("shadow-actor" if actor==2 else "shadow-native") if r["actor"]==actor]
                assert native and native[0]["tick"]=={0:1094,1:1290,2:557,3:753}[actor], (path,"first shadow pose",actor)
                assert native[0]["ms"]<16.667, (path,"first shadow pose",native[0])
                first_shadow.append(native[0])
        frames=stage("host-frame") or stage("host-render")
        # Exclude startup and the terminal screenshot/JSON readback frame.
        frames=[r for r in frames if 45<=r["tick"]<(1830 if reentry else 1490)]
        values=sorted(r["ms"] for r in frames)
        assert values and max(values)<50, (path,"host frame hitch",max(frames,key=lambda r:r["ms"]))
        # This gate catches loading/teardown hitches, not a locked-60-FPS SLA.
        # Retain p99 and the >60Hz-budget count so ordinary GPU cost stays visible.
        assert not any(x in log for x in ("VUID-", "Validation Error", "DEVICE_REMOVED")), path
        if reentry:
            battle=state['battle']
            assert state['mode']=='battle' and state['encounter_count']==2 and battle['tick']==100, path
            assert battle['arrival']['active'] and battle['rules']['history']==[] and battle['rules']['current_action'] is None, path
            assert all(not actor['visible'] for actor in battle['actors'][:4]), path
        report={"log":path.name,"activation_ms":[r["ms"] for r in activation],
            "scene_load_ms":stage("load-battle")[0]["ms"],"preparation_ms":stage("prewarm-battle")[0]["ms"],
            "first_battle_draw_tick":min(draw_ticks),"last_battle_draw_tick":max(draw_ticks),
            "maximum_battle_draw_ms":max(r["ms"] for r in draw),"frame_p99_ms":values[int(len(values)*.99)],
            "frame_max_ms":values[-1],"frames_over_16_667_ms":sum(v>16.667 for v in values),"first_pokemon_draws":first,"first_pokemon_shadow_draws":first_shadow}
        reports.append(report)
        print("PASS",path.name,"activation",report["activation_ms"],"p99",report["frame_p99_ms"],"max",report["frame_max_ms"])
    assert {r["log"] for r in reports}==expected,("expected all APIs and hosts",len(reports))
    (root/"performance-report.json").write_text(json.dumps(reports,indent=2)+"\n")

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root",type=Path)
    parser.add_argument("--reentry",action="store_true")
    args=parser.parse_args()
    verify(args.root,args.reentry)
