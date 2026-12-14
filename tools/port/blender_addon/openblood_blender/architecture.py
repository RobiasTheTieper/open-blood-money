"""Grid floor plans, fitted openings and editable collection prefabs."""
import math

import bpy
import bmesh
from bpy.props import StringProperty
from bpy_extras import view3d_utils
from mathutils import Matrix, Vector

from . import ops_create


def draw_room(context, a, b):
    # The outer faces, including both wall thicknesses, land on the grid.
    width, length = abs(a.x-b.x)-.5, abs(a.y-b.y)-.5
    if min(width, length) < 2:
        raise ValueError("Draw at least 2.5 m on each side")
    number = sum(o.obm.role == "ROOM" for o in context.scene.objects)+1
    _, room, _ = ops_create._make_room_shell(f"Plan_{number:02d}", width, length,
                                              context.scene.obm.plan_height, (a+b)/2)
    ops_create.select_only(context, room)
    return room


class OBM_OT_plan(bpy.types.Operator):
    bl_idname = "obm.plan"
    bl_label = "Draw Room"
    bl_options = {"UNDO"}
    bl_description = "Click two opposite corners at cursor height. Use top view over a reference plan"

    def invoke(self, context, event):
        self.area = context.area
        self.region = next(r for r in self.area.regions if r.type == "WINDOW")
        self.start = self.end = None
        self.z = context.scene.cursor.location.z
        self.handle = bpy.types.SpaceView3D.draw_handler_add(self.draw_plan, (), "WINDOW", "POST_VIEW")
        self.area.header_text_set("Click first corner   •   Esc cancels")
        context.window_manager.modal_handler_add(self)
        return {"RUNNING_MODAL"}

    def draw_plan(self):
        if self.start is None or bpy.context.area != self.area:
            return
        import gpu
        from gpu_extras.batch import batch_for_shader
        a, b = self.start, self.end
        shader = gpu.shader.from_builtin("UNIFORM_COLOR")
        shader.bind()
        shader.uniform_float("color", (.15, 1, .65, 1))
        corners = [a, (a.x, b.y, a.z), b, (b.x, a.y, a.z), a]
        batch_for_shader(shader, "LINE_STRIP", {"pos": corners}).draw(shader)

    def cancel(self, context):
        bpy.types.SpaceView3D.draw_handler_remove(self.handle, "WINDOW")
        self.area.header_text_set(None)
        self.area.tag_redraw()

    def modal(self, context, event):
        if event.type in {"ESC", "RIGHTMOUSE"}:
            self.cancel(context)
            return {"CANCELLED"}
        if event.type not in {"LEFTMOUSE", "MOUSEMOVE"}:
            return {"PASS_THROUGH"}
        r, rv = self.region, self.area.spaces.active.region_3d
        xy = event.mouse_x-r.x, event.mouse_y-r.y
        if not (0 <= xy[0] < r.width and 0 <= xy[1] < r.height):
            return {"RUNNING_MODAL"}
        origin = view3d_utils.region_2d_to_origin_3d(r, rv, xy)
        ray = view3d_utils.region_2d_to_vector_3d(r, rv, xy)
        if abs(ray.z) < .001:
            return {"RUNNING_MODAL"}
        p = origin + ray*((self.z-origin.z)/ray.z)
        grid = context.scene.obm.plan_grid
        self.end = Vector((round(p.x/grid)*grid, round(p.y/grid)*grid, self.z))
        if self.start is not None:
            delta = self.end-self.start
            self.area.header_text_set(f"{abs(delta.x):.2f} × {abs(delta.y):.2f} m   •   Click opposite corner   •   Esc cancels")
            self.area.tag_redraw()
        if event.type == "LEFTMOUSE" and event.value == "PRESS":
            if self.start is None:
                self.start = self.end
            else:
                try:
                    draw_room(context, self.start, self.end)
                except ValueError as exc:
                    self.report({"WARNING"}, str(exc))
                    return {"RUNNING_MODAL"}
                self.cancel(context)
                return {"FINISHED"}
        return {"RUNNING_MODAL"}


