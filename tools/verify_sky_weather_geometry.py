"""Independent known-normal and sun-projection checks for the public W1 fixture."""
from project_renderers import APIS, REFERENCE_API
import json
import math
import statistics
import sys
from itertools import product
from pathlib import Path
from PIL import Image

HOSTS = ("runtime", "editor")
ASPECTS = ("16x9", "21x9")


def capture(root, group, label):
    path = root/group/label
    state = json.loads(path.with_suffix(".json").read_text(encoding="utf-8-sig"))
    scene = state["state"]
    x, y, w, h = scene["viewport"]
    image = Image.open(path.with_suffix(".png")).convert("RGB").crop((x, y, x+w, y+h))
    return state, image


def project(direction, camera, size):
    # Public fixture uses the established 45-degree vertical FOV. Derive the
    # camera basis independently from the recorded authoring yaw/pitch.
    yaw, pitch = camera["yaw"], camera["pitch"]
    forward = (-math.sin(yaw)*math.cos(pitch), -math.sin(pitch), -math.cos(yaw)*math.cos(pitch))
    right = (math.cos(yaw), 0, -math.sin(yaw))
    up = (-math.sin(yaw)*math.sin(pitch), math.cos(pitch), -math.cos(yaw)*math.sin(pitch))
    dot = lambda a, b: sum(x*y for x, y in zip(a, b))
    depth = dot(direction, forward)
    assert depth > 0, "reference probe is behind camera"
    scale = size[1]/(2*math.tan(math.radians(45)/2))
    return (size[0]/2 + scale*dot(direction, right)/depth,
            size[1]/2 - scale*dot(direction, up)/depth)


def point_color(state, image, point):
    scene = state["state"]
    eye = scene["camera"]["position"]
    x, y = project(tuple(p-e for p, e in zip(point, eye)), scene["camera"], image.size)
    x, y = round(x), round(y)
    assert 3 <= x < image.width-3 and 3 <= y < image.height-3
    colors = list(image.crop((x-2, y-2, x+3, y+3)).get_flattened_data())
    return [statistics.median(c[i] for c in colors) for i in range(3)]


def probe_color(state, image, side):
    player = state["state"]["player"]
    return point_color(state, image, (player[0]+side*.9, 1.25, player[2]))


def check_haze(near, distant, preset):
    if preset == "sunset":
        assert distant[0] >= near[0]+4 and distant[0]/distant[2] > near[0]/near[2]+.025, "warm distance haze absent"
    else:
        assert sum(distant) <= sum(near)-8, "night depth did not approach dark haze"


def verify(root):
    reports = []
    for aspect, api, host in product(ASPECTS, APIS, HOSTS):
        label = f"{aspect}-sunset-{api}-{host}"
        east, east_image = capture(root, "east", label)
        west, west_image = capture(root, "west", label)
        assert east["environment"] == west["environment"], "camera rotated the world sun"
        dark = probe_color(east, east_image, 1)
        light = probe_color(west, west_image, -1)
        assert sum(light) > sum(dark)+80, (label, "known west face did not receive sun", dark, light)
        gain = [a-b for a, b in zip(light, dark)]
        assert gain[0] > max(0, gain[2])*2+20, (label, "direct sunset contribution is not warm", gain)
        sky, image = capture(root, "sun-disk", label)
        x, y = project(sky["environment"]["sun_direction"], sky["state"]["camera"], image.size)
        # A small bright disk must occur at the independently projected sun,
        # rather than at a fixed screen location or atlas texel.
        x, y = round(x), round(y)
        patch = image.crop((x-5, y-5, x+6, y+6))
        bright = sum(r > 252 and g > 249 and b > 244 for r, g, b in patch.get_flattened_data())
        assert bright >= 5, (label, "sun disk missing/misprojected", (x, y), bright)
        ring_blue = statistics.median(image.getpixel((x+offset, y))[2] for offset in (-12, -8, 8, 12))
        assert max(c[2] for c in patch.get_flattened_data()) > ring_blue+12, (label, "disk detail absent from atmospheric halo")
        haze = {}
        for preset in ("sunset", "night"):
            state, image = capture(root, "public", f"{aspect}-{preset}-{api}-{host}")
            player = state["state"]["player"]
            near = point_color(state, image, (player[0], 1.25, player[2]+.9))
            distant = point_color(state, image, (-4, 1.25, -7.1))
            # Same neutral albedo and +Z normal, at about 6 and 18 metres.
            # This rejects missing haze independently of the recovered textures.
            check_haze(near, distant, preset)
            haze[preset] = {"near": near, "distant": distant}
        reports.append({"capture": label, "east_face": dark, "west_face": light,
                        "sun_pixel": [x, y], "sun_disk_pixels": bright, "haze": haze})
    (root/"geometry-report.json").write_text(json.dumps(reports, indent=2)+"\n")
    print(f"PASS {len(reports)} known-normal pairs, world sun projections and sunset/night haze pairs")


if __name__ == "__main__":
    verify(Path(sys.argv[1]))
