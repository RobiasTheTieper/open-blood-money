"""Bake Cycles lighting into standalone world lightmaps or corner colours."""
from contextlib import contextmanager, ExitStack

import bpy
import numpy as np

from . import interior, lightmaps, rebake, reflections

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


def finish_bake(settings, light, visibility):
    # Cycles returns linear irradiance, potentially far above white. Roll
    # highlights into the GLB's normalized range before quantizing. Diffuse
    # colour and emission are applied separately by the game.
    fill = np.square(np.asarray(settings.default_ambient, dtype=np.float32))
    gain = settings.light_scale / 25.0
    results = {}
    for mesh, rgb in light.items():
        values = np.ones((len(rgb), 4), dtype=np.float32)
        rgb = 1 - 1 / (1 + gain * np.maximum(rgb, 0))
        if visibility:
            # Keep open faces bright and concentrate the effect in creases.
            # Square the multiplier because the port takes sqrt(COLOR_0).
            blocked = 1 - np.clip(visibility[mesh], 0, 1)
            rgb *= np.square(1 - settings.bake_contact * blocked ** 1.5)
        # Preserve the artist's ambient floor even inside recessed trim.
        # Cycles has already shadowed the direct and indirect passes.
        values[:, :3] = fill + (1 - fill) * rgb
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


class ReflectionSteps:
    """Bakes one probe for each timer event, so that Blender redraws in between and Esc works."""
    probes = None
    handled = False

    @classmethod
    def poll(cls, context):
        return (context.mode == "OBJECT" and context.scene.obm.mode == "CUSTOM"
                and not bpy.app.is_job_running("OBJECT_BAKE"))

    def start_probes(self, context, interactive, done, session=None):
        """The scenery that done describes is already baked."""
        self.done_before = done
        self.stack = ExitStack()
        try:
            geometry = list(surfaces(context))
            targets = [o for o in geometry if not self.selected_only or o.select_get()]
            if not targets:
                raise ValueError("Choose visible static scenery in Object Mode")
            self.stack.enter_context(interior.complete_shells(context))
            session = session or self.stack.enter_context(rebake.session(context, geometry))
            self.probes = reflections.Bake(context, targets, geometry, session)
            self.stack.callback(self.probes.close)
            if interactive:
                wm = context.window_manager
                self.timer = wm.event_timer_add(.1, window=context.window)
                self.stack.callback(wm.event_timer_remove, self.timer)
                self.stack.callback(context.workspace.status_text_set, None)
                self.show_progress(context)
                self.handle(context)
                return {"RUNNING_MODAL"}
            while self.probes.step():
                pass
        except Exception as exc:
            return self.fail_probes(exc)
        return self.finish_probes()

    def handle(self, context):
        if not self.handled:
            context.window_manager.modal_handler_add(self)
            self.handled = True

    def show_progress(self, context):
        done, count = len(self.probes.images), len(self.probes.probes)
        context.workspace.status_text_set(f"Baking reflections: {done} of {count}. Esc stops")

    def step_probes(self, context, event):
        if event.type == "ESC":
            self.stack.close()
            self.report({"WARNING"}, f"{self.done_before}Reflections cancelled. Previous ones retained")
            return {"FINISHED"} if self.done_before else {"CANCELLED"}
        if event.type != "TIMER":
            return {"RUNNING_MODAL"}
        try:
            if self.probes.step():
                self.show_progress(context)
                return {"RUNNING_MODAL"}
        except Exception as exc:
            return self.fail_probes(exc)
        return self.finish_probes()

    def fail_probes(self, exc):
        self.stack.close()
        self.report({"ERROR"}, f"{self.done_before}{exc}")
        return {"FINISHED"} if self.done_before else {"CANCELLED"}

    def finish_probes(self):
        count, kept = len(self.probes.probes), self.probes.kept
        self.stack.close()
        self.report({"INFO"}, f"{self.done_before}Baked reflections from {count - kept} places"
                              + (f", {kept} have not changed" if kept else ""))
        return {"FINISHED"}

    def cancel(self, context):
        self.stack.close()


