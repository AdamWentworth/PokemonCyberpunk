"""Expected-content checks for W1; original visual oracles stay unchanged."""
from project_renderers import APIS, REFERENCE_API
import json
import math
import sys
from itertools import product
from pathlib import Path
from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, compare, pixels

PRESETS = ("noon", "sunset", "night")


def check_environment(environment, preset):
    assert environment["enabled"], "environment disabled"
    direction = environment["sun_direction"]
    assert all(math.isfinite(x) for x in direction)
    assert abs(sum(x*x for x in direction)-1) < 1e-5, "sun is not a world direction"
    assert 0 < environment["exposure"] <= 16 and 0 < environment["haze_density"] < .1
    radiance = environment["sun_radiance"]
    assert all(math.isfinite(x) and x >= 0 for x in radiance)
    if preset == "noon":
        assert direction[1] > .8 and radiance[0] > 2, "noon sun missing"
    elif preset == "sunset":
        assert 0 < direction[1] < .15 and radiance[0] > 3*radiance[2], "sunset is not warm/low"
    else:
        assert direction[1] < 0 and max(radiance) == 0, "night retained daylight"


def appearance(data, width, height):
    # Exclude the bottom strip used by the public course HUD.
    sky, ground = [], []
    train_rust = 0
    for y in range(height):
        for x in range(width):
            if y >= height*.9:
                continue
            offset = (y*width+x)*3
            color = tuple(data[offset:offset+3])
            r,g,b = color
            if .55*width < x < .95*width and y < .5*height:
                train_rust += r > 15 and r > g*1.07 and r > b*1.15
            if y < height*.25:
                sky.append(color)
            if height*.6 < y < height*.85:
                ground.append(color)
    def means(colors):
        return [sum(c[channel] for c in colors)/len(colors) for channel in range(3)]
    return {"sky_mean": means(sky), "ground_mean": means(ground),
            "sky_colors": len(set(sky)), "train_rust": train_rust}


def check_conditions(conditions, neutral=False):
    noon, sunset, night = [conditions[p] for p in PRESETS]
    assert noon["sky_colors"] > 100, "sky is flat/missing"
    day_luma = sum(noon["ground_mean"])
    night_luma = sum(night["ground_mean"])
    assert 15 < night_luma < day_luma*.65, "night geometry is black or daytime bright"
    warm = sunset["ground_mean"]
    if not neutral:
        assert warm[0] > warm[2]*1.12, "sunset sky and world do not agree"
    # The neutral floor is nearly perpendicular to the low sunset sun. Its
    # cool ambient fill is valid; known sun-facing normals are checked by
    # verify_sky_weather_geometry rather than a whole-floor warmth average.
    assert noon["sky_mean"] != night["sky_mean"], "sky did not change at night"


def verify(root):
    images, states, appearances = {}, {}, {}
    report = {"schema": "cyberpunk-sky-weather-w1", "captures": {}, "comparisons": {}}
    for aspect, preset, api, host in product(ASPECTS, PRESETS, APIS, HOSTS):
        label = f"{aspect}-{preset}-{api}-{host}"
        state = json.loads((root/f"{label}.json").read_text(encoding="utf-8-sig"))
        assert state["api"] == api and state["host"] == host, label
        check_environment(state["environment"], preset)
        scene = state.get("exploration", state.get("state"))
        width, height = ASPECTS[aspect]
        assert (state["width"], state["height"]) == (width, height), label
        viewport = scene["viewport"]
        data = pixels(root/f"{label}.png", viewport)
        key = (aspect, preset, api, host)
        images[key], states[key] = data, scene
        appearances[key] = appearance(data, width, height)
        if state["schema"] == "phlosion-outskirt-encounter-v1":
            assert appearances[key]["train_rust"] > 2000, (label,"Outskirt train missing")
        report["captures"][label] = appearances[key]
    for aspect, api, host in product(ASPECTS, APIS, HOSTS):
        check_conditions({p: appearances[aspect,p,api,host] for p in PRESETS},
                         neutral=states[aspect,"noon",api,host]["case"] == "walk")
        first = states[aspect,"noon",api,host]
        for preset in PRESETS[1:]:
            assert states[aspect,preset,api,host] == first, "lighting changed gameplay state"
    for aspect, preset in product(ASPECTS, PRESETS):
        reference = images[aspect,preset,REFERENCE_API,"runtime"]
        for api, host in product(APIS, HOSTS):
            result = compare(reference, images[aspect,preset,api,host])
            assert result["mae_8bit"] < 3.5 and result["changed_over_8_ratio"] < .07, (aspect,preset,api,host,result)
            report["comparisons"][f"{aspect}-{preset}-{api}-{host}"] = result
    (root/"report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"PASS {len(images)} W1 captures: coherent presets, gameplay state and API/host parity")
    return report


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
