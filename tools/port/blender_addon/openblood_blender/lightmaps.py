"""Cycles diffuse irradiance atlases for standalone high-detail geometry."""
from contextlib import contextmanager, ExitStack
from dataclasses import dataclass
import math

import bpy
import numpy as np

UV_NAME = "OBM Baked UV"
INDEX = ".obm_corner_id"


def _remove(collection, item):
    try:
        if item.name in collection:
            collection.remove(item, do_unlink=True)
    except ReferenceError:  # Join has already released this copy.
        pass


def _light_metals(mat):
    """Cycles finds no diffuse light on pure metal. Make half of it diffuse while baking."""
    tree = mat.node_tree
    for node in [n for n in tree.nodes if n.type == "BSDF_PRINCIPLED"]:
        metal = node.inputs["Metallic"]
        if metal.is_linked:
            limit = tree.nodes.new("ShaderNodeMath")
            limit.operation = "MINIMUM"
            limit.inputs[1].default_value = .5
            tree.links.new(metal.links[0].from_socket, limit.inputs[0])
            tree.links.new(limit.outputs[0], metal)
        else:
            metal.default_value = min(metal.default_value, .5)


@contextmanager
def lit_metals(targets):
    """Swap the metals of vertex-baked objects for copies that can show the light on them."""
    with ExitStack() as cleanup:
        copies = {}
        for obj in targets:
            for slot in obj.material_slots:
                source = slot.material
                if not source or not source.node_tree or not any(
                        n.type == "BSDF_PRINCIPLED" and (n.inputs["Metallic"].is_linked
                                                         or n.inputs["Metallic"].default_value > .5)
                        for n in source.node_tree.nodes):
                    continue
                if source not in copies:
                    copies[source] = source.copy()
                    cleanup.callback(_remove, bpy.data.materials, copies[source])
                    _light_metals(copies[source])
                cleanup.callback(setattr, slot, "material", source)
                slot.material = copies[source]
        yield


def _material(source, image):
    mat = source.copy() if source else bpy.data.materials.new("OBM Bake Source")
    if not mat.node_tree:
        mat.use_nodes = True
        mat.node_tree.nodes.get("Principled BSDF").inputs["Base Color"].default_value = mat.diffuse_color
    _light_metals(mat)
    nodes = mat.node_tree.nodes
    target = nodes.new("ShaderNodeTexImage")
    target.image = image
    nodes.active = target
    return mat


class AtlasFull(ValueError):
    """The selected islands and their padding did not fit in one page."""


@dataclass
class Page:
    targets: list
    receiver: object
    image: object
    uv: np.ndarray
    margin: int
    visibility: np.ndarray = None


@contextmanager
def prepare(context, targets, size):
    """Split overfull selections without dropping the gutters between islands."""
    with ExitStack() as stack:
        pages = []

        def fit(group):
            bpy.ops.object.select_all(action="DESELECT")
            try:
                page = stack.enter_context(atlas(context, group, size))
            except AtlasFull:
                if len(group) < 2:
                    raise
                # Keep similarly scaled scenery together so a distant backdrop
                # doesn't use up all of the texels meant for smaller objects.
                group = sorted(group, key=lambda o: max(o.dimensions))
                costs = np.cumsum([len(o.data.loops) for o in group])
                mid = min(len(group)-1, int(costs.searchsorted(costs[-1]/2)) + 1)
                fit(group[:mid])
                fit(group[mid:])
                return
            pages.append(page)

        # A non-shadow-casting sky dome must never become an occluder by
        # joining it to the static buildings.
        for shadows in (True, False):
            group = [o for o in targets if o.visible_shadow == shadows]
            if group:
                fit(group)
        for page in pages:
            page.receiver.select_set(True)
        context.view_layer.objects.active = pages[0].receiver
        yield pages


