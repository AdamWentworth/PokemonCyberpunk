"""Prepare the accepted station geometry with source UVs and static rock LODs."""
import argparse
import copy
import hashlib
import json
import struct
from pathlib import Path
import numpy as np


def read(path):
    raw = Path(path).read_bytes()
    magic, version, length = struct.unpack_from("<III", raw)
    assert magic == 0x46546c67 and version == 2 and length == len(raw)
    size, kind = struct.unpack_from("<II", raw, 12)
    assert kind == 0x4e4f534a
    document = json.loads(raw[20:20+size])
    start = 20+size
    count, kind = struct.unpack_from("<II", raw, start)
    assert kind == 0x004e4942
    return document, bytearray(raw[start+8:start+8+count])


def write(path, j, binary):
    binary += bytes((-len(binary)) % 4)
    j["buffers"] = [dict(byteLength=len(binary))]
    text = json.dumps(j, separators=(",", ":")).encode()
    text += b" "*((-len(text)) % 4)
    raw = struct.pack("<III", 0x46546c67, 2, 28+len(text)+len(binary))
    raw += struct.pack("<II", len(text), 0x4e4f534a)+text
    raw += struct.pack("<II", len(binary), 0x004e4942)+binary
    Path(path).write_bytes(raw)
    return raw


def values(j, binary, index):
    a = j["accessors"][index]
    assert not a.get("sparse") and a["componentType"] == 5126
    v = j["bufferViews"][a["bufferView"]]
    width = {"VEC2":2, "VEC3":3, "VEC4":4}[a["type"]]
    return np.ndarray((a["count"], width), dtype="<f4", buffer=binary,
                      offset=v.get("byteOffset", 0)+a.get("byteOffset", 0),
                      strides=(v.get("byteStride", width*4), 4)).copy()


def append_uv(j, binary, coordinates):
    binary += bytes((-len(binary)) % 4)
    view = len(j["bufferViews"])
    payload = coordinates.astype("<f4").tobytes()
    j["bufferViews"].append(dict(buffer=0, byteOffset=len(binary), byteLength=len(payload), target=34962))
    binary += payload
    index = len(j["accessors"])
    j["accessors"].append(dict(bufferView=view, componentType=5126, count=len(coordinates), type="VEC2"))
    return index


def material_textures(material):
    for container in (material, material.get("pbrMetallicRoughness", {})):
        for name, value in container.items():
            if name.endswith("Texture") and isinstance(value, dict) and "index" in value:
                yield value


def compact(j, binary):
    def remap(sequence, used):
        indices = sorted(used)
        return [sequence[i] for i in indices], {old:new for new, old in enumerate(indices)}
    j["meshes"], mapping = remap(j["meshes"], {n["mesh"] for n in j["nodes"] if "mesh" in n})
    for node in j["nodes"]:
        if "mesh" in node:
            node["mesh"] = mapping[node["mesh"]]
    primitives = [p for m in j["meshes"] for p in m["primitives"]]
    j["materials"], mapping = remap(j["materials"], {p["material"] for p in primitives if "material" in p})
    for p in primitives:
        if "material" in p:
            p["material"] = mapping[p["material"]]
    roles = [t for m in j["materials"] for t in material_textures(m)]
    j["textures"], mapping = remap(j.get("textures", []), {t["index"] for t in roles})
    for t in roles:
        t["index"] = mapping[t["index"]]
    j["images"], mapping = remap(j.get("images", []), {t["source"] for t in j["textures"]})
    for t in j["textures"]:
        t["source"] = mapping[t["source"]]
    refs = [(p["attributes"], k) for p in primitives for k in p["attributes"]]
    refs += [(p, "indices") for p in primitives if "indices" in p]
    refs += [(s, "inverseBindMatrices") for s in j.get("skins", []) if "inverseBindMatrices" in s]
    refs += [(s, k) for a in j.get("animations", []) for s in a["samplers"] for k in ("input", "output")]
    assert not any(p.get("targets") for p in primitives), "Morph targets require an explicit compiler extension"
    j["accessors"], mapping = remap(j["accessors"], {container[key] for container, key in refs})
    for container, key in refs:
        container[key] = mapping[container[key]]
    refs = [(a, "bufferView") for a in j["accessors"] if "bufferView" in a]
    for a in j["accessors"]:
        if a.get("sparse"):
            refs += [(a["sparse"][name], "bufferView") for name in ("indices", "values")]
    refs += [(image, "bufferView") for image in j["images"] if "bufferView" in image]
    views, mapping = remap(j["bufferViews"], {container[key] for container, key in refs})
    out = bytearray()
    for v in views:
        assert v["buffer"] == 0
        out += bytes((-len(out)) % 4)
        offset, length = v.get("byteOffset", 0), v["byteLength"]
        v["byteOffset"] = len(out)
        out += binary[offset:offset+length]
    for container, key in refs:
        container[key] = mapping[container[key]]
    j["bufferViews"] = views
    # An empty optional array is invalid glTF. Remaining samplers may be unused,
    # but are tiny immutable metadata and have no payload/resource ownership.
    for key in ("images", "textures"):
        if not j[key]:
            del j[key]
    return out


