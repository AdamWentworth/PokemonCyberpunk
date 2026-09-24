"""Stage the temporary battle fixture from the game's SV imports and GC trainers.

The fixture currently draws glTF. This offline bridge preserves the SV mesh,
skin, and battle-idle motion while the game-owned PHLO scene renderer is built.
Derived GLBs stay in the private game depot, never in Git.
"""

import argparse
import hashlib
import io
import json
import shutil
import struct
from pathlib import Path

from PIL import Image


SPECIES = {
    "umbreon": "0197_Umbreon_SV",
    "espeon": "0196_Espeon_SV",
    "poochyena": "0261_Poochyena_SV",
}
GC_ACTORS = ("zigzagoon", "wes", "willie")
COMPONENT = {"float32": 5126, "uint16": 5123, "uint32": 5125}
TYPE = {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4", 16: "MAT4"}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class Glb:
    def __init__(self):
        self.binary = bytearray()
        self.doc = {"asset": {"version": "2.0", "generator": "PokemonCyberpunk SV battle bridge"},
                    "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [],
                    "skins": [], "animations": [], "materials": [], "textures": [],
                    "images": [], "samplers": [], "accessors": [], "bufferViews": [],
                    "buffers": [{"byteLength": 0}]}

    def blob(self, data, target=None):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        view = {"buffer": 0, "byteOffset": len(self.binary), "byteLength": len(data)}
        if target:
            view["target"] = target
        index = len(self.doc["bufferViews"])
        self.doc["bufferViews"].append(view)
        self.binary.extend(data)
        return index

    def accessor(self, data, count, components, component_type, target=None, bounds=None):
        result = {"bufferView": self.blob(data, target), "componentType": component_type,
                  "count": count, "type": TYPE[components]}
        if bounds:
            result.update(min=bounds[0], max=bounds[1])
        index = len(self.doc["accessors"])
        self.doc["accessors"].append(result)
        return index

    def section(self, payload, descriptor, target=None, bounds=None):
        begin = descriptor["offset_bytes"]
        end = begin + descriptor["byte_length"]
        assert end <= len(payload)
        return self.accessor(payload[begin:end], descriptor["element_count"],
                             descriptor["components"], COMPONENT[descriptor["component_type"]],
                             target, bounds)

    def write(self, destination):
        self.binary.extend(b"\0" * (-len(self.binary) % 4))
        self.doc["buffers"][0]["byteLength"] = len(self.binary)
        body = json.dumps(self.doc, separators=(",", ":"), ensure_ascii=True).encode()
        body += b" " * (-len(body) % 4)
        binary = bytes(self.binary)
        output = (struct.pack("<III", 0x46546C67, 2, 28 + len(body) + len(binary))
                  + struct.pack("<II", len(body), 0x4E4F534A) + body
                  + struct.pack("<II", len(binary), 0x004E4942) + binary)
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(output)


def png_for_material(root, material):
    textures = {item["role"]: item for item in material["textures"]}
    base = textures.get("BaseColorMap")
    if not base:
        return None, material["vec4_parameters"].get("BaseColorLayer1", [1, 1, 1, 1])
    image = Image.open(root / base["file"]).convert("RGBA")
    tint = material["vec4_parameters"].get("BaseColorLayer1", [1, 1, 1, 1])
    if "EyePupilMaskMap" in textures:
        mask = Image.open(root / textures["EyePupilMaskMap"]["file"]).convert("L")
        # The SV eye base is white; the eye shader provides the purple surface
        # and the mask supplies its pale pupil. Bake those two layers here.
        background = tuple(round(max(0, min(1, value)) * 255) for value in tint[:3]) + (255,)
        image = Image.composite(Image.new("RGBA", mask.size, (224, 226, 238, 255)),
                                Image.new("RGBA", mask.size, background), mask)
        tint = [1, 1, 1, 1]
    image.thumbnail((512, 512), Image.Resampling.LANCZOS)
    stream = io.BytesIO()
    image.save(stream, format="PNG")
    return stream.getvalue(), tint


def convert(model_root, stem, output, expected_source_sha):
    source = model_root / (stem + ".phmodel")
    assert sha(source) == expected_source_sha, f"SV package source differs: {source}"
    native = json.loads(source.read_text(encoding="utf-8"))
    assert native["schema"] == "phlosion-native-model-ir-v1"
    payload_path = model_root / native["payload"]["file"]
    payload = payload_path.read_bytes()
    assert hashlib.sha256(payload).hexdigest() == native["payload"]["sha256"]
    glb = Glb()
    doc = glb.doc
    for material in native["materials"]:
        pixels, tint = png_for_material(model_root, material)
        pbr = {"baseColorFactor": tint, "metallicFactor": 0,
               "roughnessFactor": max(0.6, material["runtime_translation"]["roughness_factor"])}
        if pixels:
            image_index = len(doc["images"])
            doc["images"].append({"bufferView": glb.blob(pixels), "mimeType": "image/png"})
            sampler_index = len(doc["samplers"])
            doc["samplers"].append({"magFilter": 9729, "wrapS": 10497, "wrapT": 10497})
            texture_index = len(doc["textures"])
            doc["textures"].append({"source": image_index, "sampler": sampler_index})
            pbr["baseColorTexture"] = {"index": texture_index}
        doc["materials"].append({"name": material["name"],
                                 "pbrMetallicRoughness": pbr})
    bones = native["skeleton"]["bones"]
    for bone in bones:
        doc["nodes"].append({"name": bone["name"], "translation": bone["translation"],
                             "rotation": bone["rotation"], "scale": bone["scale"]})
    roots = []
    for index, bone in enumerate(bones):
        if bone["parent"] < 0:
            roots.append(index)
        else:
            doc["nodes"][bone["parent"]].setdefault("children", []).append(index)
    assert len(roots) == 1
    inverse = b"".join(payload[b["inverse_bind"]["offset_bytes"]:
                               b["inverse_bind"]["offset_bytes"] + 64] for b in bones)
    inverse_accessor = glb.accessor(inverse, len(bones), 16, 5126)
    doc["skins"].append({"joints": list(range(len(bones))), "skeleton": roots[0],
                         "inverseBindMatrices": inverse_accessor})
    primitives = []
    for submesh in native["model"]["submeshes"]:
        attrs = {}
        for name, semantic in (("positions", "POSITION"), ("normals", "NORMAL"),
                               ("texcoords_0", "TEXCOORD_0"), ("tangents", "TANGENT"),
                               ("joints_0", "JOINTS_0"), ("weights_0", "WEIGHTS_0")):
            descriptor = submesh.get(name)
            if descriptor:
                bounds = (native["model"]["bounds_minimum"],
                          native["model"]["bounds_maximum"]) if name == "positions" else None
                attrs[semantic] = glb.section(payload, descriptor, 34962, bounds)
        primitives.append({"attributes": attrs, "indices": glb.section(payload, submesh["indices"], 34963),
                           "material": submesh["material"], "mode": 4})
    doc["meshes"].append({"name": stem, "primitives": primitives})
    mesh_node = len(doc["nodes"])
    doc["nodes"].append({"name": stem + "_mesh", "mesh": 0, "skin": 0})
    doc["scenes"][0]["nodes"] = roots + [mesh_node]
    idle = next(clip for clip in native["animations"] if clip["name"].endswith("_battlewait01_loop"))
    times = [frame / idle["frame_rate"] for frame in range(idle["frame_count"])]
    times_accessor = glb.accessor(struct.pack("<" + "f" * len(times), *times),
                                  len(times), 1, 5126, bounds=([times[0]], [times[-1]]))
    animation = {"name": idle["name"], "samplers": [], "channels": []}
    for track in idle["tracks"]:
        for property_name, gltf_name in (("translation", "translation"),
                                         ("rotation", "rotation"), ("scale", "scale")):
            if property_name not in track:
                continue
            sampler = len(animation["samplers"])
            animation["samplers"].append({"input": times_accessor,
                                          "output": glb.section(payload, track[property_name]),
                                          "interpolation": "LINEAR"})
            animation["channels"].append({"sampler": sampler,
                                          "target": {"node": track["bone"], "path": gltf_name}})
    doc["animations"].append(animation)
    glb.write(output)
    return {"kind": "sv-native-ir-battle-idle-glb-v1", "source": source.name,
            "source_sha256": sha(source), "payload_sha256": sha(payload_path),
            "output_sha256": sha(output), "idle_animation": idle["name"],
            "vertex_count": native["model"]["vertex_count"], "bone_count": len(bones)}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--game-root", type=Path, required=True)
    parser.add_argument("--gc-cast-root", type=Path, required=True)
    parser.add_argument("--output-root", type=Path, required=True)
    args = parser.parse_args()
    source_root = args.game_root / "assets/models"
    package = json.loads((args.game_root / "config/assets/pokemon_model_package.json").read_text())
    published = {variant["stem"]: variant["model_sha256"]
                 for entry in package["models"] for variant in entry["variants"]
                 if variant["appearance"] == "regular"}
    for name, stem in SPECIES.items():
        destination = args.output_root / name / "output" / (name + "_engine.glb")
        report = convert(source_root, stem, destination, published[stem])
        (destination.parent.parent / "export.json").write_text(json.dumps(report, indent=2) + "\n")
        print(name, report["output_sha256"], report["idle_animation"])
    for name in GC_ACTORS:
        source = args.gc_cast_root / name / "output" / (name + "_engine.glb")
        destination = args.output_root / name / "output" / source.name
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or sha(destination) != sha(source):
            shutil.copy2(source, destination)
        print(name, sha(destination), "Colosseum temporary")


if __name__ == "__main__":
    main()
