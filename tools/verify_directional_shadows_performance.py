"""Matched 1080p solar/lunar shadow cost, independent of authored fixture cost."""
from project_renderers import APIS, REFERENCE_API
import json
import sys
from pathlib import Path
from verify_sky_weather_clock import rows
from verify_sky_weather_performance import summarize


def verify(root):
    report={"surface":[1920,1080],"warm_frames":[30,229],
            "median_delta_budget_ms":1.5,"captures":{}}
    for preset in ("noon","night"):
        for api in APIS:
            result,states={},[]
            for variant in ("off","on"):
                path=root/f"perf-{variant}"/f"16x9-{preset}-{api}-runtime.log"
                state=json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
                assert (state["width"],state["height"])==(1920,1080) and state["api"]==api and state["host"]=="runtime"
                packet=state["environment"]["directional_shadow"]
                assert (packet["parameters"][0] > 0)==(variant=="on")
                states.append(state)
                gpu=[r["gpu_ms"] for r in rows(path) if r["gpu_valid"] and 30<=r["frame"]<230]
                timing=rows(path,"[BattlePerformance] ")
                assert not any(r["stage"]=="trace-overflow" for r in timing), "incomplete CPU trace"
                cpu=[r["ms"] for r in timing if r["stage"]=="host-frame" and 30<=r["tick"]<230]
                result[variant]={"gpu":summarize(gpu),"cpu":summarize(cpu)}
            assert states[0]["exploration"]==states[1]["exploration"]
            for key in states[0]["environment"]:
                if key!="directional_shadow":
                    assert states[0]["environment"][key]==states[1]["environment"][key]
            result["gpu_median_delta_ms"]=result["on"]["gpu"]["median_ms"]-result["off"]["gpu"]["median_ms"]
            result["gpu_p99_delta_ms"]=result["on"]["gpu"]["p99_ms"]-result["off"]["gpu"]["p99_ms"]
            result["within_budget"]=result["gpu_median_delta_ms"]<=report["median_delta_budget_ms"]
            report["captures"][f"{preset}/{api}"]=result
            print(preset,api,"shadow GPU median delta ms",round(result["gpu_median_delta_ms"],4))
    (root/"directional-shadow-performance-report.json").write_text(json.dumps(report,indent=2)+"\n")
    assert all(r["within_budget"] for r in report["captures"].values()), "Directional shadows need performance review"
    print("PASS matched 1080p sun/moon shadow GPU cost on all APIs")

if __name__=="__main__": verify(Path(sys.argv[1]))