def clear_stand_subfloor(j, binary, mesh):
    # The generated shell has a sloped remnant above the repaired apron.
    # Keep the wall returns and doorway, but let the furnished floor show.
    removed = 0
    for primitive in mesh["primitives"]:
        pos = values(j, binary, primitive["attributes"]["POSITION"])
        acc = j["accessors"][primitive["indices"]]
        view = j["bufferViews"][acc["bufferView"]]
        dtype = {5123: "<u2", 5125: "<u4"}[acc["componentType"]]
        offset = view.get("byteOffset", 0) + acc.get("byteOffset", 0)
        indices = np.frombuffer(binary, dtype=dtype, count=acc["count"], offset=offset).reshape(-1, 3)
        tri = pos[indices]
        normal = np.cross(tri[:, 1]-tri[:, 0], tri[:, 2]-tri[:, 0])
        horizontal = np.abs(normal[:, 1]) > .9*np.linalg.norm(normal, axis=1)
        inside = (np.abs(tri[:, :, 0]).max(1) < 6.75) & (np.abs(tri[:, :, 2]).max(1) < 3.9)
        old = horizontal & inside & (tri[:, :, 1].max(1) < .36)
        kept = indices[~old]
        removed += len(indices)-len(kept)
        indices[:len(kept)] = kept
        acc["count"] = kept.size
        if "min" in acc:
            acc.update(min=[int(kept.min())], max=[int(kept.max())])
    return removed