class OBM_OT_bake_reflections(ReflectionSteps, bpy.types.Operator):
    bl_idname = "obm.bake_reflections"
    bl_label = "Bake Reflections"
    bl_description = "Render what the rooms look like from their middle for polished surfaces and glass. Keeps the baked light"
    bl_options = {"UNDO", "BLOCKING"}

    selected_only: bpy.props.BoolProperty(
        name="Selected Only", default=False, description="Only the rooms that the selected scenery is in")

    @classmethod
    def poll(cls, context):
        return super().poll(context) and reflections.wanted(context.scene.obm)

    def invoke(self, context, event):
        return self.start_probes(context, True, "")

    def execute(self, context):
        return self.start_probes(context, False, "")

    def modal(self, context, event):
        return self.step_probes(context, event)


class OBM_OT_bake_lighting(ReflectionSteps, bpy.types.Operator):
    bl_idname = "obm.bake_lighting"
    bl_label = "Bake Lighting"
    bl_description = "Use Cycles to bake static light and shadows into the level. Visible scenery casts shadows"
    bl_options = {"UNDO", "BLOCKING"}

    selected_only: bpy.props.BoolProperty(name="Selected Only", default=False)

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
            with interior.complete_shells(context):
                self.session = self.stack.enter_context(rebake.session(context, geometry))
            self.stack.enter_context(bake_setup(context, targets, set(geometry)))
            self.targets = targets
            settings = context.scene.obm
            self.pages = None
            self.visibility = {}
            self.occlusion = bool(settings.bake_contact)
            if settings.detailed_surfaces and settings.bake_method == "LIGHTMAP":
                self.pages = self.stack.enter_context(
                    lightmaps.prepare(context, targets, int(settings.lightmap_size), self.session))
                self.fresh = any(page.fresh for page in self.pages)
            else:
                self.prepare_corners(context)
                self.fresh = bool(self.layers)
            self.interactive = interactive
            if not self.fresh:
                return self.advance(context, True)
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
                self.handle(context)
                return {"RUNNING_MODAL"}
        except Exception as exc:
            self.stack.close()
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        return self.advance(context, "FINISHED" in result)

    def prepare_corners(self, context):
        """Take the light of the faces that no change has reached, and select the others."""
        self.light, self.keys, fresh, area, self.fresh_area = {}, {}, [], 0, 0
        for obj in self.targets:
            mesh = obj.data
            self.keys[mesh] = key = self.session.shape(obj, "corners", rebake.Session.place(obj))
            stored, change = self.session.load("object", key)
            points, counts = rebake.corners(mesh, obj.matrix_world)
            normals = rebake.vectors(points, counts, np.concatenate([[0], np.cumsum(counts)[:-1]]).astype(np.int64))
            size = np.linalg.norm(normals, axis=1)
            area += size.sum()
            part, ids = obj, slice(None)
            if stored and (not self.occlusion or "sky" in stored) and not change.everything:
                todo = change.faces_at(points, counts, normals / np.maximum(size, 1e-12)[:, None])
                self.light[mesh] = stored["light"].astype(np.float32)
                if self.occlusion:
                    self.visibility[mesh] = stored["sky"].astype(np.float32)
                if not todo.any():
                    obj.select_set(False)
                    continue
                self.fresh_area += size[todo].sum()
                if not todo.all():
                    part = self.split(context, obj, todo)
                    ids = np.empty(len(part.data.loops), dtype=np.int32)
                    part.data.attributes[lightmaps.INDEX].data.foreach_get("value", ids)
            else:
                self.fresh_area += size.sum()
                self.light[mesh] = np.zeros((len(points), 3), dtype=np.float32)
                self.visibility[mesh] = np.ones((len(points), 1), dtype=np.float32)
            fresh.append((mesh, part, ids))
        self.stack.enter_context(lightmaps.lit_metals([part for _, part, _ in fresh]))
        self.layers = [(mesh, part.data, self.stack.enter_context(scratch_layer(part.data)), ids)
                       for mesh, part, ids in fresh]
        self.fresh_share = self.fresh_area / max(area, 1e-9)
        if fresh:
            context.view_layer.objects.active = fresh[0][1]

    def split(self, context, obj, todo):
        """A copy with only the faces that need new light. It knows the corners that it comes from."""
        ids = obj.data.attributes.new(lightmaps.INDEX, "INT", "CORNER")
        name = ids.name
        try:
            ids.data.foreach_set("value", np.arange(len(obj.data.loops), dtype=np.int32))
            part = lightmaps.split(context, self.stack, obj, todo)
        finally:
            obj.data.attributes.remove(obj.data.attributes[name])
        obj.select_set(False)
        part.select_set(True)
        return part

    def finish_corners(self, settings):
        for mesh, part, name, ids in self.layers:
            self.light[mesh][ids] = read_pass(part, name)[:, :3]
            sky = {"sky": self.visibility[mesh].astype(np.float16)} if settings.bake_contact else {}
            self.session.save("object", self.keys[mesh],
                              light=np.minimum(self.light[mesh], 65000).astype(np.float16), **sky)
        finish_bake(settings, self.light, self.visibility if settings.bake_contact else None)

    def summary(self):
        text = f"Baked lighting on {len(self.targets)} meshes"
        if self.pages:
            share = sum(page.fresh for page in self.pages) / len(self.pages)
        else:
            share = self.fresh_share
        if share < 1:
            text += f", {share:.0%} of it anew" if share else ". Nothing had changed"
        return text

    def warn(self, context):
        """Names scenery that comes out black because it is the wrong way round."""
        if rebake.held():
            return  # a script of its own may bake many times; level.py check finds these too
        from . import facecheck
        found = facecheck.summary(facecheck.faults(context)[0])
        if found:
            self.report({"WARNING"}, found)

    def run_pass(self, context):
        self.done = False
        for page in self.pages or ():
            page.begin("sky" if self.occlusion else "light")
        passes = {"DIRECT", "INDIRECT"} if context.scene.obm.bake_indirect else {"DIRECT"}
        options = {"type": "AO"} if self.occlusion else {"type": "DIFFUSE", "pass_filter": passes}
        if self.pages:
            # The gaps are filled after the last pass, see lightmaps.fill.
            options.update(target="IMAGE_TEXTURES", uv_layer=lightmaps.UV_NAME, margin=0)
        else:
            options.update(target="VERTEX_COLORS")
        return bpy.ops.object.bake("INVOKE_DEFAULT" if self.interactive else "EXEC_DEFAULT",
                                   use_selected_to_active=False, use_clear=not self.pages, **options)

    def modal(self, context, event):
        if self.probes:
            return self.step_probes(context, event)
        if event.type == "TIMER" and not bpy.app.is_job_running("OBJECT_BAKE"):
            return self.advance(context, self.done)
        return {"PASS_THROUGH"} if event.type in {"ESC", "TIMER"} else {"RUNNING_MODAL"}

    def advance(self, context, success):
        try:
            if not self.fresh:
                for page in self.pages or ():
                    page.begin("light")
                    if self.occlusion:
                        page.visibility = page.stored["sky"].reshape(-1, 1).astype(np.float32)
            elif success and self.occlusion:
                if self.pages:
                    for page in self.pages:
                        page.visibility = lightmaps.pixels(page.image)[:, :1].copy()
                else:
                    for mesh, part, name, ids in self.layers:
                        self.visibility[mesh][ids] = read_pass(part, name)[:, :1]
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
                    for page in self.pages:
                        page.keep(self.session)
                    lightmaps.commit(context.scene.obm, self.pages, LAYER)
                else:
                    self.finish_corners(context.scene.obm)
                    for o in self.targets:
                        lightmaps.clear(o)
            for o in self.targets:
                o["obm_bake_pose"] = pose(o)
        except Exception as exc:
            self.stack.close()
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        text = self.summary()
        self.warn(context)
        if self.pages and reflections.wanted(context.scene.obm):
            return self.start_probes(context, self.interactive, text + ". ", self.session)
        self.report({"INFO"}, text)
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
    bl_description = "Remove only the plugin's lighting and reflections, and return to in-game lighting"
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
        for room in reflections.rooms(context):
            if room.select_get() or not self.selected_only:
                reflections.clear(room.obm)
        if not self.selected_only:
            reflections.clear(context.scene.obm)
        if context.space_data and previewing(context.space_data):
            bpy.ops.obm.preview_lighting()
        self.report({"INFO"}, f"Cleared lighting on {len(targets)} meshes")
        return {"FINISHED"}


CLASSES = (OBM_OT_bake_lighting, OBM_OT_bake_reflections, OBM_OT_preview_lighting, OBM_OT_clear_lighting)


def register():
    for cls in CLASSES:
        bpy.utils.register_class(cls)


def unregister():
    for cls in reversed(CLASSES):
        bpy.utils.unregister_class(cls)
