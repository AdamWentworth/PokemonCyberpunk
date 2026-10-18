"""World-ray celestial projection, authored size/detail and portable sky parity."""
from project_renderers import APIS, REFERENCE_API
import json
import math
import statistics
import sys
from itertools import product
from pathlib import Path
from PIL import Image

from verify_outskirt_encounter import compare
from verify_sky_weather_geometry import APIS, ASPECTS, HOSTS, capture, project


def disk_evidence(image, center, radius, body):
    x, y = center
    assert radius >= 2 and radius+5 < x < image.width-radius-5 and radius+5 < y < image.height-radius-5, "celestial probe outside view"
    inner, outer = [], []
    for py in range(math.floor(y-radius*2.2), math.ceil(y+radius*2.2)+1):
        for px in range(math.floor(x-radius*2.2), math.ceil(x+radius*2.2)+1):
            distance = math.hypot(px+.5-x, py+.5-y)
            value = sum(image.getpixel((px, py)))/3
            if distance < radius*.85:
                inner.append(value)
            elif radius*1.5 < distance < radius*2.2:
                outer.append(value)
    background = statistics.median(outer)
    # A solar disk against bright daytime scattering has little display range
    # left. The moon is measured against night, with a much larger contrast.
    contrast, peak = (5,10) if body == "sun" else (35,80)
    bright = sum(value > background+contrast for value in inner)
    assert max(inner) > background+peak and bright > len(inner)*.35, (body, "disk absent/misprojected", bright, background)
    assert statistics.mean(inner) > statistics.mean(outer)+contrast, (body, "unbounded halo or absent disk")
    if body == "moon":
        assert max(inner)-min(inner) > 35, "lunar phase/surface detail absent"
    return {"center": center, "radius_px": radius, "bright_pixels": bright,
            "disk_range": [min(inner), max(inner)], "background": background}


def star_evidence(image):
    # Sparse local peaks reject a flat/gradient night sky without relying on an
    # exact hash implementation or accepting texture noise as celestial detail.
    peaks = 0
    # The public course's diagnostic HUD occupies the bottom strip.
    for y in range(2, int(image.height*.9)-2):
        for x in range(2, image.width-2):
            value = sum(image.getpixel((x,y)))/3
            neighbours = [sum(image.getpixel((x+dx,y+dy)))/3 for dx,dy in ((-2,0),(2,0),(0,-2),(0,2))]
            peaks += value > max(neighbours)+20
    assert 10 <= peaks < image.width*image.height*.015, ("stars absent or overpowering", peaks)
    return {"local_peaks": peaks}


def verify(root):
    report = {"schema": "cyberpunk-celestial-polish-v1", "captures": {}, "comparisons": {}}
    images, environments = {}, {}
    for group, aspect, api, host in product(("sun", "moon", "stars"), ASPECTS, APIS, HOSTS):
        preset = "sunset" if group == "sun" else "night"
        label = f"{aspect}-{preset}-{api}-{host}"
        state, image = capture(root, group, label)
        assert state["api"] == api and state["host"] == host
        environment = state["environment"]
        assert len(environment["uniforms"]) == 9 and all(math.isfinite(v) for row in environment["uniforms"] for v in row)
        assert abs(environment["sun_angular_radius"]-.006975) < 1e-6
        if group == "stars":
            result = star_evidence(image)
        else:
            body = "sun" if group == "sun" else "moon"
            direction = environment[body+"_direction"]
            assert abs(sum(v*v for v in direction)-1) < 1e-5
            center = project(direction, state["state"]["camera"], image.size)
            # Body-facing fixtures put the body at view center, where angular
            # radius projects directly through the independent 45-degree FOV.
            assert abs(center[0]-image.width/2) < 2 and abs(center[1]-image.height/2) < 2
            radius = math.tan(environment[body+"_angular_radius"])*image.height/(2*math.tan(math.pi/8))
            result = disk_evidence(image, center, radius, body)
        key = group,aspect,api,host
        images[key] = image.tobytes()
        environments[key] = environment
        report["captures"][f"{group}-{label}"] = result
    for aspect,api,host in product(ASPECTS,APIS,HOSTS):
        assert environments["moon",aspect,api,host] == environments["stars",aspect,api,host], "Camera rotation moved celestial inputs"
    for group, aspect in product(("sun", "moon", "stars"), ASPECTS):
        for api,host in product(APIS,HOSTS):
            result = compare(images[group,aspect,REFERENCE_API,"runtime"], images[group,aspect,api,host])
            assert result["mae_8bit"] < 3.5 and result["changed_over_8_ratio"] < .07, (group,aspect,api,host,result)
            report["comparisons"][f"{group}-{aspect}-{api}-{host}"] = result
    (root/"celestial-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"PASS {len(images)} celestial captures: size/projection, lunar detail, stars and API/host parity")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
