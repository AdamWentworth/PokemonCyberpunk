"""Check shared field/battle atmosphere, native cast response and API/host parity."""
from project_renderers import APIS, REFERENCE_API
import argparse
import json
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import APIS, ASPECTS, HOSTS, BATTLE_IMPORTS, cast_pixels, compare, pixels, projected_point
from verify_sky_weather import PRESETS, check_environment


def actor_region(data, width, height, camera, actor):
    center = actor["position"][:]
    center[1] += actor["focus_height"]
    x, y = projected_point(width, height, camera, center)
    assert 24 <= x < width-24 and 28 <= y < height-28, actor["display_name"]
    return bytes(channel for row in range(y-28, y+29)
                 for column in range(x-24, x+25)
                 for channel in data[(row*width+column)*3:(row*width+column)*3+3])


def check_actor_response(day, night):
    difference = compare(day, night)
    assert difference["changed_over_8_ratio"] > .2, "actor retained daytime lighting"
    assert 8 < sum(night)/len(night) < sum(day)/len(day)*.75, "actor black or daytime bright"
    return difference


def check_native_response(day, night, name):
    # Select the visible body in the noon image, then measure the same pixels
    # at night. Surrounding terrain must not conceal a stuck model-review rig.
    body = (lambda r, g, b: r > g+3 and b > g+10 and r > 60) if name == "Espeon" else (
        lambda r, g, b: 10 < max(r, g, b) < 110)
    offsets = [i for i in range(0, len(day), 3) if body(*day[i:i+3])]
    assert len(offsets) > 20, (name, "native body evidence missing")
    day_mean = sum(sum(day[i:i+3]) for i in offsets)/(len(offsets)*3)
    night_mean = sum(sum(night[i:i+3]) for i in offsets)/(len(offsets)*3)
    assert night_mean < day_mean*.85, (name, "native body retained review lighting", day_mean, night_mean)
    return {"pixels": len(offsets), "noon_mean": day_mean, "night_mean": night_mean}


def verify(root, field_root=None):
    images, states = {}, {}
    report = {"captures": {}, "actor_response": {}, "native_response": {}, "comparisons": {}}
    for aspect, preset, api, host in product(ASPECTS, PRESETS, APIS, HOSTS):
        label = f"{aspect}-{preset}-{api}-{host}"
        state = json.loads((root/f"{label}.json").read_text(encoding="utf-8-sig"))
        assert state["mode"] == "battle" and state["api"] == api and state["host"] == host, label
        check_environment(state["environment"], preset)
        if field_root:
            field = json.loads((field_root/f"{label}.json").read_text(encoding="utf-8-sig"))
            assert state["environment"] == field["environment"], (label, "field/battle atmosphere differs")
        assert tuple(asset["identity"] for asset in state["imports"]) == BATTLE_IMPORTS, (label, "battle assets changed")
        battle = state["battle"]
        width, height = ASPECTS[aspect]
        assert (state["width"], state["height"]) == (width, height)
        assert [a["display_name"] for a in battle["actors"]] == [
            "Umbreon", "Espeon", "Zigzagoon", "Poochyena", "Wes", "Rider Willie"]
        assert battle["rules"]["screen"] == "command", (label, "command screen missing")
        image = pixels(root/f"{label}.png", battle["viewport"])
        key = aspect, preset, api, host
        images[key], states[key] = image, state
        # Existing cast-color evidence is meaningful under the brighter noon rig.
        if preset == "noon":
            visible = {}
            for actor in battle["actors"]:
                name = actor["display_name"]
                if name in ("Espeon", "Rider Willie"):
                    # Blue sky fill makes the authored purple body lavender;
                    # the legacy inspector's bright pink threshold is a
                    # different lighting context and remains unchanged there.
                    # Willie's pink clothing identifies him under the same fill.
                    region = actor_region(image, width, height, battle["camera"], actor)
                    color = (lambda r,g,b: r > g+3 and b > g+10 and r > 60) if name == "Espeon" else (
                        lambda r,g,b: r > g+15 and r > b+10 and r > 50)
                    visible[name] = sum(color(r,g,b) for r,g,b in zip(region[::3], region[1::3], region[2::3]))
                    assert visible[name] > (100 if name == "Espeon" else 30), (label, name, "body missing")
                else:
                    visible[name] = cast_pixels(image, width, height, battle["camera"], actor)
            report["captures"][label] = visible
    for aspect, api, host in product(ASPECTS, APIS, HOSTS):
        day_state = states[aspect,"noon",api,host]
        for preset in PRESETS[1:]:
            other = states[aspect,preset,api,host]
            assert other["battle"] == day_state["battle"], "lighting changed battle state"
            assert other["exploration"] == day_state["exploration"], "lighting changed field state"
        width, height = ASPECTS[aspect]
        for actor in day_state["battle"]["actors"]:
            regions = [actor_region(images[aspect,p,api,host], width, height,
                                    day_state["battle"]["camera"], actor) for p in ("noon", "night")]
            report["actor_response"][f"{aspect}-{api}-{host}-{actor['display_name']}"] = check_actor_response(*regions)
            if actor["display_name"] in ("Espeon", "Umbreon", "Poochyena"):
                report["native_response"][f"{aspect}-{api}-{host}-{actor['display_name']}"] = check_native_response(*regions, actor["display_name"])
    for aspect, preset in product(ASPECTS, PRESETS):
        reference = images[aspect,preset,REFERENCE_API,"runtime"]
        for api, host in product(APIS, HOSTS):
            result = compare(reference, images[aspect,preset,api,host])
            assert result["mae_8bit"] < 3.5 and result["changed_over_8_ratio"] < .07, (aspect,preset,api,host,result)
            report["comparisons"][f"{aspect}-{preset}-{api}-{host}"] = result
    (root/"battle-atmosphere-report.json").write_text(json.dumps(report,indent=2)+"\n")
    print(f"PASS {len(images)} battle captures: shared atmosphere, six actors, gameplay state and API/host parity")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("--field-root", type=Path)
    args = parser.parse_args()
    verify(args.root, args.field_root)
