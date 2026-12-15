"""Bake Cycles lighting into standalone world lightmaps or corner colours."""
from contextlib import contextmanager, ExitStack

import bpy
import numpy as np

from . import interior, lightmaps

LAYER = "OBM Baked Light"


def pose(obj):
    from hashlib import sha256
    data = np.empty((len(obj.data.vertices),3), dtype=np.float32)
    obj.data.vertices.foreach_get("co", data.ravel())
    return sha256(data.tobytes() + np.asarray(obj.matrix_world, dtype=np.float32).tobytes()).hexdigest()


def visible_geometry(obj):
    return (obj.type == "MESH" and obj.obm.role in {"MESH", "NONE"}
            and obj.name != "OBM_Scale_Agent47" and not obj.get("obm_asset")
            and not obj.get("obm_library_drop") and not obj.data.get("obm_preview")
            and obj.visible_get())


def surfaces(context):
    return (obj for obj in context.view_layer.objects if visible_geometry(obj) and obj.data.polygons)


def has_bake(obj):
    return obj.type == "MESH" and LAYER in obj.data.color_attributes


@contextmanager
def export_layers(objects):
    # glTF's ACTIVE option reads the *render* colour, even when the viewport
    # displays a different attribute. Keep the artist's choice outside export.
    saved = {}
    try:
        for obj in objects:
            if has_bake(obj) and obj.data not in saved:
                colors = obj.data.color_attributes
                saved[obj.data] = colors.render_color_index
                colors.render_color_index = colors.find(LAYER)
        yield
    finally:
        for mesh, index in saved.items():
            if index >= 0:
                mesh.color_attributes.render_color_index = index


@contextmanager
def bake_setup(context, targets, geometry):
    scene = context.scene
    selected = list(context.selected_objects)
    active = context.view_layer.objects.active
    hidden = []
    render = scene.render
    engine = render.engine
    samples = scene.cycles.samples
    bounces = scene.cycles.diffuse_bounces, scene.cycles.max_bounces
    persistent = render.use_persistent_data
    try:
        render.engine = "CYCLES"
        scene.cycles.samples = scene.obm.bake_samples
        scene.cycles.diffuse_bounces = scene.obm.bake_bounces
        scene.cycles.max_bounces = max(scene.cycles.max_bounces, scene.obm.bake_bounces)
        render.use_persistent_data = True
        # Unselected scenery casts shadows. No room boxes, navigation,
        # moving doors, switchable lights or actor previews in the bake.
        for obj in scene.objects:
            lamp = (obj.type == "LIGHT" and obj.obm.role in {"NONE", "LIGHT"}
                    and not obj.obm.light_dynamic and obj.visible_get())
            if not obj.hide_render and obj not in geometry and not lamp and obj.type != "CAMERA":
                hidden.append(obj)
                obj.hide_render = True
        for obj in selected:
            obj.select_set(False)
        for obj in targets:
            obj.select_set(True)
        context.view_layer.objects.active = targets[0]
        with interior.complete_shells(context):
            context.view_layer.update()
            yield
    finally:
        for obj in hidden:
            obj.hide_render = False
        for obj in targets:
            obj.select_set(False)
        for obj in selected:
            obj.select_set(True)
        context.view_layer.objects.active = active
        render.use_persistent_data = persistent
        scene.cycles.samples = samples
        scene.cycles.diffuse_bounces, scene.cycles.max_bounces = bounces
        render.engine = engine


@contextmanager
def scratch_layer(mesh):
    colors = mesh.color_attributes
    active = colors.active_color.name if colors.active_color else None
    render = colors[colors.render_color_index].name if 0 <= colors.render_color_index < len(colors) else None
    layer = colors.new(name="OBM Bake Temp", type="FLOAT_COLOR", domain="CORNER")
    name = layer.name
    colors.active_color = layer
    try:
        yield name
    finally:
        colors.remove(colors[name])
        if active and active in colors:
            colors.active_color = colors[active]
        if render and render in colors:
            colors.render_color_index = colors.find(render)
        elif colors.render_color_index < 0 and LAYER in colors:
            colors.render_color_index = colors.find(LAYER)


def read_pass(mesh, name):
    data = mesh.color_attributes[name].data
    values = np.empty((len(data), 4), dtype=np.float32)
    data.foreach_get("color", values.ravel())
    if not np.isfinite(values[:, :3]).all():
        raise ValueError(f"{mesh.name} contains non-finite baked colours")
    return values


