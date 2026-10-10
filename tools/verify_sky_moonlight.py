"""Known +Z/-Z neutral faces prove a world-fixed lunar key, independently of sky."""
import json
import sys
from itertools import product
from pathlib import Path
from verify_sky_weather_geometry import APIS, ASPECTS, HOSTS, capture, point_color


def check_moonlight(front, back):
    gain=[a-b for a,b in zip(front,back)]
    assert sum(gain)>10 and gain[2]>0, ("world moonlight missing/camera-relative",front,back)
    return gain


def verify(root):
    report=[]
    for aspect,api,host in product(ASPECTS,APIS,HOSTS):
        label=f"{aspect}-night-{api}-{host}"
        first,a=capture(root,"front",label)
        second,b=capture(root,"back",label)
        assert first["environment"]==second["environment"], "camera rotated world lighting"
        e=first["environment"]
        assert max(e["sun_radiance"])==0 and e["moon_direction"][2]>.5 and min(e["moon_radiance"])>0
        colors=[]
        for state,image,side in ((first,a,1),(second,b,-1)):
            player=state["state"]["player"]
            colors.append(point_color(state,image,(player[0],1.25,player[2]+side*.9)))
        report.append({"capture":label,"front":colors[0],"back":colors[1],"gain":check_moonlight(*colors)})
    (root/"moonlight-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"PASS {len(report)} known-normal lunar pairs: world-fixed light and positive moon response")


if __name__=="__main__":
    verify(Path(sys.argv[1]))
