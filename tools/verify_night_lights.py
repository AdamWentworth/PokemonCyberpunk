"""World-space local-light controls, real scene/native response and API parity."""
from project_renderers import APIS, REFERENCE_API
import json
import sys
from itertools import product
from pathlib import Path

from verify_outskirt_encounter import compare, pixels
from verify_sky_weather_geometry import APIS, ASPECTS, HOSTS, capture, point_color
from verify_sky_weather_battle import actor_region


def check_packet(packet):
    assert len(packet) == 8 and all(len(v) == 4 for v in packet), "point-light layout"
    expected = [([-1, 3.8, -1.8, 11], [22, 11, 4, 0]),
                ([-8, 4.2, 2.5, 10], [16, 8, 3, 0]),
                ([6.5, 3.3, -4, 9], [2, 10, 15, 0])]
    for index, (position, intensity) in enumerate(expected):
        for actual, reference in zip(packet[index*2], position):
            assert abs(actual-reference) < 1e-5, "fixture moved with camera/host"
        for actual, reference in zip(packet[index*2+1], intensity):
            assert abs(actual-reference) < 1e-5, "fixture color/intensity changed"
    assert packet[6] == packet[7] == [0, 0, 0, 0], "unused fixture slot leaked"


def check_probes(warm, cyan, distant):
    assert sum(warm) > 20 and warm[0] > warm[2]+10, ("warm pool missing", warm)
    assert sum(cyan) > 15 and cyan[2] > cyan[0]+10, ("cyan pool missing", cyan)
    assert max(abs(x) for x in distant) <= 2, ("finite light range missing", distant)


def check_native_local(day, on, off, name):
    body = (lambda r, g, b: r > g+3 and b > g+10 and r > 60) if name == "Espeon" else (
        lambda r, g, b: 10 < max(r, g, b) < 110)
    offsets = [i for i in range(0, len(day), 3) if body(*day[i:i+3])]
    assert len(offsets) > 20, (name, "native body evidence missing")
    lit = bytes(c for i in offsets for c in on[i:i+3])
    unlit = bytes(c for i in offsets for c in off[i:i+3])
    result = compare(lit, unlit)
    result["body_pixels"] = len(offsets)
    result["mean_gain"] = (sum(lit)-sum(unlit))/len(lit)
    assert result["mean_gain"] > .25 and result["changed_over_8_ratio"] > .02, (name, "native body ignored local lights", result)
    return result


def load(root, group, label):
    base = root/group/label
    state = json.loads(base.with_suffix(".json").read_text(encoding="utf-8-sig"))
    scene = state["battle"] if state.get("mode") == "battle" else state["exploration"]
    image = pixels(base.with_suffix(".png"), scene["viewport"])
    return state, image


def verify(root):
    report = {"controls": {}, "native": {}, "probes": {}, "comparisons": {}}
    images = {}
    for aspect, api, host in product(ASPECTS, APIS, HOSTS):
        label = f"{aspect}-night-{api}-{host}"
        field, _ = load(root, "field", label)
        battle, _ = load(root, "battle", label)
        assert field["environment"] == battle["environment"], "field/battle fixtures differ"
        check_packet(field["environment"]["point_lights"])
        for group in ("field", "battle"):
            on, a = load(root, group, label)
            off, b = load(root, group+"-off", label)
            assert on["exploration"] == off["exploration"] and on["imports"] == off["imports"], "lights changed field state/assets"
            if group == "battle":
                assert on["battle"] == off["battle"], "lights changed battle state"
            assert off["environment"]["point_lights"] == [[0]*4 for _ in range(8)], "disabled fixture leak"
            assert on["environment"]["uniforms"] == off["environment"]["uniforms"], "fixtures changed atmosphere"
            difference = compare(a, b)
            assert difference["changed_over_8_ratio"] > .01, (label, group, "no local-light response")
            report["controls"][f"{group}/{label}"] = difference
            images[group, aspect, api, host] = a
            if group == "battle":
                _, noon = load(root, group, f"{aspect}-noon-{api}-{host}")
                native = {}
                for actor in on["battle"]["actors"][:4]:
                    region_on = actor_region(a, on["width"], on["height"], on["battle"]["camera"], actor)
                    region_off = actor_region(b, on["width"], on["height"], on["battle"]["camera"], actor)
                    name = actor["display_name"]
                    if name in ("Espeon", "Umbreon", "Poochyena"):
                        region_day = actor_region(noon, on["width"], on["height"], on["battle"]["camera"], actor)
                        native[name] = check_native_local(region_day, region_on, region_off, name)
                report["native"][label] = native
        state, on = capture(root, "neutral", label)
        off_state, off = capture(root, "neutral-off", label)
        assert state["state"] == off_state["state"] and state["environment"]["uniforms"] == off_state["environment"]["uniforms"]
        check_packet(state["environment"]["point_lights"])
        gains = []
        for point in ((-2.5, 0, -1.8), (6.5, 0, -4), (2, 0, -12)):
            a, b = point_color(state, on, point), point_color(off_state, off, point)
            gains.append([x-y for x, y in zip(a, b)])
        check_probes(*gains)
        report["probes"][label] = gains
    for group, aspect in product(("field", "battle"), ASPECTS):
        reference = images[group, aspect, REFERENCE_API, "runtime"]
        for api, host in product(APIS, HOSTS):
            diff = compare(reference, images[group, aspect, api, host])
            assert diff["mae_8bit"] < 3.5 and diff["changed_over_8_ratio"] < .07, (group, aspect, api, host, diff)
            report["comparisons"][f"{group}/{aspect}/{api}/{host}"] = diff
    (root/"night-light-report.json").write_text(json.dumps(report, indent=2)+"\n")
    print("PASS night fixtures: 24 real-world pairs, 12 known-color/range controls and renderer/host parity")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