def cook(station, rocks, output):
    station, rocks, output = map(Path, (station, rocks, output))
    output.mkdir(parents=True, exist_ok=True)
    j, binary = read(station/"station.glb")
    shell = next(n for n in j["nodes"] if n.get("name") == "Generated shell | preserved topology")
    removed = clear_stand_subfloor(j, binary, j["meshes"][shell["mesh"]])
    layers = json.loads((output/"layered-materials/materials.json").read_text())
    replaced = {name for m in layers["materials"] for name in m["bindings"]}
    # Road paint remains a distinct authored surface; it must not inherit the
    # asphalt/sand layer blend just because the former bake reused its material.
    paint = len(j["materials"])
    j["materials"].append(dict(name="Road | faded ochre paint",
        pbrMetallicRoughness=dict(baseColorFactor=[.50, .32, .10, 1], metallicFactor=0, roughnessFactor=.85)))
    for node in j["nodes"]:
        name = node.get("name", "")
        if name in ("Terrain | desert rock clusters", "Terrain | sandstone rubble clusters"):
            del node["mesh"]
            continue
        if "mesh" not in node:
            continue
        for p in j["meshes"][node["mesh"]]["primitives"]:
            material = j["materials"][p["material"]]
            if name == "Terrain | faded road markings":
                p["material"] = paint
                p["attributes"].pop("COLOR_0", None)
            elif material["name"] in replaced:
                assert not any(k in node for k in ("matrix", "translation", "rotation", "scale")), name
                position = values(j, binary, p["attributes"]["POSITION"])
                uv = np.column_stack(((position[:, 0]+500)/1000, (500-position[:, 2])/1000))
                p["attributes"]["TEXCOORD_0"] = append_uv(j, binary, uv)
                p["attributes"].pop("TANGENT", None)  # Reconstruct from the new UV basis.
    rock, rock_bytes = read(rocks/"rocks-lod.glb")
    assert not rock.get("skins") and not rock.get("animations")
    binary += bytes((-len(binary)) % 4)
    offset = len(binary)
    binary += rock_bytes
    views, accessors, meshes, nodes = (len(j[k]) for k in ("bufferViews", "accessors", "meshes", "nodes"))
    for v in rock["bufferViews"]:
        v["byteOffset"] = v.get("byteOffset", 0)+offset
    j["bufferViews"].extend(rock["bufferViews"])
    for a in rock["accessors"]:
        a["bufferView"] += views
    j["accessors"].extend(rock["accessors"])
    materials = {m["name"]:i for i, m in enumerate(j["materials"])}
    for m in rock["meshes"]:
        for p in m["primitives"]:
            # The layered runtime consumes source UV0. Blender also exports
            # an unused secondary authoring UV set; do not publish it as an
            # unsupported runtime vertex contract.
            p["attributes"].pop("TEXCOORD_1", None)
            p["attributes"].pop("COLOR_1", None)
            p["attributes"] = {k:v+accessors for k, v in p["attributes"].items()}
            p["indices"] += accessors
            p["material"] = materials[rock["materials"][p["material"]]["name"]]
    j["meshes"].extend(rock["meshes"])
    for n in rock["nodes"]:
        if "mesh" in n:
            n["mesh"] += meshes
        if "children" in n:
            n["children"] = [i+nodes for i in n["children"]]
    j["nodes"].extend(rock["nodes"])
    j["scenes"][j.get("scene", 0)]["nodes"].extend(i+nodes for i in rock["scenes"][rock.get("scene", 0)]["nodes"])
    for m in j["materials"]:
        if m["name"] in replaced:
            # Remove the retired baked textures from the published GLB itself.
            # Actual layer tables and source maps live in the prepared package.
            name = m["name"]
            m.clear()
            m.update(name=name, pbrMetallicRoughness=dict(metallicFactor=0, roughnessFactor=.93))
    binary = compact(j, binary)
    raw = write(output/"station.glb", j, binary)
    identity = 1469598103934665603  # Existing engine scene-content identity.
    for b in raw:
        identity = ((identity ^ b)*1099511628211) & 0xffffffffffffffff
    digest = hashlib.sha256(raw).hexdigest()
    profile = json.loads((station/"profile.json").read_text())
    profile.update(geometry_sha256=digest, geometry_identity=f"{identity:016x}",
                   layered_material_package="layered-materials/materials.json", static_lod_package="scene-lods.json")
    (output/"profile.json").write_text(json.dumps(profile, indent=2)+"\n")
    (output/"scene-lods.json").write_bytes((rocks/"scene-lods.json").read_bytes())
    for name in ("encounter.json", "fixtures.json"):
        (output/name).write_bytes((station/name).read_bytes())
    metadata = json.loads((station/"manifest.json").read_text())
    metadata.update(geometry_sha256=digest, geometry_identity=f"{identity:016x}", geometry_bytes=len(raw), mesh_count=len(j["meshes"]))
    metadata["surface_preparation"] = dict(recipe_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        original_station_sha256=hashlib.sha256((station/"station.glb").read_bytes()).hexdigest(),
        lod_sha256=hashlib.sha256((rocks/"rocks-lod.glb").read_bytes()).hexdigest(),
        original_collision_preserved=True, source_uvs_restored=True, retired_subfloor_triangles=removed)
    provenance = json.loads((output/"layered-materials/provenance.json").read_text())
    metadata["surface_preparation"]["inputs"] = provenance["inputs"]
    metadata["surface_preparation"]["mask_layout"] = "shared terrain/road/court, sparse high/low layer tables"
    for name in ("prepare_outskirt_surfaces.py", "prepare_outskirt_static_lods.py",
                 "prepare_outskirt_geometry.py", "Prepare-Outskirt-Surfaces.ps1"):
        metadata.setdefault("recipes", {})[name] = hashlib.sha256((Path(__file__).parent/name).read_bytes()).hexdigest()
    outputs = ["station.glb", "profile.json", "encounter.json", "fixtures.json", "scene-lods.json",
               "layered-materials/materials.json", "layered-materials/provenance.json"]
    outputs += ["layered-materials/"+texture["file"] for texture in layers["textures"]]
    metadata["outputs"] = {name:hashlib.sha256((output/name).read_bytes()).hexdigest() for name in outputs}
    (output/"manifest.json").write_text(json.dumps(metadata, indent=2)+"\n")
    print(json.dumps(dict(bytes=len(raw), meshes=len(j["meshes"]), nodes=len(j["nodes"]), sha256=digest)))


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("station", "rocks", "output"):
        p.add_argument("--"+name, required=True, type=Path)
    cook(**vars(p.parse_args()))
