"""Blender: restore source rock UVs and author shared static LOD meshes."""
import argparse
import hashlib
import json
import sys
from pathlib import Path
import bpy
import bmesh
from mathutils import Matrix, Vector


def bounds(obj):
    points = [obj.matrix_world @ Vector(p) for p in obj.bound_box]
    return [[min(p[c] for p in points) for c in range(3)],
            [max(p[c] for p in points) for c in range(3)]]


def cook(source, station_manifest, output):
    source, station_manifest, output = map(Path, (source, station_manifest, output))
    output.mkdir(parents=True, exist_ok=True)
    metadata = json.loads(station_manifest.read_text())["rocks"]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    originals = {}
    for name in sorted({p["source"] for p in metadata["placements"]}):
        path = source/name
        assert hashlib.sha256(path.read_bytes()).hexdigest() == metadata["inputs"][name]
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=str(path))
        imported = set(bpy.data.objects)-before
        meshes = [o for o in imported if o.type == "MESH"]
        assert len(meshes) == 1
        obj = meshes[0]
        matrix = obj.matrix_world.copy()
        obj.parent, obj.matrix_world = None, matrix
        for other in imported-{obj}:
            bpy.data.objects.remove(other, do_unlink=True)
        if name == "sandstone_cluster.glb":
            mesh = bmesh.new()
            mesh.from_mesh(obj.data)
            bmesh.ops.remove_doubles(mesh, verts=list(mesh.verts), dist=.00001)
            unseen = set(mesh.verts)
            while unseen:
                pending, island = [unseen.pop()], []
                while pending:
                    vertex = pending.pop()
                    island.append(vertex)
                    for edge in vertex.link_edges:
                        other = edge.other_vert(vertex)
                        if other in unseen:
                            unseen.remove(other)
                            pending.append(other)
                bottom = min(v.co.z for v in island)
                for vertex in island:
                    vertex.co.z -= bottom
            mesh.to_mesh(obj.data)
            mesh.free()
        assert obj.data.uv_layers, "Source UVs are required"
        material = bpy.data.materials.get("Rock | sandstone rubble" if name == "sandstone_cluster.glb" else "Desert rock")
        if material is None:
            material = bpy.data.materials.new("Rock | sandstone rubble" if name == "sandstone_cluster.glb" else "Desert rock")
            material.use_nodes = True
            shader = next(n for n in material.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
            shader.inputs["Base Color"].default_value = (.3, .2, .1, 1)
            shader.inputs["Metallic"].default_value = 0
            shader.inputs["Roughness"].default_value = .93
        obj.data.materials.clear()
        obj.data.materials.append(material)
        originals[name] = obj
    levels = {}
    for name, obj in originals.items():
        levels[name] = [obj.data]
        for level, ratio in enumerate((.45, .15), 1):
            copy = obj.copy()
            copy.data = obj.data.copy()
            bpy.context.collection.objects.link(copy)
            bpy.ops.object.select_all(action="DESELECT")
            copy.select_set(True)
            bpy.context.view_layer.objects.active = copy
            modifier = copy.modifiers.new("Prepared static simplification", "DECIMATE")
            modifier.ratio = ratio
            modifier.use_collapse_triangulate = True
            bpy.ops.object.modifier_apply(modifier=modifier.name)
            levels[name].append(copy.data)
            bpy.data.objects.remove(copy, do_unlink=True)
    groups, audit = [], []
    for piece, record in enumerate(metadata["placements"]):
        nodes = []
        for level, mesh in enumerate(levels[record["source"]]):
            obj = bpy.data.objects.new(f"Terrain rock {piece:03d} LOD{level}", mesh)
            bpy.context.collection.objects.link(obj)
            obj.matrix_world = Matrix(record["matrix"])
            nodes.append(obj.name)
            if level == 0:
                bpy.context.view_layer.update()
                low, high = bounds(obj)
                error = max(abs(a-b) for a, b in zip(low+high, record["low"]+record["high"]))
                assert error < .002, (record["name"], error, low, high)
                audit.append(dict(name=record["name"], bounds_error=error, source=record["source"]))
        groups.append(dict(nodes=nodes, distances=[35, 85]))
    for obj in originals.values():
        bpy.data.objects.remove(obj, do_unlink=True)
    bpy.ops.export_scene.gltf(filepath=str(output/"rocks-lod.glb"), export_format="GLB",
                             export_animations=False, export_normals=True, export_tangents=True,
                             export_materials="EXPORT")
    (output/"scene-lods.json").write_text(json.dumps(dict(version=1, groups=groups), indent=2)+"\n")
    counts = {name: [sum(len(p.vertices)-2 for p in mesh.polygons) for mesh in lods] for name, lods in levels.items()}
    (output/"rocks-lod-evidence.json").write_text(json.dumps(dict(
        recipe_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
        source_manifest_sha256=hashlib.sha256(station_manifest.read_bytes()).hexdigest(),
        placements=audit, triangles=counts, collision="Original accepted collision boxes retained unchanged."),
        indent=2)+"\n")
    print(json.dumps(dict(groups=len(groups), triangles=counts)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("source", "station-manifest", "output"):
        parser.add_argument("--"+name, required=True, type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])
    cook(args.source, args.station_manifest, args.output)