@contextmanager
def atlas(context, targets, size):
    """Use a single temporary receiver so Cycles builds the scene once per pass.

    A corner ID follows the source loops through Join and Edit Mode. The
    original meshes and material node trees stay untouched until commit.
    """
    with ExitStack() as cleanup:
        image = bpy.data.images.new("OBM Irradiance", size, size, alpha=False, float_buffer=True)
        cleanup.callback(_remove, bpy.data.images, image)
        image.colorspace_settings.name = "Non-Color"
        materials = {}
        for obj in targets:
            mesh = obj.data
            if mesh.shape_keys or (UV_NAME not in mesh.uv_layers and len(mesh.uv_layers) >= 8):
                raise ValueError(f"{obj.name} needs a static mesh and a free UV slot")
            if UV_NAME in mesh.attributes and (UV_NAME not in mesh.uv_layers or not obj.obm.lightmap):
                raise ValueError(f"Rename the existing {UV_NAME} attribute on {obj.name}")
            for slot in obj.material_slots or [None]:
                source = slot.material if slot else None
                if source not in materials:
                    mat = _material(source, image)
                    cleanup.callback(_remove, bpy.data.materials, mat)
                    materials[source] = mat
        copies = []
        offset = 0
        for obj in targets:
            mesh = obj.data.copy()
            cleanup.callback(_remove, bpy.data.meshes, mesh)
            if UV_NAME in mesh.uv_layers:
                mesh.uv_layers.remove(mesh.uv_layers[UV_NAME])
            # Use a common name for the material UV across the joined objects.
            for name in [uv.name for uv in mesh.uv_layers if not uv.active_render]:
                mesh.uv_layers.remove(mesh.uv_layers[name])
            if not mesh.uv_layers:
                mesh.uv_layers.new()
            mesh.uv_layers[0].name = "OBM Source UV"
            ids = mesh.attributes.new(INDEX, "INT", "CORNER")
            stop = offset + len(mesh.loops)
            ids.data.foreach_set("value", np.arange(offset, stop, dtype=np.int32))
            offset = stop
            if not mesh.materials:
                mesh.materials.append(materials[None])
            else:
                for i, slot in enumerate(obj.material_slots):
                    mesh.materials[i] = materials[slot.material]
            # Bake the editable cage. The same UVs follow cosmetic bevels
            # through the evaluated glTF mesh at export.
            mesh.transform(obj.matrix_world)
            copy = bpy.data.objects.new("OBM Lightmap Receiver", mesh)
            cleanup.callback(_remove, bpy.data.objects, copy)
            context.scene.collection.objects.link(copy)
            obj.select_set(False)
            cleanup.callback(setattr, obj, "hide_render", obj.hide_render)
            obj.hide_render = True
            copies.append(copy)
        context.view_layer.update()
        for copy in copies:
            copy.select_set(True)
        context.view_layer.objects.active = copies[0]
        if len(copies) > 1 and "FINISHED" not in bpy.ops.object.join():
            raise ValueError("Could not combine lightmap receivers")
        mesh = copies[0].data
        copies[0].visible_shadow = targets[0].visible_shadow
        layer = mesh.uv_layers.new(name=UV_NAME, do_init=False)
        mesh.uv_layers.active = layer
        mesh.uv_layers[0].active_render = True
        margin = max(3, size // 512)
        bpy.ops.object.mode_set(mode="EDIT")
        try:
            bpy.ops.mesh.select_all(action="SELECT")
            bpy.ops.uv.smart_project(angle_limit=math.radians(58), island_margin=0, correct_aspect=False)
            bpy.ops.uv.select_all(action="SELECT")
            bpy.ops.uv.pack_islands(rotate_method="CARDINAL", shape_method="AABB",
                                    margin_method="FRACTION", margin=margin / size)
        finally:
            bpy.ops.object.mode_set(mode="OBJECT")
        ids = np.empty(len(mesh.loops), dtype=np.int32)
        mesh.attributes[INDEX].data.foreach_get("value", ids)
        if len(ids) != offset or not np.array_equal(np.sort(ids), np.arange(offset)):
            raise ValueError("Could not match lightmap UVs to the original faces")
        coords = np.empty((len(ids), 2), dtype=np.float32)
        mesh.uv_layers[UV_NAME].uv.foreach_get("vector", coords.ravel())
        if not np.isfinite(coords).all() or coords.min() < -.001 or coords.max() > 1.001:
            raise AtlasFull(f"Lightmap UVs for {targets[0].name} exceed the atlas. Increase Atlas Size or split the mesh")
        uv = np.empty_like(coords)
        uv[ids] = coords
        context.view_layer.update()
        yield Page(targets, copies[0], image, uv, margin)


def pixels(image):
    data = np.empty((image.size[0] * image.size[1], 4), dtype=np.float32)
    image.pixels.foreach_get(data.ravel())
    if not np.isfinite(data).all():
        raise ValueError("Cycles returned non-finite lightmap pixels")
    return data


def fill(rgb, covered, size, margin):
    """Continue the light past the edges of each island.

    Filtering reads texels next to an island, and more of them in smaller
    mip levels. Anything dark there shows as streaks along the seams.
    """
    rgb = rgb.reshape(size, size, 3).copy()
    known = covered.reshape(size, size).astype(np.float32)
    rgb *= known[:, :, None]
    for _ in range(margin):
        total, weight = np.zeros_like(rgb), np.zeros_like(known)
        for y in (-1, 0, 1):
            for x in (-1, 0, 1):
                into = (slice(max(0, y), size + min(0, y)), slice(max(0, x), size + min(0, x)))
                out = (slice(max(0, -y), size + min(0, -y)), slice(max(0, -x), size + min(0, -x)))
                total[into] += rgb[out]
                weight[into] += known[out]
        new = (known == 0) & (weight > 0)
        rgb[new] = total[new] / weight[new][:, None]
        known[new] = 1
    # Wider gaps take the average of what surrounds them.
    levels = [(rgb * known[:, :, None], known)]
    while levels[-1][1].shape[0] > 1:
        colour, weight = levels[-1]
        n = weight.shape[0] // 2
        colour = colour.reshape(n, 2, n, 2, 3).sum(axis=(1, 3))
        weight = weight.reshape(n, 2, n, 2).sum(axis=(1, 3))
        levels.append((colour / np.maximum(weight, 1)[:, :, None], np.minimum(weight, 1)))
    wide = levels[-1][0]
    for colour, weight in reversed(levels[:-1]):
        wide = wide.repeat(2, axis=0).repeat(2, axis=1)
        wide = np.where(weight[:, :, None] > 0, colour, wide)
    return wide.reshape(-1, 3)


def denoise(image):
    """Run Blender's compositor denoiser on linear radiance, before packing.

    A private scene keeps the level's camera, compositor and output path
    intact. Read the float EXR back before the temporary directory closes.
    """
    import tempfile
    from pathlib import Path
    with ExitStack() as cleanup:
        tmp = cleanup.enter_context(tempfile.TemporaryDirectory())
        camera = bpy.data.cameras.new("OBM Bake Camera")
        cleanup.callback(_remove, bpy.data.cameras, camera)
        obj = bpy.data.objects.new("OBM Bake View", camera)
        cleanup.callback(_remove, bpy.data.objects, obj)
        scene = bpy.data.scenes.new("OBM Lightmap Denoise")
        cleanup.callback(_remove, bpy.data.scenes, scene)
        scene.collection.objects.link(obj)
        scene.camera = obj
        render = scene.render
        render.engine = "CYCLES"
        scene.cycles.samples = 1
        scene.cycles.use_denoising = False
        render.resolution_x, render.resolution_y = image.size
        render.resolution_percentage = 100
        render.image_settings.file_format = "OPEN_EXR"
        render.image_settings.color_depth = "32"
        render.filepath = str(Path(tmp) / "irradiance.exr")
        render.use_compositing = True
        if bpy.app.version >= (5, 0, 0):
            tree = bpy.data.node_groups.new("OBM GI Filter", "CompositorNodeTree")
            cleanup.callback(_remove, bpy.data.node_groups, tree)
            scene.compositing_node_group = tree
            tree.interface.new_socket(name="Image", in_out="OUTPUT", socket_type="NodeSocketColor")
            output = tree.nodes.new("NodeGroupOutput")
        else:
            scene.use_nodes = True
            tree = scene.node_tree
            tree.nodes.clear()
            output = tree.nodes.new("CompositorNodeComposite")
        source = tree.nodes.new("CompositorNodeImage")
        source.image = image
        op = tree.nodes.new("CompositorNodeDenoise")
        tree.links.new(source.outputs["Image"], op.inputs["Image"])
        tree.links.new(op.outputs["Image"], output.inputs[0])
        if "FINISHED" not in bpy.ops.render.render(scene=scene.name, write_still=True):
            raise ValueError("Lightmap denoising cancelled")
        result = bpy.data.images.load(render.filepath)
        cleanup.callback(_remove, bpy.data.images, result)
        return pixels(result)


def _encode(settings, page):
    image = page.image
    size = image.size[0]
    values = pixels(image)
    covered = values[:, :3].max(axis=1) > 0
    if settings.lightmap_denoise and covered.any():
        values[:, :3] = fill(values[:, :3], covered, size, page.margin)
        image.pixels.foreach_set(values.ravel())
        image.update()
        values = denoise(image)
    rgb = values[:, :3]
    if rgb.max() <= 0:
        raise ValueError("Empty GI lightmap. Check static lights, normals and UVs")
    np.maximum(rgb, 0, out=rgb)
    rgb *= settings.light_scale / 25.0
    if page.visibility is not None:
        blocked = 1 - np.clip(page.visibility, 0, 1)
        rgb *= np.square(1 - settings.bake_contact * blocked ** 1.5)
    rgb[:] = fill(rgb, covered, size, page.margin)
    rgb += np.square(np.asarray(settings.default_ambient, dtype=np.float32))
    # Square-root encode [0,4] in an 8-bit, non-colour PNG. The surface
    # shader decodes before applying albedo, specular and dynamic lighting.
    np.clip(rgb, 0, 4, out=rgb)
    np.sqrt(rgb, out=rgb)
    rgb *= .5
    values[:, 3] = 1
    packed = bpy.data.images.new("OBM GI · " + page.targets[0].name, size, size, alpha=False)
    try:
        packed.colorspace_settings.name = "Non-Color"
        packed.pixels.foreach_set(values.ravel())
        packed.update()
        packed.pack()
        if not packed.packed_file:
            raise ValueError("Could not pack the GI lightmap")
    except Exception:
        bpy.data.images.remove(packed)
        raise
    # Keep a corner sample for the solid viewport and legacy exports.
    xy = np.clip((page.uv * size).astype(np.int32), 0, size - 1)
    colors = values[xy[:, 1]*size + xy[:, 0]]
    colors[:, :3] = np.minimum(1, np.square(colors[:, :3] * 2))
    return packed, colors


def commit(settings, pages, color_name):
    # Finish every denoise and pack before replacing any existing bindings.
    results = []
    try:
        for page in pages:
            results.append(_encode(settings, page))
    except Exception:
        for image, _ in results:
            bpy.data.images.remove(image)
        raise
    for page, (packed, colors) in zip(pages, results):
        offset = 0
        for obj in page.targets:
            mesh = obj.data
            stop = offset + len(mesh.loops)
            layer = mesh.uv_layers.get(UV_NAME) or mesh.uv_layers.new(name=UV_NAME, do_init=False)
            layer.uv.foreach_set("vector", page.uv[offset:stop].ravel())
            obj.obm.lightmap = packed
            attr = mesh.color_attributes.get(color_name) or mesh.color_attributes.new(
                name=color_name, type="BYTE_COLOR", domain="CORNER")
            attr.data.foreach_set("color", colors[offset:stop].ravel())
            mesh.update()
            offset = stop


def clear(obj):
    if obj.obm.lightmap:
        obj.obm.lightmap = None
        layers = obj.data.uv_layers
        if UV_NAME in layers:
            layers.remove(layers[UV_NAME])


def embed(writer, atlases):
    """Keep a single PNG per atlas, even across many materials and objects."""
    textures = {}
    for node in writer.doc["nodes"]:
        name = node.get("name")
        if name not in atlases or "mesh" not in node:
            continue
        image, layer = atlases[name]
        primitives = writer.doc["meshes"][node["mesh"]]["primitives"]
        if layer < 0 or any(f"TEXCOORD_{layer}" not in p["attributes"] for p in primitives):
            raise ValueError(f"{name} lost its lightmap UVs. Rebuild lighting before export")
        if image not in textures:
            if not image.packed_file or not image.packed_file.data.startswith(b"\x89PNG\r\n\x1a\n"):
                raise ValueError(f"{name} needs a packed PNG lightmap. Rebuild lighting before export")
            textures[image] = writer.add_texture(image.name, *image.size, None, png=image.packed_file.data)
        node.setdefault("extras", {})["obm_lightmap"] = {"index": textures[image], "texCoord": layer}