def finish_bake(settings, layers, visibility):
    # Cycles returns linear irradiance, potentially far above white. Roll
    # highlights into the GLB's normalized range before quantizing. Diffuse
    # colour and emission are applied separately by the game.
    fill = np.square(np.asarray(settings.default_ambient, dtype=np.float32))
    gain = settings.light_scale / 25.0
    results = {}
    for mesh, name in layers.items():
        values = read_pass(mesh, name)
        rgb = values[:, :3]
        rgb[:] = 1 - 1 / (1 + gain * np.maximum(rgb, 0))
        if visibility:
            # Keep open faces bright and concentrate the effect in creases.
            # Square the multiplier because the port takes sqrt(COLOR_0).
            blocked = 1 - np.clip(visibility[mesh], 0, 1)
            rgb *= np.square(1 - settings.bake_contact * blocked ** 1.5)
        # Preserve the artist's ambient floor even inside recessed trim.
        # Cycles has already shadowed the direct and indirect passes.
        rgb[:] = fill + (1 - fill) * rgb
        values[:, 3] = 1
        results[mesh] = values
    for mesh, values in results.items():
        colors = mesh.color_attributes
        layer = colors.get(LAYER) or colors.new(name=LAYER, type="BYTE_COLOR", domain="CORNER")
        layer.data.foreach_set("color", values.ravel())
        mesh.update()


def check_mesh_owners(targets):
    # Blender 5.3 can retain an extra ID user after glTF export. Only
    # another object using this mesh would share the baked colours.
    owners = {obj.data: obj for obj in targets}
    for obj in bpy.data.objects:
        if obj.type == "MESH" and obj.data in owners and owners[obj.data] != obj:
            raise ValueError(f"{owners[obj.data].name} shares its mesh with {obj.name}. "
                             "Use Object > Relations > Make Single User")
    for mesh, obj in owners.items():
        if not mesh.is_editable:
            raise ValueError(f"{obj.name} needs local, editable mesh data")


def validate(targets):
    if not targets:
        raise ValueError("Choose visible static scenery in Object Mode")
    check_mesh_owners(targets)
    for obj in targets:
        if obj.hide_render or obj.hide_select:
            raise ValueError(f"Enable rendering and selection for {obj.name} before baking")
        layer = obj.data.attributes.get(LAYER)
        if layer and (layer.domain != "CORNER" or layer.data_type != "BYTE_COLOR"):
            raise ValueError(f"Rename the existing {LAYER} attribute on {obj.name}")


class OBM_OT_bake_lighting(bpy.types.Operator):
    bl_idname = "obm.bake_lighting"
    bl_label = "Bake Lighting"
    bl_description = "Use Cycles to bake static light and shadows into the level. Visible scenery casts shadows"
    bl_options = {"UNDO", "BLOCKING"}

    selected_only: bpy.props.BoolProperty(name="Selected Only", default=False)

    @classmethod
    def poll(cls, context):
        return (context.mode == "OBJECT" and context.scene.obm.mode == "CUSTOM"
                and not bpy.app.is_job_running("OBJECT_BAKE"))

    def invoke(self, context, event):
        return self.start(context, True)

    def execute(self, context):
        return self.start(context, False)

    def start(self, context, interactive):
        self.stack = ExitStack()
        try:
            geometry = list(surfaces(context))
            targets = [o for o in geometry if not o.obm.source_mesh and (not self.selected_only or o.select_get())]
            validate(targets)
            self.stack.enter_context(bake_setup(context, targets, set(geometry)))
            self.targets = targets
            settings = context.scene.obm
            self.pages = None
            if settings.detailed_surfaces and settings.bake_method == "LIGHTMAP":
                self.pages = self.stack.enter_context(lightmaps.prepare(context, targets, int(settings.lightmap_size)))
            else:
                self.layers = {o.data: self.stack.enter_context(scratch_layer(o.data)) for o in targets}
            self.visibility = None
            self.occlusion = bool(context.scene.obm.bake_contact)
            self.interactive = interactive
            if self.occlusion and context.scene.world:
                light = context.scene.world.light_settings
                self.stack.callback(setattr, light, "distance", light.distance)
                light.distance = context.scene.obm.bake_distance
            if interactive:
                self.done = False

                def complete(*args):
                    self.done = True

                bpy.app.handlers.object_bake_complete.append(complete)
                self.stack.callback(bpy.app.handlers.object_bake_complete.remove, complete)
            result = self.run_pass(context)
            if "RUNNING_MODAL" in result:
                wm = context.window_manager
                self.timer = wm.event_timer_add(.2, window=context.window)
                self.stack.callback(wm.event_timer_remove, self.timer)
                wm.modal_handler_add(self)
                return {"RUNNING_MODAL"}
        except Exception as exc:
            self.stack.close()
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        return self.advance(context, "FINISHED" in result)

    def run_pass(self, context):
        self.done = False
        passes = {"DIRECT", "INDIRECT"} if context.scene.obm.bake_indirect else {"DIRECT"}
        options = {"type": "AO"} if self.occlusion else {"type": "DIFFUSE", "pass_filter": passes}
        if self.pages:
            options.update(target="IMAGE_TEXTURES", uv_layer=lightmaps.UV_NAME,
                           margin=self.pages[0].margin, margin_type="EXTEND")
        else:
            options.update(target="VERTEX_COLORS")
        return bpy.ops.object.bake("INVOKE_DEFAULT" if self.interactive else "EXEC_DEFAULT",
                                   use_selected_to_active=False, use_clear=True, **options)

    def modal(self, context, event):
        if event.type == "TIMER" and not bpy.app.is_job_running("OBJECT_BAKE"):
            return self.advance(context, self.done)
        return {"PASS_THROUGH"} if event.type in {"ESC", "TIMER"} else {"RUNNING_MODAL"}

    def cancel(self, context):
        self.stack.close()

    def advance(self, context, success):
        try:
            if success and self.occlusion:
                if self.pages:
                    for page in self.pages:
                        page.visibility = lightmaps.pixels(page.image)[:, :1].copy()
                else:
                    self.visibility = {mesh: read_pass(mesh, name)[:, :1].copy() for mesh, name in self.layers.items()}
                self.occlusion = False
                result = self.run_pass(context)
                if "RUNNING_MODAL" in result:
                    return {"RUNNING_MODAL"}
                success = "FINISHED" in result
            with self.stack:
                if not success:
                    self.report({"WARNING"}, "Bake cancelled. Previous lighting retained")
                    return {"CANCELLED"}
                if self.pages:
                    lightmaps.commit(context.scene.obm, self.pages, LAYER)
                else:
                    finish_bake(context.scene.obm, self.layers, self.visibility)
                    for o in self.targets:
                        lightmaps.clear(o)
            for o in self.targets:
                o["obm_bake_pose"] = pose(o)
        except Exception as exc:
            self.stack.close()
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        self.report({"INFO"}, f"Baked lighting on {len(self.targets)} meshes")
        return {"FINISHED"}