def walls(scene, point):
    for room in scene.objects:
        shell = room.obm.room_shell
        if room.obm.role != "ROOM" or not shell or not shell.visible_get() or room.obm.room_outdoor:
            continue
        matrix = shell.matrix_world
        local = matrix.inverted_safe() @ point
        if not -.65 <= local.z < max(v.co.z for v in shell.data.vertices)-.3:
            continue
        for axis in (0, 1):
            extent = max(v[axis] for v in shell.bound_box)-.125
            span = max(v[1-axis] for v in shell.bound_box)-.25
            if abs(local[1-axis]) > span-.8:
                continue
            p = local.copy()
            p[axis] = math.copysign(extent, local[axis])
            p.z = 0
            angle = matrix.to_euler().z + (0 if axis else math.pi/2)
            yield abs(p[axis]-local[axis]), shell, matrix @ p, angle


def fit_opening(context, obj, window=False):
    context.view_layer.update()
    candidates = sorted(walls(context.scene, obj.matrix_world.translation), key=lambda row: row[0])
    if not candidates or candidates[0][0] > .8:
        return False
    _, shell, pos, angle = candidates[0]
    # Centre the frame in a shared wall and cut both shells.
    shells = [shell]
    for _, other, p, a in candidates[1:]:
        if other != shell and (p-pos).length < .31 and abs(math.sin(a-angle)) < .001:
            shells.append(other)
            pos = (pos+p)/2
            break
    if window:
        pos.z += .9
    obj.matrix_world = Matrix.Translation(pos) @ Matrix.Rotation(angle, 4, "Z") @ Matrix.Diagonal((*obj.scale, 1))
    cutter = next((c for c in obj.children if c.obm.role == "CUTTER"), None)
    if cutter:
        for host in context.scene.objects:
            for mod in list(host.modifiers):
                if mod.type == "BOOLEAN" and mod.object == cutter:
                    host.modifiers.remove(mod)
    else:
        width = max(v[0] for v in obj.bound_box)-min(v[0] for v in obj.bound_box)
        height = max(v[2] for v in obj.bound_box)-min(v[2] for v in obj.bound_box)
        mesh = ops_create._make_box_mesh("Opening", width+.015, 1.1, height+.02)
        cutter = bpy.data.objects.new("Cut "+obj.name, mesh)
        cutter.parent = obj
        cutter.location.z = -.01
        cutter.display_type = "WIRE"
        cutter.hide_render = True
        cutter.obm.role = "CUTTER"
        ops_create.link_exclusively(cutter, ops_create.ensure_collection("Openings"))
        cutter.hide_set(True)
    for host in shells:
        mod = host.modifiers.new("Opening "+obj.name, "BOOLEAN")
        mod.operation, mod.solver, mod.use_self, mod.object = "DIFFERENCE", "EXACT", True, cutter
    return True


class OBM_OT_window(bpy.types.Operator):
    bl_idname = "obm.window"
    bl_label = "Add Window"
    bl_options = {"UNDO"}

    def execute(self, context):
        bm = bmesh.new()
        for x, z, w, h in ((0,.04,1.5,.08), (0,1.36,1.5,.08), (-.71,.7,.08,1.24), (.71,.7,.08,1.24)):
            for v in bmesh.ops.create_cube(bm, size=1)["verts"]:
                v.co = (v.co.x*w+x, v.co.y*.28, v.co.z*h+z)
        mesh = bpy.data.meshes.new("Window frame")
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new("Window", mesh)
        context.collection.objects.link(obj)
        obj.location = context.scene.cursor.location
        obj.obm.role, obj["obm_window"] = "MESH", True
        if not fit_opening(context, obj, True):
            bpy.data.objects.remove(obj, do_unlink=True)
            bpy.data.meshes.remove(mesh)
            self.report({"ERROR"}, "Position the cursor within 80 cm of a room wall, away from corners")
            return {"CANCELLED"}
        ops_create.select_only(context, obj)
        return {"FINISHED"}


