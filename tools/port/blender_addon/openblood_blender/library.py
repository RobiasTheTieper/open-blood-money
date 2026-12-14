"""Blender-native Asset Browser and a non-destructive level editing workspace."""
import os
from pathlib import Path
import subprocess
import time

import bpy
from bpy.app.handlers import persistent

from . import interior, ops_create, previews, repo_bridge

NAME = "Open Blood Money"
_jobs = []
_queue = []
_errors = []
_log = None


def directory():
    root = os.environ.get("LOCALAPPDATA") or bpy.utils.user_resource("DATAFILES")
    return Path(root) / NAME / "Blender" / "Game Library"


def ensure_library(context):
    folder = directory()
    folder.mkdir(parents=True, exist_ok=True)
    libs = context.preferences.filepaths.asset_libraries
    lib = next((entry for entry in libs if Path(entry.path).resolve() == folder.resolve()), None)
    if not lib:
        lib = libs.new(name=NAME, directory=str(folder))
    lib.import_method = "APPEND"
    return lib.name


def place(context, obj):
    """Turn a dropped reference into a local editable marker or prop."""
    if obj.library or obj.type != "MESH" or obj.get("obm_library_drop") != 1:
        return
    kind = obj.get("obm_kind")
    if kind not in ("actor", "pickup", "outfit", "prop"):
        return
    del obj["obm_library_drop"]
    if obj.asset_data:
        obj.asset_clear()
    obj.use_fake_user = False
    if kind != "prop":
        role = {"actor": context.scene.obm.drop_role, "pickup": "PICKUP", "outfit": "DISGUISE"}[kind]
        ops_create.setup_entity(obj, role)
        if kind == "pickup":
            obj.obm.pickup_custom_template = obj["obm_resource"]
        elif kind == "outfit":
            obj.obm.disguise_custom_outfit = obj["obm_resource"]
    try:
        previews.refresh(context, obj)
    except Exception as exc:
        context.scene.obm.last_status = f"Cannot display {obj.name}: {exc}"
        print(context.scene.obm.last_status)


@persistent
def _appended(import_context):
    for item in import_context.import_items:
        if item.id_type == "OBJECT" and item.id:
            place(bpy.context, item.id)


# Older Blender releases have no blend_import_post. Defer edits until the
# dependency graph has finished updating.
def _pending_drops():
    for obj in list(bpy.context.scene.objects):
        if obj.get("obm_library_drop"):
            place(bpy.context, obj)


@persistent
def _changed(scene, depsgraph):
    if not bpy.app.timers.is_registered(_pending_drops):
        for update in depsgraph.updates:
            if isinstance(update.id, bpy.types.Object) and update.id.get("obm_library_drop"):
                bpy.app.timers.register(_pending_drops)
                break


def _browser_params(area, name):
    params = area.spaces.active.params
    if params is None:
        return False
    params.asset_library_reference = name
    params.import_method = "APPEND"
    area.tag_redraw()
    return True


def _configure(window, original, previous, deadline):
    context = bpy.context
    if window.workspace == original:
        return .1 if time.monotonic() < deadline else None
    # The user may have switched tabs while Blender was duplicating the layout.
    if window.workspace.as_pointer() in previous:
        return
    window.workspace.name = NAME
    screen = window.screen
    view = max((a for a in screen.areas if a.type == "VIEW_3D"), key=lambda a: a.width * a.height)
    existing = set(a.as_pointer() for a in screen.areas)
    with context.temp_override(window=window, area=view):
        bpy.ops.screen.area_split(direction="HORIZONTAL", factor=.32)
    new = next(a for a in screen.areas if a.as_pointer() not in existing)
    browser, view = sorted((view, new), key=lambda a: a.y)
    browser.type = "FILE_BROWSER"
    browser.ui_type = "ASSETS"
    space = view.spaces.active
    space.show_region_ui = True
    interior.configure(window.scene, space)
    view.tag_redraw()

    def finish():
        if window.screen != screen:
            return
        if not _browser_params(browser, ensure_library(context)):
            return .15 if time.monotonic() < deadline else None
        region = next(r for r in view.regions if r.type == "UI")
        with context.temp_override(window=window, area=view, region=region):
            region.active_panel_category = NAME
            if previews.auto_enabled(context):
                bpy.ops.obm.show_models()
        view.tag_redraw()
    bpy.app.timers.register(finish, first_interval=.35)