def previewing(space):
    return (space.type == "VIEW_3D" and space.shading.type == "SOLID"
            and space.shading.color_type == "VERTEX" and space.shading.light == "FLAT")


class OBM_OT_preview_lighting(bpy.types.Operator):
    bl_idname = "obm.preview_lighting"
    bl_label = "View Baked Lighting"
    bl_description = "Switch between the light values alone and textured solid shading"

    @classmethod
    def poll(cls, context):
        return bool(context.space_data and context.space_data.type == "VIEW_3D"
                    and OBM_OT_bake_lighting.poll(context))

    def execute(self, context):
        show = not previewing(context.space_data)
        if show:
            for obj in surfaces(context):
                if has_bake(obj):
                    colors = obj.data.color_attributes
                    colors.active_color = colors[LAYER]
        shading = context.space_data.shading
        shading.type = "SOLID"
        shading.color_type = "VERTEX" if show else "TEXTURE"
        shading.light = "FLAT" if show else "STUDIO"
        shading.show_cavity = not show
        return {"FINISHED"}


class OBM_OT_clear_lighting(bpy.types.Operator):
    bl_idname = "obm.clear_lighting"
    bl_label = "Clear Baked Lighting"
    bl_description = "Remove only the plugin's lighting layer and return to in-game lighting"
    bl_options = {"UNDO"}

    selected_only: bpy.props.BoolProperty(name="Selected Only", default=True)

    @classmethod
    def poll(cls, context):
        return OBM_OT_bake_lighting.poll(context)

    def invoke(self, context, event):
        self.selected_only = any(o.select_get() and has_bake(o) for o in surfaces(context))
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        targets = [o for o in surfaces(context) if not o.obm.source_mesh and has_bake(o) and (not self.selected_only or o.select_get())]
        if not targets:
            self.report({"WARNING"}, "No baked scenery in scope")
            return {"CANCELLED"}
        try:
            check_mesh_owners(targets)
        except ValueError as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        for obj in targets:
            mesh = obj.data
            colors = mesh.color_attributes
            colors.remove(colors[LAYER])
            lightmaps.clear(obj)
            obj.pop("obm_bake_pose", None)
            mesh.update()
        if context.space_data and previewing(context.space_data):
            bpy.ops.obm.preview_lighting()
        self.report({"INFO"}, f"Cleared lighting on {len(targets)} meshes")
        return {"FINISHED"}


CLASSES = (OBM_OT_bake_lighting, OBM_OT_preview_lighting, OBM_OT_clear_lighting)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
