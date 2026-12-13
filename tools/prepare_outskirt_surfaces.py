"""Offline Outskirt layer authoring. Runtime consumes only the prepared package.

The layout/masks/tints are game-authored. The renderer evaluates original maps,
priority coverage and normals; this tool never bakes a combined PBR material.
Requires NumPy and Pillow; source inputs and output remain private.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import numpy as np
from PIL import Image
from outskirt_road_layout import local, HALF_WIDTH, COURT

GROUND = ("sand_loose_01_300", "sand_dry_cracked_01_300",
          "gravel_01_300", "soil_generic_sandy_01_300")
GROUND_NAME = "Ground | ochre hardpan sand and gravel"


def linear(value):
    return np.where(value <= .04045, value / 12.92, ((value + .055) / 1.055) ** 2.4)


def srgb(value):
    return np.where(value <= .0031308, value * 12.92, 1.055 * np.maximum(value, 0) ** (1/2.4) - .055)


def fnv(data):
    result = 14695981039346656037
    for value in data:
        result = ((result ^ value) * 1099511628211) & 0xffffffffffffffff
    return f"{result:016x}"


def smooth(a, b, value):
    t = np.clip((value-a)/(b-a), 0, 1)
    return t*t*(3-2*t)


def noise(x, y, scale, seed):
    x, y = x/scale, y/scale
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x-ix, y-iy
    fx, fy = fx*fx*(3-2*fx), fy*fy*(3-2*fy)
    def corner(dx, dy):
        v = np.sin((ix+dx)*127.1+(iy+dy)*311.7+seed*74.7)*43758.5453
        return v-np.floor(v)
    return ((1-fx)*corner(0, 0)+fx*corner(1, 0))*(1-fy)+((1-fx)*corner(0, 1)+fx*corner(1, 1))*fy


class Package:
    def __init__(self, output):
        self.output = Path(output)
        self.output.mkdir(parents=True, exist_ok=True)
        self.textures, self.materials, self.sources = [], [], {}
        self.cache = {}

    def read(self, path):
        path = Path(path)
        self.sources[str(path)] = hashlib.sha256(path.read_bytes()).hexdigest()
        with Image.open(path) as image:
            return np.array(image.convert("RGBA"), dtype=np.uint8)

    def texture(self, values, color=False):
        values = np.asarray(values, dtype=np.uint8)
        assert values.ndim == 3 and values.shape[2] == 4
        key = (hashlib.sha256(values.tobytes()).hexdigest(), values.shape, color)
        if key in self.cache:
            return self.cache[key]
        # Filter colour in linear space. Normal/mask/data channels remain linear.
        chunks, mips = [], []
        data = values.astype(np.float32)/255
        if color:
            data[..., :3] = linear(data[..., :3])
        while True:
            h, w = data.shape[:2]
            encoded = data.copy()
            if color:
                encoded[..., :3] = srgb(encoded[..., :3])
            chunks.append(np.rint(np.clip(encoded, 0, 1)*255).astype(np.uint8).tobytes())
            mips.append([w, h])
            if w == h == 1:
                break
            size = (max(1, w//2), max(1, h//2))
            data = np.stack([np.array(Image.fromarray(data[..., c]).resize(size, Image.Resampling.BOX))
                             for c in range(4)], axis=-1)
        payload = b"".join(chunks)
        index = len(self.textures)
        name = f"texture-{index:03d}.rgba"
        (self.output/name).write_bytes(payload)
        self.textures.append(dict(file=name, srgb=color, fnv1a64=fnv(payload), mips=mips,
                                  sha256=hashlib.sha256(payload).hexdigest()))
        self.cache[key] = index
        return index

    def constant(self, rgba, color=False):
        return self.texture(np.array([[rgba]], dtype=np.uint8), color)

    def source(self, path, color=False):
        return self.texture(self.read(path), color)

    def mask(self, coverage, tile=64, low_coverage=None):
        """Sparse high/low masks, per-tile ascending bits, retained one-pixel borders."""
        h, w, layers = coverage.shape
        assert h % (tile*2) == w % (tile*2) == 0 and 1 <= layers <= 32
        high = np.rint(np.clip(coverage, 0, 1)*255).astype(np.uint8)
        if low_coverage is None:
            low = np.rint(high.astype(np.float32).reshape(h//2, 2, w//2, 2, layers).mean(axis=(1, 3))).astype(np.uint8)
        else:
            low = np.rint(np.clip(low_coverage, 0, 1)*255).astype(np.uint8)
        ratio = w//low.shape[1]
        assert ratio in (2, 4, 8, 16) and h//low.shape[0] == ratio
        shift = int(math.log2(ratio))
        entries, tiles, cache = [], [], {}
        def get_tile(pixels):
            key = pixels.tobytes()
            if key not in cache:
                cache[key] = len(tiles)
                tiles.append(pixels)
            return cache[key]
        def grid(values, shift):
            hh, ww = values.shape[:2]
            headers = []
            for y in range(0, hh, tile):
                for x in range(0, ww, tile):
                    first, bits = len(entries), 0
                    for layer in range(layers):
                        yy = np.arange(y-1, y+tile+1) % hh
                        xx = np.arange(x-1, x+tile+1) % ww
                        block = values[yy[:, None], xx[None, :], layer]
                        if not block.any():
                            continue
                        bits |= 1 << layer
                        entries.append((get_tile(block), shift))
                    headers.append([first, bits])
            return headers
        upper, lower = grid(high, 0), grid(low, shift)
        columns = max(1, math.ceil(math.sqrt(len(tiles))))
        rows = math.ceil(len(tiles)/columns)
        atlas = np.zeros((rows*(tile+2), columns*(tile+2), 4), dtype=np.uint8)
        atlas[..., 3] = 255
        for i, block in enumerate(tiles):
            x, y = i % columns*(tile+2), i//columns*(tile+2)
            atlas[y:y+tile+2, x:x+tile+2, :3] = block[..., None]
        records = [(i % columns) | ((i//columns) << 10) | (shift << 20) | (shift << 24)
                   for i, shift in entries]
        return self.texture(atlas), dict(highResolution=[w, h], lowResolution=[low.shape[1], low.shape[0]],
                                        atlasExtent=[atlas.shape[1], atlas.shape[0]], tileSize=tile,
                                        high=upper, low=lower, records=records)

    def add(self, names, layers, coverage, terrain=False, low_coverage=None, **options):
        mask, table = self.mask(coverage, low_coverage=low_coverage)
        self.materials.append(dict(bindings=names, layers=layers, terrain=terrain,
                                   maskTexture=mask, masks=table, **options))

    def finish(self):
        document = dict(version=1, textures=self.textures, materials=self.materials)
        (self.output/"materials.json").write_text(json.dumps(document, separators=(",", ":"))+"\n")
        (self.output/"provenance.json").write_text(json.dumps(dict(
            recipe_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(), inputs=self.sources,
            authorship="Original source maps; game-authored placement, tint, coverage and layer setup.",
            texture_bytes=sum((self.output/t["file"]).stat().st_size for t in self.textures)), indent=2)+"\n")
        return document


def layer(diffuse, normal, rough, metal, micro, tint=(1, 1, 1), tile=1, normal_strength=1, specular=None):
    return dict(tintOpacity=[*map(float, tint), 1], roughnessRemap=[1, 0, 1, 0],
                metalnessRemap=[1, 0, 1, 0] if specular is None else [0, float(specular), 1, 0],
                colorMaskRemap=[0, 1, 1, 0], detail=[float(tile), float(tile)*2, 1, .2],
                microOffset=[0, 0, 0, 0], layerOffsetNormal=[0, 0, float(normal_strength), 0],
                textures=[micro, diffuse | (normal << 16), rough | (metal << 16), 0])


def tint_for(image, target):
    return linear(np.array(target))/np.maximum(linear(image[..., :3]/255).mean(axis=(0, 1)), .01)


def cook(ground, road, rocks, micro, output):
    ground, road, rocks, micro = map(Path, (ground, road, rocks, micro))
    p = Package(output)
    black = p.constant([0, 0, 0, 255])
    flat = p.constant([128, 128, 255, 255])
    neutral_micro = p.constant([128, 128, 255, 128])
    loose_micro = p.source(micro/"terrain_sand_loose_01_300_mb.dds")
    cracked_micro = p.source(micro/"terrain_sand_dry_cracked_01_300_mb.dds")
    gravel_micro = p.source(micro/"terrain_gravel_01_300_mb.dds")
    records = []
    colors = ((.625, .50, .37), (.52, .345, .235), (.47, .397, .315), (.60, .45, .31))
    for i, name in enumerate(GROUND):
        diffuse = p.read(ground/(name+"_d.png"))
        rough_name = "sand_loose_01_300" if i == 1 else name
        records.append(layer(p.texture(diffuse, True), p.source(ground/(name+"_n.png")),
                             p.source(ground/(rough_name+"_r.png")), black,
                             (loose_micro, cracked_micro, gravel_micro, loose_micro)[i],
                             tint_for(diffuse, colors[i]), tile=171,
                             normal_strength=(.42, .85, .65, .48)[i], specular=1))

    size = 1024
    x, z = np.meshgrid((np.arange(size)+.5)/size*1000-500, (np.arange(size)+.5)/size*1000-500)
    y = -z
    hard = smooth(.42, .57, noise(x, y, 5, 7)*.55+noise(x, y, 1.8, 13)*.30+noise(x, y, .53, 3)*.15)
    gravel = smooth(.51, .73, noise(x, y, 3.4, 31))*.72
    soil = smooth(.52, .75, noise(x, y, .81, 3))*.30
    coverage = np.stack((np.ones_like(x), hard, gravel, soil), axis=-1)
    # Terrain, shoulder, road and court share projection and coverage. Their
    # geometry may meet anywhere without creating a material phase/tint seam.
    # Ground masks live in the low table; only the narrow road/court consumes
    # high-resolution tiles. Missing high bits deliberately fall back to low.
    court = dict(records[3])
    court["tintOpacity"] = [float(v)*.92 for v in court["tintOpacity"][:3]]+[1]
    records.append(court)
    for name in ("asphalt_old_01_300", "asphalt_old_fractured_01_300", "asphalt_old_patches_01_300"):
        diffuse = p.read(road/(name+"_d.png"))
        records.append(layer(p.texture(diffuse, True), p.source(road/(name+"_n.png")),
            p.source(road/(name+"_r.png")), black, gravel_micro,
            tint_for(diffuse, (.27, .26, .24)), tile=171, specular=1))
    low = np.zeros((*coverage.shape[:2], len(records)), dtype=np.float32)
    low[..., :4] = coverage
    resolution = 4096
    xr, zr = np.meshgrid((np.arange(resolution, dtype=np.float32)+.5)/resolution*1000-500,
                         (np.arange(resolution, dtype=np.float32)+.5)/resolution*1000-500)
    xr, yr = local(xr, -zr)
    left, right, bottom, top = COURT
    edge = (noise(xr, yr, 2.8, 92)-.5)*.65
    edge += (noise(xr, yr, .55, 18)-.5)*.24+(noise(xr, yr, .17, 83)-.5)*.08
    road_depth = HALF_WIDTH-np.abs(yr)+edge
    asphalt = smooth(0, .8, road_depth)
    court_depth = np.minimum.reduce((xr-left, right-xr, yr-bottom, top-yr))
    court_depth += (noise(xr, yr, 1.4, 56)-.5)*.38
    high = np.zeros((resolution, resolution, len(records)), dtype=np.float32)
    # Windblown patches expose the hardpan and gravel beneath the apron.
    # Use the same weight across the terrain/turn-in seam.
    scuff = noise(xr, yr, 3.1, 73)*.57 + noise(xr, yr, 1.25, 48)*.30
    scuff += noise(xr, yr, .52, 64)*.13
    high[..., 4] = smooth(0, .9, court_depth)*(.16 + .67*smooth(.34, .68, scuff))
    del scuff
    high[..., 5] = asphalt
    high[..., 6] = smooth(.3, .7, noise(xr, yr, 4, 42))*asphalt
    high[..., 7] = smooth(.63, .83, noise(xr, yr, 2.5, 18))*asphalt
    p.add([GROUND_NAME, "Road | asphalt", "Road | shoulder", "Road | forecourt"],
          records, high, terrain=True, selectedLayers=[1, 3], low_coverage=low)
    del high, low, xr, yr, zr, asphalt, court_depth, road_depth, coverage
    constant = np.ones((128, 128, 1), dtype=np.float32)
    cliff = p.read(rocks/"cliff_rock_02_300_d.png")
    stone = layer(p.texture(cliff, True), p.source(rocks/"cliff_rock_02_300_n.png"),
                  p.constant([237, 237, 237, 255]), black, neutral_micro,
                  tint_for(cliff, (.59, .46, .33)), tile=3, normal_strength=.5)
    p.add(["Desert rock"], [stone], constant, normalYSign=-1)
    debris = p.read(rocks/"debris__color.png")
    rubble = layer(p.texture(debris, True), p.source(rocks/"debris__normal.png"),
                   p.constant([242, 242, 242, 255]), black, neutral_micro,
                   tint_for(debris, (.56, .44, .32)))
    p.add(["Rock | sandstone rubble"], [rubble], constant, normalYSign=-1)
    return p.finish()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("ground", "road", "rocks", "micro", "output"):
        parser.add_argument("--"+name, required=True, type=Path)
    args = parser.parse_args()
    result = cook(**vars(args))
    print(json.dumps(dict(materials=len(result["materials"]), textures=len(result["textures"]))))
