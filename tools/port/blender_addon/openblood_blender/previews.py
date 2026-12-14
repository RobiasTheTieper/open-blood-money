"""Game-library references in the viewport. Never export their preview meshes."""
import bpy

from . import coords, ops_create, repo_bridge


# The same fallback appearances used by the world reader for unassigned markers.
_DEFAULTS = {
    "worker": "Characters!Civilians!Workers!LoadingYardWorkers!LoadingYardWorker_02",
    "guard": "Characters!Guards!Hacienda1stFloor!Guard_Patrol_Hallway",
    "target_don": "Characters!Special_characters!DonChilean",
    "target_agent": "Characters!Special_characters!MovieStarAgent",
    "target_son": "Characters!Special_characters!DonChileanSon",
}


def auto_enabled(context):
    from . import library
    return (context.workspace and context.workspace.name == library.NAME
            and context.scene.obm.mode == "CUSTOM" and repo_bridge.get_prefs(context).pc_install)


def _material(source, code, texture):
    import numpy as np
    name = f"OBM Preview {code} {texture}"
    existing = bpy.data.materials.get(name)
    if existing and existing.get("obm_preview"):
        return existing
    pixels = source.image(texture, 512) if texture else None
    mat = bpy.data.materials.new(name)
    mat["obm_preview"] = True
    if pixels:
        w, h, rgba = pixels
        image = bpy.data.images.new(name, w, h, alpha=True)
        data = np.frombuffer(rgba, dtype=np.uint8).reshape(h, w, 4)
        # Blender image pixels use bottom-up rows. Alpha often stores a
        # material mask, rather than opacity, in the PC diffuse texture.
        values = data[::-1].astype(np.float32) / 255.0
        values[:, :, 3] = 1.0
        image.pixels.foreach_set(values.ravel())
        image.update()
        image.pack()
        mat.use_nodes = True
        tree = mat.node_tree
        sample = tree.nodes.new("ShaderNodeTexImage")
        sample.location = (-350, 280)
        sample.image = image
        shader = next(node for node in tree.nodes if node.type == "BSDF_PRINCIPLED")
        tree.links.new(sample.outputs["Color"], shader.inputs["Base Color"])
        mat.diffuse_color = tuple(values[::8, ::8].mean(axis=(0, 1)))
    return mat


def preview_mesh(context, code, number, name, kind):
    install = repo_bridge.resolve_iso(context)
    from tools.port.editor import preview_bank
    from tools.port.scene.pc_source import PcInstall
    if not isinstance(install, PcInstall):
        raise ValueError("Choose a Steam installation in the extension preferences")
    source = preview_bank.bank(install, code)
    if source.names.get(number) != (kind, name):
        raise ValueError(f"{code}: the installed game has no {name} #{number}")
    parts = source.geometry(number)
    vertices, uv, faces, slots, materials = [], [], [], [], {}
    for texture, points, coords_uv, triangles in parts:
        base = len(vertices)
        vertices.extend(coords.glacier_to_blender(p) for p in points)
        uv.extend((u, 1.0 - v) for u, v in coords_uv)
        slot = materials.setdefault(texture, len(materials))
        for a, b, c in triangles:
            if len({a, b, c}) == 3:
                faces.append((base + c, base + b, base + a))
                slots.append(slot)
    if not faces:
        raise ValueError("No visible faces in " + name)
    mats = [_material(source, code, texture) for texture in materials]
    mesh = bpy.data.meshes.new(f"{code} {name.split('!')[-1]}")
    mesh["obm_preview"] = True
    mesh.from_pydata(vertices, [], faces)
    for mat in mats:
        mesh.materials.append(mat)
    mesh.polygons.foreach_set("material_index", slots)
    layer = mesh.uv_layers.new(name="UVMap")
    layer.data.foreach_set("uv", [v for face in faces for index in face for v in uv[index]])
    if kind in ("actor", "outfit"):
        mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    mesh.validate()
    mesh.update()
    return mesh


def replace_mesh(obj, mesh):
    previous = obj.data
    obj.data = mesh
    if previous and previous.get("obm_preview") and previous.users == 0:
        bpy.data.meshes.remove(previous)


def refresh(context, obj):
    if obj.type != "MESH" or obj.mode != "OBJECT":
        raise ValueError("Select a mesh marker in Object Mode")
    if obj.get("obm_kind"):
        mesh = preview_mesh(context, obj["obm_source"], obj["obm_geom"], obj["obm_resource"], obj["obm_kind"])
    else:
        install = repo_bridge.resolve_iso(context)
        from tools.port.editor import world_catalog
        key = {"WORKER": "worker", "GUARD": "guard"}.get(obj.obm.role, obj.obm.actor_template)
        name = _DEFAULTS.get(key, _DEFAULTS["target_don"])
        number = next(n for n, label, _ in world_catalog.entries(install, "M01")["actor"] if label == name)
        mesh = preview_mesh(context, "M01", number, name, "actor")
    replace_mesh(obj, mesh)


def restore_proxy(obj):
    if not obj.data or not obj.data.get("obm_preview"):
        return
    if obj.obm.role == "PICKUP":
        mesh = ops_create._make_box_mesh(obj.name, .42, .26, .16)
    elif obj.obm.role == "DISGUISE":
        mesh = ops_create._make_box_mesh(obj.name, .55, .4, .18)
    else:
        mesh = ops_create._make_actor_proxy_mesh(obj.name)
    mat = bpy.data.materials.get("OBM_Mat_" + obj.obm.role)
    if mat:
        mesh.materials.append(mat)
    replace_mesh(obj, mesh)


class OBM_OT_show_models(bpy.types.Operator):
    bl_idname = "obm.show_models"
    bl_label = "Preview Characters"
    bl_description = "Load the local models for visible NPCs, preserving roles and routines"
    bl_options = {"UNDO"}

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and context.scene.obm.mode == "CUSTOM"

    def execute(self, context):
        count = 0
        failures = []
        for obj in context.visible_objects:
            if obj.type != "MESH" or obj.obm.role not in ("WORKER", "TARGET", "GUARD"):
                continue
            try:
                refresh(context, obj)
                count += 1
            except Exception as exc:
                failures.append(f"{obj.name}: {exc}")
        if failures:
            self.report({"WARNING"}, failures[0])
        else:
            self.report({"INFO"}, f"Loaded {count} character previews")
        return {"FINISHED"}


def register():
    bpy.utils.register_class(OBM_OT_show_models)


def unregister():
    bpy.utils.unregister_class(OBM_OT_show_models)
