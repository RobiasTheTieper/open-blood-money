"""Object-linked diagnostics and isolated runtime checks for standalone levels."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import bpy
import numpy as np
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

from . import builder_custom as builder, coords, facecheck, lighting, live, meshcheck, navigation, repo_bridge, routines

_job = None


def route_points(obj):
    if obj.obm.actor_lua:
        return []
    if obj.obm_routine:
        node = next(n for n in obj.obm_routine.nodes if n.bl_idname=="OBM_RoutineStart")
        points = []
        while node.outputs[0].links:
            node = node.outputs[0].links[0].to_node
            if node.kind in {"visit", "use_object"}:
                points.append(live.location(node.target))
        return points
    return builder.extract_patrol_points(obj, keep_start=True)


def plan(context, directory):
    scene = context.scene
    actors = [o for o in scene.objects if o.visible_get() and o.obm.role in routines.ACTORS]
    names = builder._unique_actor_names(actors)
    key = live.level_key(scene)
    source = repo_bridge.resolve_iso(context)
    exe = repo_bridge.resolve_game_exe(context)
    meta = builder.export_level_mod(context, directory / "mods" / key)
    checks = []
    for o in scene.objects:
        if not o.visible_get() or o.obm.role not in live.INTERACTIVE | {"EXIT","PICKUP"}:
            continue
        matrix = o.matrix_world
        point = matrix.translation - matrix.to_quaternion() @ Vector((0, .85, 0))
        if o.obm.role == "DOOR":
            point = matrix.translation - matrix.to_quaternion() @ Vector((0, 1.65, 0))
        checks.append(dict(name=o.name, role=o.obm.role, id=builder._stable_id(o.name),
                           pos=coords.blender_to_glacier(point), aim=live.location(o)))
    return dict(source=str(source), exe=str(exe), mod=meta["mod_id"], level=key, checks=checks,
                seconds=scene.obm.test_seconds, targets=sum(o.obm.role=="TARGET" for o in actors),
                test_exit=scene.obm.test_exit,
                actors={names[o.name]:dict(name=o.name, points=route_points(o)) for o in actors})


def hinge_matrix(o, side, fraction):
    import math
    pivot = Vector((side * o.dimensions.x * .5, 0, 0))
    pose = Matrix.LocRotScale(o.matrix_world.translation, o.matrix_world.to_quaternion(), None)
    return (pose @ Matrix.Translation(pivot) @ Matrix.Rotation(-side * fraction * math.pi/2, 4, 'Z')
            @ Matrix.Translation(-pivot) @ Matrix.Diagonal((*o.matrix_world.to_scale(), 1)))


def parts(o):
    mode = o.obm.panel_motion
    if mode == "SLIDE":
        return
    for side in (-1, 1):
        if mode == "LEFT" and side > 0 or mode == "RIGHT" and side < 0:
            continue
        faces = [f for f in o.data.polygons if mode != "DOUBLE" or (1 if f.center.x > 0 else -1) == side]
        if faces:
            yield side, faces


def draw_door(context, shader, batch):
    o = context.active_object
    if not o or o.type != "MESH" or o.obm.role != "DOOR" or not context.scene.obm.preview_swing:
        return
    lines = []
    for side, faces in parts(o):
        mat = hinge_matrix(o, side, context.scene.obm.swing)
        for f in faces:
            for a,b in f.edge_keys:
                lines.extend((mat @ o.data.vertices[a].co, mat @ o.data.vertices[b].co))
        tip = Vector((0 if o.obm.panel_motion=="DOUBLE" else -side*o.dimensions.x/(2*o.scale.x),0,.05))
        points = [hinge_matrix(o,side,i/16) @ tip for i in range(-16,17)]
        for a,b in zip(points,points[1:]):
            lines.extend((a,b))
    if lines:
        shader.bind()
        shader.uniform_float("color", (.15,1,.65,.95))
        batch(shader,"LINES",{"pos":lines}).draw(shader)


def clearance(o, solids):
    # Exclude floor contacts, jamb contact at rest and the hinge itself.
    if min(abs(s) for s in o.scale) < 1e-6:
        return
    # A flush jamb intersects the thickness of a perpendicular leaf at
    # its pivot. Keep walls that extend into the actual sweep.
    inverse = o.matrix_world.inverted_safe()
    def jamb(other, side):
        bounds = [inverse @ other.matrix_world @ Vector(v) for v in other.bound_box]
        x = min(v.x*side for v in bounds)*abs(o.scale.x)
        lo = min(v.y for v in bounds)*abs(o.scale.y)
        hi = max(v.y for v in bounds)*abs(o.scale.y)
        return x >= o.dimensions.x/2-.015 and -.2 <= lo <= 0 <= hi <= .2

    for side, faces in parts(o):
        ids = sorted({i for face in faces for i in face.vertices})
        local = [o.data.vertices[i].co.copy() for i in ids]
        if not local:
            continue
        bottom, top = min(v.z for v in local), max(v.z for v in local)
        inset = min((top-bottom)/4,.025/abs(o.scale.z))
        pivot = side*o.dimensions.x/(2*abs(o.scale.x))
        for v in local:
            v.z = min(top-inset,max(bottom+inset, v.z))
            if abs(v.x-pivot)*abs(o.scale.x)<.09:
                v.x = pivot-side*.09/abs(o.scale.x)
        keys = {v:i for i,v in enumerate(ids)}
        polys = [[keys[i] for i in face.vertices] for face in faces]
        for step in (2,4,6,8,-2,-4,-6,-8):
            mat = hinge_matrix(o, side, step/8)
            tree = BVHTree.FromPolygons([mat @ p for p in local], polys)
            for other, solid in solids:
                if other != o and tree.overlap(solid) and not jamb(other,side):
                    yield other.name


def audit(context):
    issues = []
    def note(o, message):
        issues.append(dict(object=o.name, severity="warning", message=message))
    objects = [o for o in context.scene.objects if o.visible_get()]
    doors = [o for o in objects if o.obm.role == "DOOR" and o.type=="MESH"]
    solids = []
    for o in objects:
        if o.type != "MESH":
            continue
        if doors and (navigation.solid(o) or o in doors) and o.data.polygons:
            solids.append((o, BVHTree.FromPolygons([o.matrix_world @ v.co for v in o.data.vertices],
                                                         [p.vertices[:] for p in o.data.polygons])))
        if not lighting.visible_geometry(o):
            continue
        for mat in o.data.materials:
            if not mat or not mat.node_tree:
                continue
            for node in mat.node_tree.nodes:
                if node.type != 'TEX_IMAGE':
                    continue
                image = node.image
                if not image or (image.source=="FILE" and not image.packed_file and
                                 not Path(bpy.path.abspath(image.filepath, library=image.library)).is_file()):
                    note(o, f"{mat.name} has a missing texture")
        if lighting.has_bake(o):
            data = lighting.read_pass(o.data, lighting.LAYER)
            if len(data) and np.mean(np.max(data[:,:3], axis=1)<.01) > .5:
                note(o, "More than half the baked corners are almost black")
            if o.get("obm_bake_pose") and o["obm_bake_pose"] != lighting.pose(o):
                note(o, "Moved or edited since lighting bake")
    signals, waits, meetings = set(), [], {}
    for obj in objects:
        if obj.obm.role not in routines.ACTORS or not obj.obm_routine or obj.obm.actor_lua:
            continue
        for node in obj.obm_routine.nodes:
            kind = getattr(node,"kind","")
            if kind=="signal":
                signals.add(node.channel.strip())
            elif kind=="await":
                waits.append((obj,node.channel.strip()))
            elif kind=="meet":
                meetings.setdefault(node.channel.strip(),[]).append((obj,node.participants))
    from . import workflow
    for event in workflow.event_chains(context.scene):
        signals.update(a["value"] for a in event["actions"] if a["kind"]=="signal")
    for obj,channel in waits:
        if channel not in signals:
            note(obj, f"No signal for {channel} in the visible graphs")
    for key, group in meetings.items():
        count = len({o for o,_ in group})
        if any(n!=count for _,n in group):
            note(group[0][0], f"Meeting {key} has {count} actors. Check participant counts")
    for door in doors:
        blocked = sorted(set(clearance(door, solids)))
        if blocked:
            note(door, "Possible swing obstruction: " + ", ".join(blocked[:3]))
    for fault in facecheck.faults(context)[0]:
        if fault.area > facecheck.WORTH:
            note(context.scene.objects[fault.name],
                 f"{fault.area:.2f} m² of {fault.material} {meshcheck.WHY[fault.kind]}, so it gets no light")
    return issues


def poll():
    global _job
    if not _job:
        return None
    proc, root, ptr, before = _job
    scene = next((s for s in bpy.data.scenes if s.as_pointer()==ptr), None)
    done = proc.poll() is not None
    try:
        row = json.loads((root / "progress.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        row = dict(stage="Starting", object="", issues=[])
    if scene:
        if done:
            if row["stage"] != "Finished":
                row["issues"].append(dict(severity="error", object=row["object"], message="Test stopped. See runner.log"))
            issues = sorted(before + row["issues"], key=lambda i: i["severity"]!="error")
            scene.obm.diagnostics_json = json.dumps(issues)
            scene.obm.last_status = f"Test finished with {len(issues)} findings. See Diagnostics."
        else:
            scene.obm.last_status = row["stage"] + "  " + row["object"]
        for window in bpy.context.window_manager.windows:
            for area in window.screen.areas:
                if area.type == "VIEW_3D":
                    area.tag_redraw()
    if done:
        _job = None
        return None
    return .6


class OBM_OT_review(bpy.types.Operator):
    bl_idname = "obm.review_level"
    bl_label = "Test Level"
    action: bpy.props.EnumProperty(items=[(k,k,"") for k in ("RUN","STOP","AUDIT","REPORT")])

    def execute(self, context):
        global _job
        settings = context.scene.obm
        try:
            if self.action == "STOP" and _job:
                (_job[1] / "stop").touch()
                return {"FINISHED"}
            if self.action == "REPORT":
                return bpy.ops.wm.path_open(filepath=settings.test_path)
            if _job:
                raise ValueError("A level test is running")
            repo = repo_bridge.ensure_sys_path(context)
            issues = builder.validate_custom_scene(context)
            if not any(i["severity"]=="error" for i in issues):
                issues.extend(audit(context))
            settings.diagnostics_json = json.dumps(issues)
            if self.action == "AUDIT" or any(i["severity"]=="error" for i in issues):
                settings.last_status = f"{len(issues)} findings. See Diagnostics."
                return {"FINISHED"}
            directory = repo_bridge.build_root(context)
            directory.mkdir(parents=True,exist_ok=True)
            root = Path(tempfile.mkdtemp(prefix="test-", dir=directory))
            recipe = root / "plan.json"
            recipe.write_text(json.dumps(plan(context,root)), encoding="utf-8")
            python = Path(sys.prefix) / "bin" / ("python.exe" if os.name=="nt" else f"python{sys.version_info.major}.{sys.version_info.minor}")
            with (root/"runner.log").open("wb") as log:
                proc = subprocess.Popen([str(python), str(repo/"tools/port/editor/playtest.py"), str(recipe)],
                                        stdout=log, stderr=log, creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
            settings.test_path = str(root)
            settings.last_status = "Starting test"
            _job = proc, root, context.scene.as_pointer(), issues
            bpy.app.timers.register(poll, persistent=True)
            return {"FINISHED"}
        except Exception as exc:
            self.report({"ERROR"},str(exc))
            return {"CANCELLED"}


def controls(context, layout):
    s = context.scene.obm
    row = layout.row(align=True)
    row.operator("obm.review_level", text="Inspect Scene").action="AUDIT"
    row.operator("obm.review_level", text="Stop Test" if _job else "Test Level", icon="PLAY").action="STOP" if _job else "RUN"
    layout.operator("obm.turn_faces", icon="NORMALS_FACE")
    layout.prop(s,"test_seconds")
    layout.prop(s,"test_exit")
    if s.test_path:
        layout.operator("obm.review_level",text="Open Test Report",icon="FILE_FOLDER").action="REPORT"
    if s.last_status:
        layout.label(text=s.last_status)


def register():
    bpy.utils.register_class(OBM_OT_review)


def unregister():
    global _job
    if _job:
        (_job[1]/"stop").touch()
        _job = None
    if bpy.app.timers.is_registered(poll):
        bpy.app.timers.unregister(poll)
    bpy.utils.unregister_class(OBM_OT_review)
