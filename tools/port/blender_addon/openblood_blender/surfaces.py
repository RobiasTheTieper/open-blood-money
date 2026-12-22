"""Browse local TEX banks. Only source identifiers cross the export boundary."""
from contextlib import contextmanager

import bpy
import bpy.utils.previews
from bpy.props import IntProperty

from . import previews, repo_bridge

_icons = None
_page = None
_SIZE = 12


@contextmanager
def references(objects):
    swaps, proxies = [], {}
    try:
        for obj in objects:
            for slot in obj.material_slots:
                mat = slot.material
                if not mat or not mat.get("obm_preview"):
                    continue
                if not mat.get("obm_texture_source"):
                    raise ValueError(f"{mat.name} is a preview. Choose a surface from Game Materials")
                if mat not in proxies:
                    plain = bpy.data.materials.new("Surface reference")
                    proxies[mat] = plain
                    for key in ("obm_texture_source", "obm_texture_id", "surface"):
                        if key in mat:
                            plain[key] = mat[key]
                swaps.append((slot, mat))
                slot.material = proxies[mat]
        yield
    finally:
        for slot, mat in reversed(swaps):
            slot.material = mat
        for mat in proxies.values():
            bpy.data.materials.remove(mat)


def bank(context):
    install = repo_bridge.resolve_iso(context)
    from tools.port.editor import preview_bank
    from tools.port.scene.pc_source import PcInstall
    if not isinstance(install, PcInstall):
        raise ValueError("Choose the installed PC game folder in Preferences")
    return preview_bank.bank(install, context.scene.obm.surface_mission)


class OBM_OT_material_page(bpy.types.Operator):
    bl_idname = "obm.material_page"
    bl_label = "Browse Game Materials"
    offset: IntProperty(default=0, options={"SKIP_SAVE"})

    def execute(self, context):
        global _page
        import numpy as np
        settings = context.scene.obm
        try:
            source = bank(context)
            from tools.port.scene import tex
            query = settings.surface_filter.strip().casefold()
            results = []
            for number, handle in sorted(source.texture_handles.items()):
                if not 0 < number < 2048:
                    continue
                rec = tex.record(source.textures, handle)
                name = rec["m_szName"] or "Texture"
                if query in f"{number} {name}".casefold():
                    results.append((number, name))
            _icons.clear()
            cells = []
            _page = (settings.surface_mission, settings.surface_filter, self.offset, len(results), cells)
            for number, name in results[self.offset:self.offset+_SIZE]:
                image = source.image(number, 96)
                if image:
                    w, h, rgba = image
                    pixels = np.frombuffer(rgba, dtype=np.uint8).reshape(h, w, 4)[::-1].astype(np.float32)/255
                    pixels[:,:,3] = 1
                    icon = _icons.new(str(number))
                    icon.image_size = w, h
                    icon.image_pixels_float = pixels.ravel()
                    cells.append((number, name, icon.icon_id))
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_OT_apply_surface(bpy.types.Operator):
    bl_idname = "obm.apply_surface"
    bl_label = "Apply to Active Material Slot"
    bl_options = {"UNDO"}
    number: IntProperty(min=1, max=2047)

    @classmethod
    def poll(cls, context):
        obj = context.active_object
        return obj and obj.type == "MESH" and obj.obm.role in {"MESH", "NONE", "DOOR"} and not obj.get("obm_asset")

    def execute(self, context):
        try:
            code = context.scene.obm.surface_mission
            source = bank(context)
            if self.number not in source.texture_handles:
                raise ValueError("Select an installed texture")
            mat = previews._material(source, code, self.number)
            mat["obm_texture_source"], mat["obm_texture_id"] = code, self.number
            obj = context.active_object
            if obj.material_slots:
                obj.active_material = mat
            else:
                obj.data.materials.append(mat)
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


class OBM_PT_materials(bpy.types.Panel):
    bl_idname = "OBM_PT_materials"
    bl_label = "Game Materials"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"
    bl_options = {"DEFAULT_CLOSED"}

    @classmethod
    def poll(cls, context):
        return context.scene.obm.mode == "CUSTOM"

    def draw(self, context):
        layout, settings = self.layout, context.scene.obm
        layout.prop(settings, "surface_mission", text="")
        layout.prop(settings, "surface_filter", icon="VIEWZOOM", text="")
        layout.operator("obm.material_page", icon="TEXTURE")
        if not _page or _page[:2] != (settings.surface_mission, settings.surface_filter):
            return
        _, _, start, total, cells = _page
        row = layout.row(align=True)
        for label, offset in (("Back", start-_SIZE), ("Next", start+_SIZE)):
            col = row.column()
            col.enabled = 0 <= offset < total
            col.operator("obm.material_page", text=label).offset = offset
        layout.label(text=f"{min(start+1,total)}–{min(start+_SIZE,total)} of {total}  ·  Active slot")
        grid = layout.grid_flow(columns=3, even_columns=True, align=True)
        for number, name, icon in cells:
            col = grid.column(align=True)
            col.template_icon(icon_value=icon, scale=3.0)
            col.operator("obm.apply_surface", text=f"{number} {name}").number = number


_CLASSES = (OBM_OT_material_page, OBM_OT_apply_surface, OBM_PT_materials)


def register():
    global _icons
    _icons = bpy.utils.previews.new()
    for cls in _CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    global _page, _icons
    _page = None
    bpy.utils.previews.remove(_icons)
    _icons = None
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)
