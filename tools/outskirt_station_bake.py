"""Blender-only portable PBR baking; no illumination is baked into textures."""
import bpy
from pathlib import Path


def select(objects):
    bpy.ops.object.select_all(action='DESELECT')
    for obj in objects:
        obj.hide_set(False)
        obj.hide_viewport = False
        obj.hide_render = False
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]


def principled(material):
    return next(n for n in material.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')


def portable_material(name, images):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    material.use_backface_culling = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = principled(material)
    textures = {}
    for role, image in images.items():
        node = nodes.new('ShaderNodeTexImage')
        node.image = image
        textures[role] = node
    links.new(textures['base'].outputs['Color'], shader.inputs['Base Color'])
    channels = nodes.new('ShaderNodeSeparateColor')
    links.new(textures['mr'].outputs['Color'], channels.inputs['Color'])
    links.new(channels.outputs['Green'], shader.inputs['Roughness'])
    links.new(channels.outputs['Blue'], shader.inputs['Metallic'])
    normal = nodes.new('ShaderNodeNormalMap')
    links.new(textures['normal'].outputs['Color'], normal.inputs['Color'])
    links.new(normal.outputs['Normal'], shader.inputs['Normal'])
    return material


def bake(objects, name, size, directory, preserve_uv=False, reuse=False):
    """Atlas selected objects, retaining original object-space procedural coordinates."""
    select(objects)
    # Baking material data needs only the targets, not the rest of the review
    # scene. Avoid re-synchronizing unrelated 4K assets for each target object.
    targets=set(objects)
    visibility=[(o,o.hide_render) for o in bpy.context.scene.objects]
    for obj,unused in visibility:
        obj.hide_render=obj not in targets
    for obj in objects:
        obj.data = obj.data.copy()
        if obj.data.uv_layers:
            obj.data.uv_layers.active.name = 'SourceUV'
        else:
            obj.data.uv_layers.new(name='SourceUV')
        if not preserve_uv:
            obj.data.uv_layers.new(name='BakeUV')
            obj.data.uv_layers.active_index = len(obj.data.uv_layers)-1
    if not preserve_uv:
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.uv.smart_project(angle_limit=1.15192, island_margin=.003, area_weight=.3)
        # Multi-object packing gives each object a non-overlapping region in one atlas.
        bpy.ops.uv.pack_islands(rotate=True, margin=.004)
        bpy.ops.object.mode_set(mode='OBJECT')
    sources = {}
    for obj in objects:
        for slot in obj.material_slots:
            original = slot.material
            if original.name not in sources:
                material = original.copy()
                material.name = name+' bake source '+original.name
                sources[original.name] = material
                if not preserve_uv:
                    nodes, links = material.node_tree.nodes, material.node_tree.links
                    uv = nodes.new('ShaderNodeUVMap')
                    uv.uv_map = 'SourceUV'
                    for node in list(nodes):
                        if node.type == 'TEX_IMAGE' and not node.inputs['Vector'].is_linked:
                            links.new(uv.outputs['UV'], node.inputs['Vector'])
                    for node in list(nodes):
                        if node.type == 'TEX_COORD':
                            for link in list(node.outputs['UV'].links):
                                links.new(uv.outputs['UV'], link.to_socket)
            slot.material = sources[original.name]
    materials = list(sources.values())
    images = {}
    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 1
    scene.render.bake.margin = 8
    scene.render.bake.use_selected_to_active = False
    for role in ('base', 'mr', 'normal'):
        path = Path(directory)/(name+'-'+role+'.png')
        if reuse and path.exists():
            image = bpy.data.images.load(str(path), check_existing=False)
            image.colorspace_settings.name = 'sRGB' if role == 'base' else 'Non-Color'
        else:
            resolution = size[role] if isinstance(size, dict) else size
            image = bpy.data.images.new(name+'-'+role, width=resolution, height=resolution, alpha=False)
            image.colorspace_settings.name = 'sRGB' if role == 'base' else 'Non-Color'
            restorations = []
            for material in materials:
                nodes, links = material.node_tree.nodes, material.node_tree.links
                target = nodes.new('ShaderNodeTexImage')
                target.image = image
                nodes.active = target
                shader = principled(material)
                output = next(n for n in nodes if n.type == 'OUTPUT_MATERIAL')
                if role != 'normal':
                    emission = nodes.new('ShaderNodeEmission')
                    if role == 'base':
                        source = shader.inputs['Base Color']
                        if source.is_linked:
                            links.new(source.links[0].from_socket, emission.inputs['Color'])
                        else:
                            emission.inputs['Color'].default_value = source.default_value
                    else:
                        combine = nodes.new('ShaderNodeCombineColor')
                        combine.inputs['Red'].default_value = 1
                        for channel, socket in [('Green','Roughness'),('Blue','Metallic')]:
                            source = shader.inputs[socket]
                            if source.is_linked:
                                links.new(source.links[0].from_socket, combine.inputs[channel])
                            else:
                                combine.inputs[channel].default_value = source.default_value
                        links.new(combine.outputs[0], emission.inputs['Color'])
                    restorations.append((material, output, shader))
                    links.new(emission.outputs[0], output.inputs['Surface'])
            print('BAKE', name, role, len(objects), size, flush=True)
            bpy.ops.object.bake(type='NORMAL' if role == 'normal' else 'EMIT', use_clear=True)
            for material, output, shader in restorations:
                material.node_tree.links.new(shader.outputs[0], output.inputs['Surface'])
            image.filepath_raw = str(path)
            image.file_format = 'PNG'
            image.save()
        images[role] = image
    result = portable_material(name, images)
    for obj in objects:
        if not preserve_uv:
            obj.data.uv_layers.remove(obj.data.uv_layers['SourceUV'])
        # The native renderer supports precisely UV0.
        while len(obj.data.uv_layers) > 1:
            obj.data.uv_layers.remove(obj.data.uv_layers[-1])
        obj.data.materials.clear()
        obj.data.materials.append(result)
        for polygon in obj.data.polygons:
            polygon.material_index = 0
    for obj,hidden in visibility:
        obj.hide_render=hidden
    return result