class OBM_OT_workspace(bpy.types.Operator):
    bl_idname = "obm.workspace"
    bl_label = "Open Level Workspace"
    bl_description = "Duplicate the layout with a game Asset Browser and textured viewport"

    @classmethod
    def poll(cls, context):
        return context.window and context.mode == "OBJECT" and any(a.type == "VIEW_3D" for a in context.screen.areas)

    def execute(self, context):
        ensure_library(context)
        window, original = context.window, context.workspace
        existing = bpy.data.workspaces.get(NAME)
        if existing:
            window.workspace = existing
        else:
            previous = {ws.as_pointer() for ws in bpy.data.workspaces}
            if "FINISHED" not in bpy.ops.workspace.duplicate():
                return {"CANCELLED"}
            deadline = time.monotonic() + 5
            bpy.app.timers.register(lambda: _configure(window, original, previous, deadline), first_interval=.2)
        return {"FINISHED"}


def _tick():
    global _log
    for code, job in list(_jobs):
        result = job.poll()
        if result is not None:
            _jobs.remove((code, job))
            if result:
                _errors.append(code)
    while _queue and len(_jobs) < 2:
        code, cmd = _queue.pop(0)
        try:
            job = subprocess.Popen(cmd, stdout=_log, stderr=subprocess.STDOUT,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            _jobs.append((code, job))
        except OSError as exc:
            print(f"Library worker failed for {code}: {exc}")
            _errors.append(code)
    context = bpy.context
    remaining = len(_queue) + len(_jobs)
    if remaining:
        context.scene.obm.last_status = f"Preparing library • {remaining} remaining"
        return .7
    _log.close()
    _log = None
    status = "Library ready" if not _errors else "Failed: " + ", ".join(_errors) + " (see library.log)"
    context.scene.obm.last_status = status
    for area in context.screen.areas:
        if area.type == "FILE_BROWSER" and area.ui_type == "ASSETS":
            with context.temp_override(area=area):
                if bpy.ops.asset.library_refresh.poll():
                    bpy.ops.asset.library_refresh()
        area.tag_redraw()


class OBM_OT_build_library(bpy.types.Operator):
    bl_idname = "obm.build_library"
    bl_label = "Build Asset Library"
    bl_description = "Index installed missions in the background. Store local thumbnails and references only"

    @classmethod
    def poll(cls, context):
        return not (_jobs or _queue)

    def execute(self, context):
        global _log
        try:
            source = repo_bridge.resolve_iso(context)
            from tools.port.editor import missions, world_catalog
            from tools.port.scene.pc_source import PcInstall
            if not isinstance(source, PcInstall):
                raise ValueError("Set Steam installation in extension preferences")
            worker = repo_bridge.repo_root(context) / "tools/port/editor/blender_library.py"
            folder = directory()
            codes = []
            for code in missions.MISSIONS:
                try:
                    world_catalog.archive(source, code)
                except FileNotFoundError:
                    continue
                codes.append(code)
            if not codes:
                raise ValueError("No installed game archives found")
            ensure_library(context)
            _log = (folder / "library.log").open("wb")
            _errors.clear()
            for code in ["catalogs", *codes]:
                cmd = [bpy.app.binary_path, "--background", "--factory-startup", "--threads", "1",
                       "--python-exit-code", "1", "--python", str(worker), "--",
                       str(source.root), str(source.converter), str(folder), code]
                _queue.append((code, cmd))
            bpy.app.timers.register(_tick, persistent=True)
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}


def register():
    bpy.utils.register_class(OBM_OT_workspace)
    bpy.utils.register_class(OBM_OT_build_library)
    if hasattr(bpy.app.handlers, "blend_import_post"):
        bpy.app.handlers.blend_import_post.append(_appended)
    else:
        bpy.app.handlers.depsgraph_update_post.append(_changed)


def unregister():
    global _log
    for timer in (_tick, _pending_drops):
        if bpy.app.timers.is_registered(timer):
            bpy.app.timers.unregister(timer)
    _queue.clear()
    _jobs.clear()
    if _log:
        _log.close()
        _log = None
    if hasattr(bpy.app.handlers, "blend_import_post"):
        bpy.app.handlers.blend_import_post.remove(_appended)
    else:
        bpy.app.handlers.depsgraph_update_post.remove(_changed)
    bpy.utils.unregister_class(OBM_OT_build_library)
    bpy.utils.unregister_class(OBM_OT_workspace)
