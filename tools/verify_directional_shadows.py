"""Sun/moon depth occlusion, independent box-ray probes and unchanged game state."""
from project_renderers import APIS, REFERENCE_API
import json
import math
import statistics
import sys
from itertools import product
from pathlib import Path

from verify_night_lights import load
from verify_outskirt_encounter import compare
from verify_sky_weather_geometry import APIS, ASPECTS, HOSTS, capture, project

PRESETS = ("noon", "dawn", "sunset", "night")
BOX = ((-.9, 0, 3.1), (.9, 2.5, 4.9))


def ray_box(origin, direction, box=BOX, padding=0):
    low, high = 0.001, float("inf")
    for o, d, minimum, maximum in zip(origin, direction, *box):
        minimum -= padding
        maximum += padding
        if abs(d) < 1e-8:
            if o < minimum or o > maximum:
                return False
            continue
        a, b = (minimum-o)/d, (maximum-o)/d
        low, high = max(low, min(a,b)), min(high, max(a,b))
    return low <= high


def check_probes(state, on, off, skin_offset=0, expect_shadow=True):
    environment = state["environment"]
    moon = max(environment["moon_radiance"]) > max(environment["sun_radiance"])
    light = environment["moon_direction" if moon else "sun_direction"]
    camera = state["state"]["camera"]
    eye = camera["position"]
    player=state["state"]["player"][:]
    player[0]+=skin_offset
    box=((player[0]-.9,0,player[2]-.9),(player[0]+.9,2.5,player[2]+.9))
    shadow, clear = [], []
    for ix, iz in product(range(61), range(61)):
        point = (player[0]-4.5+ix*.15, .003, player[2]-6+iz*.15)
        # Exclude the actual box footprint and points whose camera ray hits it.
        if abs(point[0]-player[0]) < 1.1 and abs(point[2]-player[2]) < 1.1:
            continue
        toward_eye = tuple(e-p for e,p in zip(eye,point))
        if ray_box(point,toward_eye,box,padding=.10):
            continue
        projected = tuple(p-e for p,e in zip(point,eye))
        try:
            x,y = (round(v) for v in project(projected,camera,on.size))
        except AssertionError:
            continue
        if not (3 <= x < on.width-3 and 3 <= y < on.height-3):
            continue
        a = list(on.crop((x-1,y-1,x+2,y+2)).get_flattened_data())
        b = list(off.crop((x-1,y-1,x+2,y+2)).get_flattened_data())
        reduction = statistics.median(sum(q)-sum(p) for p,q in zip(a,b))/3
        if ray_box(point,light,box,padding=-.12):
            shadow.append(reduction)
        elif not ray_box(point,light,box,padding=.15):
            clear.append(abs(reduction))
    assert len(shadow) >= 20 and len(clear) >= 20, ("insufficient independently projected ground probes",len(shadow),len(clear))
    result = {"shadow_samples":len(shadow),"clear_samples":len(clear),
              "shadow_median_reduction":statistics.median(shadow),
              "shadow_mean_reduction":statistics.mean(shadow),
              "shadow_fraction_darkened":sum(v>1.5 for v in shadow)/len(shadow),
              "clear_median_change":statistics.median(clear)}
    if expect_shadow is True:
        assert result["shadow_median_reduction"] > 1.5, ("box cast no ground shadow",result)
    elif expect_shadow is False:
        assert abs(result["shadow_median_reduction"]) < 1, ("excluded caster/receiver still shadowed ground",result)
    assert result["clear_median_change"] < 1, ("shadow darkened unoccluded direct light",result)
    return result


