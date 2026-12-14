"""Textured editing view for generated custom rooms."""
from contextlib import contextmanager

import bpy

_MASK = "OBM Interior View"
_GROUP = "OBM Ceiling"


def ceiling_vertices(mesh):
    # Existing .blend files have a disconnected 30 cm slab. Wall tops
    # share the underside's height, so a Z threshold alone would cut walls.
    top = max((v.co.z for v in mesh.vertices), default=0)
    if top < 2:
        return []
    high = {v.index for v in mesh.vertices if abs(v.co.z-top) < .001}
    if len(high) != 4:
        return []
    slab = high.copy()
    for edge in mesh.edges:
        a, b = edge.vertices
        if a in high or b in high:
            slab.update((a, b))
    if len(slab) != 8 or any(abs(mesh.vertices[i].co.z-top+.3) > .001 for i in slab-high):
        return []
    if any((e.vertices[0] in slab) != (e.vertices[1] in slab) for e in mesh.edges):
        return []
    return sorted(slab)


def mask_for(obj):
    mod = obj.modifiers.get(_MASK)
    if mod and mod.type == "MASK" and mod.vertex_group == _GROUP:
        return mod
    return None


def cutaway(shell, enabled):
    mod = mask_for(shell)
    if mod:
        mod.show_viewport = enabled
    elif enabled and not shell.modifiers.get(_MASK) and not shell.vertex_groups.get(_GROUP):
        indices = ceiling_vertices(shell.data)
        if not indices:
            return
        group = shell.vertex_groups.new(name=_GROUP)
        group.add(indices, 1, "REPLACE")
        mod = shell.modifiers.new(_MASK, "MASK")
        mod.vertex_group = group.name
        mod.invert_vertex_group = True
        mod.show_render = False
        mod.show_in_editmode = False
        # Run before the door/window booleans join the wall and ceiling.
        shell.modifiers.move(len(shell.modifiers)-1, 0)


@contextmanager
def complete_shells(context):
    """Use complete geometry for export and navigation, even after errors."""
    hidden = []
    try:
        for obj in context.scene.objects:
            if obj.type != "MESH":
                continue
            mod = mask_for(obj)
            if mod and mod.show_viewport:
                hidden.append(mod)
                mod.show_viewport = False
        if hidden:
            context.view_layer.update()
        yield
    finally:
        for mod in hidden:
            mod.show_viewport = True
        if hidden:
            context.view_layer.update()


def configure(scene, space, enabled=True):
    scene.obm.interior_view = enabled
    if space and space.type == "VIEW_3D":
        shading = space.shading
        shading.type = "SOLID"
        shading.color_type = "TEXTURE"
        shading.show_xray = False
        shading.show_cavity = True
        shading.cavity_type = "WORLD"
        space.overlay.show_wireframes = False
    if enabled:
        scene.obm.show_access = False
        scene.obm.show_collision = False
    display_objects(scene.objects, enabled)


def display_objects(objects, enabled):
    for obj in objects:
        if not obj.is_editable:
            continue
        if obj.obm.role == "ROOM":
            obj.display_type = "WIRE"
            shell = obj.obm.room_shell
            if shell and shell.is_editable and shell.type == "MESH" and shell.data.is_editable:
                cutaway(shell, enabled and not obj.obm.room_outdoor and shell.obm.ignore_roof)
        elif obj.obm.role == "NAV":
            obj.display_type = "BOUNDS" if enabled else "WIRE"


class OBM_OT_interior_view(bpy.types.Operator):
    bl_idname = "obm.interior_view"
    bl_label = "Interior View"
    bl_description = "Use textured solid shading and hide generated ceilings. Shared upper floors remain visible"
    bl_options = {"UNDO"}
    enabled: bpy.props.BoolProperty(default=True, options={"SKIP_SAVE"})

    @classmethod
    def poll(cls, context):
        return context.mode == "OBJECT" and context.scene.obm.mode == "CUSTOM"

    def execute(self, context):
        configure(context.scene, context.space_data, self.enabled)
        return {"FINISHED"}


def register():
    bpy.utils.register_class(OBM_OT_interior_view)


def unregister():
    bpy.utils.unregister_class(OBM_OT_interior_view)