def include_room_parts(context, parts):
    """Keep shell, volume, manual floor mesh and fitted openings together."""
    for room in context.scene.objects:
        if room.obm.role == "ROOM" and room.obm.room_shell and (room in parts or room.obm.room_shell in parts):
            parts.update((room, room.obm.room_shell))
            parts.update(o for o in context.scene.objects if o.obm.role == "NAV" and not o.parent
                         and (o.location-room.obm.room_shell.location).length < .001 and o.name != "nav_Auto")
    for obj in list(parts):
        for mod in obj.modifiers:
            if mod.type == "BOOLEAN" and mod.object:
                parts.add(mod.object)
                if mod.object.parent:
                    parts.add(mod.object.parent)
    for obj in list(parts):
        parts.update(obj.children_recursive)


def bounds(objects):
    points = [obj.matrix_world @ Vector(v) for obj in objects for v in obj.bound_box]
    return [[fn(p[i] for p in points) for fn in (min, max)] for i in range(3)]


class OBM_OT_snap_building(bpy.types.Operator):
    bl_idname = "obm.snap_building"
    bl_label = "Snap Selection"
    bl_description = "Fit a door or window, or align selected pieces to nearby faces and grid"
    bl_options = {"UNDO"}

    def execute(self, context):
        obj = context.active_object
        if obj and len(context.selected_objects) == 1 and (obj.obm.role == "DOOR" or obj.get("obm_window")):
            if fit_opening(context, obj, bool(obj.get("obm_window"))):
                return {"FINISHED"}
            self.report({"WARNING"}, "Move closer to a room wall")
            return {"CANCELLED"}
        selection = set(context.selected_objects)
        include_room_parts(context, selection)
        pieces = [o for o in selection if o.type == "MESH" and o.obm.role in {"MESH", "NONE", "COL"}]
        if not pieces:
            return {"CANCELLED"}
        box = bounds(pieces)
        step = context.scene.obm.plan_grid
        floors = [o.obm.room_shell.matrix_world.translation.z for o in selection
                  if o.obm.role == "ROOM" and o.obm.room_shell]
        targets = [bounds([o]) for o in context.scene.objects if o not in selection and o.type == "MESH"
                   and o.visible_get() and o.obm.role in {"MESH","NONE","COL"} and o.parent not in selection]
        delta = Vector()
        for i, (low, high) in enumerate(box):
            offsets = [t[i][j]-[high,low][j] for t in targets for j in (0,1)
                       if all(t[k][0] <= box[k][1]+step and t[k][1] >= box[k][0]-step for k in range(3) if k != i)]
            if i == 2 and floors:
                low = min(floors)
            closest = min(offsets, key=abs, default=math.inf)
            delta[i] = closest if abs(closest) <= step else round(low/step)*step-low
        for o in selection:
            if o.parent not in selection and o.obm.role != "CUTTER":
                o.matrix_world = Matrix.Translation(delta) @ o.matrix_world
        return {"FINISHED"}


def duplicate(objects, collection, delta):
    copies = {o: o.copy() for o in objects}
    for obj, new in copies.items():
        collection.objects.link(new)
        if obj.data:
            new.data = obj.data.copy()
        if obj.parent in copies:
            new.parent = copies[obj.parent]
        else:
            new.parent = None
            new.matrix_world = Matrix.Translation(delta) @ obj.matrix_world
        for key in ("room_shell", "linked_target", "patrol_curve"):
            target = getattr(obj.obm, key)
            if target:
                setattr(new.obm, key, copies.get(target))
        for mod in new.modifiers:
            if mod.type == "BOOLEAN" and mod.object in copies:
                mod.object = copies[mod.object]
        if obj.obm_routine:
            new.obm_routine = obj.obm_routine.copy()
            for node in new.obm_routine.nodes:
                if node.bl_idname == "OBM_RoutineStep":
                    node.target = copies.get(node.target)
    return list(copies.values())