def verify(root, baseline=None):
    report={"controls":{},"probes":{},"comparisons":{},"disabled_baseline":{}}
    images={}
    for aspect,preset,api,host in product(ASPECTS,PRESETS,APIS,HOSTS):
        label=f"{aspect}-{preset}-{api}-{host}"
        field,_=load(root,"field",label)
        battle,_=load(root,"battle",label)
        assert field["environment"]==battle["environment"], (label,"field/battle lighting or shadow input differs")
        for group in ("field","battle"):
            on,a=load(root,group,label)
            off,b=load(root,group+"-off",label)
            assert on["imports"]==off["imports"] and on["exploration"]==off["exploration"], (group,label,"gameplay state changed")
            if group=="battle":
                assert on["battle"]==off["battle"], (label,"battle state changed")
            for key in on["environment"]:
                if key!="directional_shadow":
                    assert on["environment"][key]==off["environment"][key], (group,label,key)
            packet=on["environment"]["directional_shadow"]
            assert len(packet["matrix"])==16 and packet["parameters"][0] > 0 and packet["parameters"][3]==1/2048
            assert all(math.isfinite(v) for v in packet["matrix"]+packet["parameters"])
            assert off["environment"]["directional_shadow"]["parameters"]==[0]*4
            difference=compare(a,b)
            assert difference["changed_over_8_ratio"] > .0002, (group,label,"no scene shadow response",difference)
            report["controls"][f"{group}/{label}"]=difference
            images[group,aspect,preset,api,host]=a
            if baseline and preset in ("noon","sunset","night"):
                old,reference=load(baseline,group,label)
                assert old["imports"]==off["imports"] and old["exploration"]==off["exploration"]
                if group=="battle": assert old["battle"]==off["battle"]
                diff=compare(reference,b)
                assert diff["mae_8bit"] < 3.5 and diff["changed_over_8_ratio"] < .07, (group,label,"disabled shadow changed accepted lighting",diff)
                report["disabled_baseline"][f"{group}/{label}"]=diff
        if preset in ("noon","night"):
            state,on=capture(root,"neutral",label)
            off_state,off=capture(root,"neutral-off",label)
            assert state["state"]==off_state["state"]
            report["probes"][label]=check_probes(state,on,off)
    for group,aspect,preset in product(("field","battle"),ASPECTS,PRESETS):
        reference=images[group,aspect,preset,REFERENCE_API,"runtime"]
        for api,host in product(APIS,HOSTS):
            diff=compare(reference,images[group,aspect,preset,api,host])
            assert diff["mae_8bit"] < 3.5 and diff["changed_over_8_ratio"] < .07, (group,aspect,preset,api,host,diff)
            report["comparisons"][f"{group}/{aspect}/{preset}/{api}/{host}"]=diff
    report["surface_policy"]={}
    for api,host in product(APIS,HOSTS):
        label=f"16x9-noon-{api}-{host}"
        state,opaque=capture(root,"policy-opaque",label)
        _,off=capture(root,"policy-off",label)
        expected=check_probes(state,opaque,off)
        controls={"opaque":expected}
        for variant in ("caster-off","receiver-off","blend","unlit"):
            _,on=capture(root,"policy-"+variant,label)
            controls[variant]=check_probes(state,on,off,expect_shadow=False)
        _,skin=capture(root,"policy-skinned",label)
        controls["skinned"]=check_probes(state,skin,off,skin_offset=1.35)
        # The moved silhouette must move both its colour and its depth shadow;
        # an unchanged depth pose would fail the independent moved-box probes.
        _,masked=capture(root,"policy-masked",label)
        controls["masked"]=check_probes(state,masked,off,expect_shadow=None)
        mask=controls["masked"]
        assert mask["shadow_mean_reduction"] > 1.5 and mask["shadow_mean_reduction"] < expected["shadow_mean_reduction"]-2, (label,"alpha holes were lost or caster disappeared",controls)
        report["surface_policy"][label]=controls
    report["sky"]={}
    for aspect,preset,api,host in product(ASPECTS,("noon","night"),APIS,HOSTS):
        label=f"{aspect}-{preset}-{api}-{host}"
        _,on=capture(root,"sky",label)
        _,off=capture(root,"sky-off",label)
        diff=compare(on.tobytes(),off.tobytes())
        assert diff["mae_8bit"]==0 and diff["changed_over_8_ratio"]==0, (label,"shadow changed pure sky",diff)
        report["sky"][label]=diff
    (root/"directional-shadow-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print("PASS directional shadows: sun/moon probes, caster/receiver flags, alpha masks, GPU skin poses, unchanged sky/state and API/host parity")


if __name__=="__main__":
    verify(Path(sys.argv[1]),Path(sys.argv[2]) if len(sys.argv)>2 else None)
