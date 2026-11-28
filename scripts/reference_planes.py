"""Blender 5.3 native reference planes and CPU render witnesses."""
import hashlib

import bpy
import numpy as np
from mathutils import Vector


def load_image(source, entry, output, mirror=False, mask=False):
    if hashlib.sha256(source.read_bytes()).hexdigest() != entry['sha256']:
        raise ValueError(f'Source hash mismatch: {source}')
    image = bpy.data.images.load(str(source), check_existing=False)
    width, rows = image.size
    pixels = np.array(image.pixels[:], dtype=np.float32).reshape(rows, width, 4)[::-1].copy()
    original = pixels.copy()
    if mask:
        pixels[1310:, :285, 3] = 0
        pixels[1310:, 760:, 3] = 0
    if mirror:
        pixels = pixels[:, ::-1].copy()
    image.pixels[:] = pixels[::-1].ravel()
    image.filepath_raw, image.file_format = str(output / f'{source.stem}-prepared.png'), 'PNG'
    image.save()
    image.pack()
    return image, original


def image_plane(name, image, center, normal, scale, collection):
    plane = bpy.data.objects.new(name, None)
    collection.objects.link(plane)
    plane.empty_display_type, plane.data = 'IMAGE', image
    plane.location, plane.rotation_euler = center, normal.to_track_quat('Z', 'Y').to_euler()
    # Blender 5.3 calc_image_aspect normalizes by the LONGEST side:
    # github.com/blender/blender/blob/02f0899d78e3/source/blender/draw/engines/overlay/overlay_empty.hh
    plane.empty_display_size, plane.color = max(image.size) * scale, (1, 1, 1, .55)
    plane.empty_image_depth, plane.empty_image_side = 'BACK', 'FRONT'
    plane.show_empty_image_only_axis_aligned, plane.use_empty_image_alpha = True, True
    plane.show_empty_image_perspective, plane.hide_select = False, True
    return plane


def witness(plane, opacity=1):
    # Image empties do not render; use the same packed pixels and transform on a temporary emissive mesh.
    width, rows = plane.data.size
    scale = plane.empty_display_size / max(width, rows)
    rotation = plane.rotation_euler.to_matrix()
    right, up = rotation @ Vector((1, 0, 0)), rotation @ Vector((0, 1, 0))
    mesh = bpy.data.meshes.new('Witness')
    mesh.from_pydata([plane.location + right * x * width * scale + up * y * rows * scale
                      for x, y in [(-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5)]], [], [(0, 1, 2, 3)])
    uv = mesh.uv_layers.new()
    for loop, coords in zip(uv.data, [(0, 0), (1, 0), (1, 1), (0, 1)]):
        loop.uv = coords
    obj = bpy.data.objects.new('Render witness', mesh)
    bpy.context.scene.collection.objects.link(obj)
    material = bpy.data.materials.new('Witness')
    material.use_nodes = True
    nodes, links = material.node_tree.nodes, material.node_tree.links
    texture = nodes.new('ShaderNodeTexImage')
    texture.image = plane.data
    emission, transparent, mix = (nodes.new(t) for t in
                                 ['ShaderNodeEmission', 'ShaderNodeBsdfTransparent', 'ShaderNodeMixShader'])
    alpha = nodes.new('ShaderNodeMath')
    alpha.operation, alpha.inputs[1].default_value = 'MULTIPLY', opacity
    links.new(texture.outputs['Color'], emission.inputs[0])
    links.new(texture.outputs['Alpha'], alpha.inputs[0])
    links.new(alpha.outputs[0], mix.inputs[0])
    links.new(transparent.outputs[0], mix.inputs[1])
    links.new(emission.outputs[0], mix.inputs[2])
    links.new(mix.outputs[0], nodes.get('Material Output').inputs['Surface'])
    mesh.materials.append(material)
    return obj


def render_pixels(scene, path, size):
    scene.render.resolution_x, scene.render.resolution_y = size
    scene.render.filepath = str(path)
    bpy.ops.render.render(write_still=True)
    image = bpy.data.images.load(str(path), check_existing=False)
    return np.array(image.pixels[:], dtype=np.float32).reshape(size[1], size[0], 4).copy()


def save_pixels(path, array):
    image = bpy.data.images.new(path.stem, width=array.shape[1], height=array.shape[0])
    image.pixels[:] = array.astype(np.float32).ravel()
    image.filepath_raw, image.file_format = str(path), 'PNG'
    image.save()