class OBM_OT_store_prefab(bpy.types.Operator):
    bl_idname = "obm.store_prefab"
    bl_label = "Save Selection as Prefab"
    bl_options = {"UNDO"}
    name: StringProperty(name="Name", default="Building")

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        parts = set(context.selected_objects)
        if not parts or not self.name.strip():
            self.report({"WARNING"}, "Select the rooms and contents to store")
            return {"CANCELLED"}
        include_room_parts(context, parts)
        asset = bpy.data.collections.new(self.name.strip())
        asset["obm_prefab"] = True
        duplicate(parts, asset, -context.scene.cursor.location)
        asset.asset_mark()
        asset.use_fake_user = True
        context.scene.obm_prefab = asset
        return {"FINISHED"}


class OBM_OT_place_prefab(bpy.types.Operator):
    bl_idname = "obm.place_prefab"
    bl_label = "Place Editable Copy"
    bl_options = {"UNDO"}

    def execute(self, context):
        source = context.scene.obm_prefab
        if not source or not source.get("obm_prefab"):
            return {"CANCELLED"}
        group = bpy.data.collections.new(source.name+" Copy")
        context.scene.collection.children.link(group)
        objects = duplicate(source.objects, group, context.scene.cursor.location)
        from . import interior
        interior.display_objects(objects, context.scene.obm.interior_view)
        context.view_layer.update()
        bpy.ops.object.select_all(action="DESELECT")
        for obj in objects:
            if obj.obm.role == "CUTTER":
                obj.hide_set(True)
            else:
                obj.select_set(True)
                context.view_layer.objects.active = obj
        return {"FINISHED"}


class OBM_PT_architecture(bpy.types.Panel):
    bl_label = "Architecture"
    bl_idname = "OBM_PT_architecture"
    bl_space_type = "VIEW_3D"
    bl_region_type = "UI"
    bl_category = "Open Blood Money"

    @classmethod
    def poll(cls, context):
        return context.scene.obm.mode == "CUSTOM" and context.mode == "OBJECT"

    def draw(self, context):
        layout, settings = self.layout, context.scene.obm
        row = layout.row(align=True)
        row.prop(settings, "plan_grid")
        row.prop(settings, "plan_height")
        layout.operator("obm.plan", icon="MESH_PLANE")
        layout.prop(settings, "auto_opening")
        row = layout.row(align=True)
        row.operator("obm.add_entity", text="Door").role = "DOOR"
        row.operator("obm.window", text="Window")
        layout.operator("obm.snap_building", icon="SNAP_ON")
        layout.operator("obm.regenerate_navmesh", icon="MESH_GRID")
        box = layout.box()
        box.label(text="Prefab origin at 3D cursor")
        box.operator("obm.store_prefab", icon="ASSET_MANAGER")
        box.prop(context.scene, "obm_prefab", text="")
        if context.scene.obm_prefab:
            box.operator("obm.place_prefab", icon="DUPLICATE")


_CLASSES = (OBM_OT_plan, OBM_OT_window, OBM_OT_snap_building, OBM_OT_store_prefab, OBM_OT_place_prefab, OBM_PT_architecture)


def register():
    for cls in _CLASSES:
        bpy.utils.register_class(cls)
    bpy.types.Scene.obm_prefab = bpy.props.PointerProperty(type=bpy.types.Collection,
        poll=lambda self, obj: bool(obj.get("obm_prefab")))


def unregister():
    del bpy.types.Scene.obm_prefab
    for cls in reversed(_CLASSES):
        bpy.utils.unregister_class(cls)
