"""Curve authoring and a non-destructive, time-sampled patrol preview."""
import json
import math
import bpy
from mathutils import Vector
from bpy_extras import view3d_utils

from . import builder_custom, coords, navigation, ops_create


def stops(actor):
    return [Vector(coords.glacier_to_blender(p))
            for p in builder_custom.extract_patrol_points(actor, keep_start=True)]


class OBM_OT_draw_route(bpy.types.Operator):
    bl_idname = "obm.draw_route"
    bl_label = "Draw Patrol on Floor"
    bl_description = "Click to place stops, Shift-click through a floor, Backspace to undo, Enter to finish, Esc to cancel"
    bl_options = {"UNDO", "BLOCKING"}

    @classmethod
    def poll(cls, context):
        obj = context.active_object
        return (context.mode == "OBJECT" and obj and obj.obm.role in {"GUARD","TARGET","WORKER"}
                and not obj.obm.actor_lua and not obj.obm_routine and context.area and context.area.type == "VIEW_3D")

    def invoke(self, context, event):
        self.actor = context.active_object
        self.area = context.area
        self.region = next(r for r in self.area.regions if r.type == "WINDOW")
        try:
            self.network = navigation.Network(context.scene)
        except ValueError as exc:
            self.report({"ERROR"}, str(exc))
            return {"CANCELLED"}
        if not self.network.tree:
            self.report({"ERROR"}, "Generate navigation first")
            return {"CANCELLED"}
        self.points = []
        self.handle = bpy.types.SpaceView3D.draw_handler_add(self.draw_stops, (), "WINDOW", "POST_VIEW")
        context.window_manager.modal_handler_add(self)
        self.status()
        return {"RUNNING_MODAL"}

    def draw_stops(self):
        import gpu
        from gpu_extras.batch import batch_for_shader
        if not self.points or bpy.context.area != self.area:
            return
        shader = gpu.shader.from_builtin("UNIFORM_COLOR")
        shader.bind()
        shader.uniform_float("color", (1, .6, .05, 1))
        lines = [p + Vector((0,0,h)) for p in self.points for h in (0,.5)]
        batch_for_shader(shader, "LINES", {"pos": lines}).draw(shader)
        if len(self.points) > 1:
            batch_for_shader(shader, "LINE_STRIP", {"pos": self.points}).draw(shader)

    def status(self):
        self.area.header_text_set(f"{len(self.points)} stops   •   Click to add   •   Shift-click lower floor   •   Backspace undo   •   Enter finish   •   Esc cancel")
        self.area.tag_redraw()

    def cancel(self, context):
        if self.handle:
            bpy.types.SpaceView3D.draw_handler_remove(self.handle, "WINDOW")
            self.handle = None
        self.area.header_text_set(None)
        self.area.tag_redraw()

    def modal(self, context, event):
        if event.type in {"MIDDLEMOUSE", "WHEELUPMOUSE", "WHEELDOWNMOUSE", "MOUSEMOVE"}:
            return {"PASS_THROUGH"}
        if event.value != "PRESS":
            return {"RUNNING_MODAL"}
        if event.type in {"ESC", "RIGHTMOUSE"}:
            self.cancel(context)
            return {"CANCELLED"}
        if event.type in {"RET", "NUMPAD_ENTER"}:
            if len(self.points)<2:
                self.report({"WARNING"}, "Add at least two stops")
                return {"RUNNING_MODAL"}
            self.cancel(context)
            # Keep the old curve intact in case another actor shares it.
            old = self.actor.obm.patrol_curve
            ops_create.create_patrol_curve_for_actor(self.actor, self.points)
            if old and old.users == 1 and old.name.startswith("Patrol_"):
                old.hide_set(True)
            self.actor.obm.patrol_stop_actions_json = "{}"
            return {"FINISHED"}
        if event.type == "BACK_SPACE" and self.points:
            self.points.pop()
        if event.type == "LEFTMOUSE" and len(self.points)<64:
            r, rv = self.region, self.area.spaces.active.region_3d
            xy = event.mouse_x-r.x, event.mouse_y-r.y
            if not (0 <= xy[0] < r.width and 0 <= xy[1] < r.height):
                return {"RUNNING_MODAL"}
            start = view3d_utils.region_2d_to_origin_3d(r, rv, xy)
            direction = view3d_utils.region_2d_to_vector_3d(r, rv, xy)
            hit = self.network.tree.ray_cast(start, direction)[0]
            if hit is not None and event.shift:
                hit = self.network.tree.ray_cast(hit+direction*.05, direction)[0]
            if hit is not None:
                self.points.append(hit)
            else:
                self.report({"WARNING"}, "Click on the walkable surface")
        self.status()
        return {"RUNNING_MODAL"}


def routine_plan(actor, network):
    """Preview authored travel and waits. Runtime signals may delay a stop."""
    roots = [n for n in actor.obm_routine.nodes if n.bl_idname=="OBM_RoutineStart"]
    if len(roots)!=1:
        return None, ([],[])
    node, seen, plan = roots[0], set(), []
    while node.outputs[0].links:
        node = node.outputs[0].links[0].to_node
        if node in seen or node.bl_idname!="OBM_RoutineStep":
            return None, ([],[])
        seen.add(node)
        if node.kind in {"visit", "use_object"} and not node.target:
            return None, ([],[])
        plan.append((node.kind, node.seconds, node.run, tuple(node.target.matrix_world.translation) if node.target else None))
    key = (tuple(actor.matrix_world.translation),tuple(plan),roots[0].repeat)
    if actor.name in _plans and _plans[actor.name][0]==key:
        return _plans[actor.name]
    pos = actor.matrix_world.translation.copy()
    segments = []
    loop = []
    for pass_no in range(2 if roots[0].repeat else 1):
        steps = loop if pass_no else segments
        for kind, seconds, run, xyz in plan:
            if kind in {"visit", "use_object"}:
                dest = Vector(xyz)
                path = network.route(pos,dest)
                if not path and (dest-pos).length>.45:
                    return None, ([],[])
                for a,b in zip(path,path[1:]):
                    if (a-b).length>.001:
                        steps.append(((a-b).length/(3.2 if run else 1.45),a,b,0))
                pos = dest
            if kind=="at_time":
                seconds = 0 if pass_no else max(0, seconds-sum(row[0] for row in steps))
            if seconds and kind not in {"signal","await","meet"}:
                steps.append((seconds,pos,Vector(xyz) if xyz and kind=="say" else pos,-1))
    if not loop:
        loop = [(1,pos,pos,-1)]
    return key, (segments,loop)


def schedule(actor, network):
    """Seconds, segment endpoints and look count. Match Lua's loop and return order."""
    points = stops(actor)
    if len(points)<2 or actor.obm.actor_lua or actor.obm_routine:
        return [], []
    actions = json.loads(actor.obm.patrol_stop_actions_json or "{}")
    speed = 3.2 if actor.obm.patrol_pace == "run" else 1.45
    def travel(a, b):
        if (a-b).length<.001:
            return []
        path = network.route(a,b)
        return [((q-p).length/speed, p, q, 0) for p,q in zip(path,path[1:]) if (q-p).length>.001]
    spawn = actor.matrix_world.translation
    approach = travel(spawn, points[0])
    if not approach and (spawn-points[0]).length>.45:
        return [], []
    order = list(range(len(points)))
    if actor.obm.patrol_mode == "return":
        order += order[-2:0:-1]
    loop = []
    for i, j in zip(order, order[1:]+[0]):
        p,q = points[i], points[j]
        action = actions.get(str(i), {})
        turns = action.get("turns", 0)
        duration = action.get("seconds", 1.25*turns)
        if duration:
            loop.append((duration,p,q,turns or -1))
        segments = travel(p,q)
        if not segments and (p-q).length>.001:
            return [], []
        loop.extend(segments)
    return approach, loop


def sample(plan, t):
    approach, loop = plan
    if not loop or sum(s[0] for s in loop) <= 0:
        return None
    t = max(0, t)
    lead = sum(s[0] for s in approach)
    if t >= lead:
        t = (t-lead) % sum(s[0] for s in loop)
        steps = loop
    else:
        steps = approach
    for seconds, a, b, turns in steps:
        if t < seconds:
            phase = t/seconds
            angle = math.atan2(a.x-b.x,b.y-a.y)
            if turns > 0:
                angle -= math.radians(55)*math.sin(math.pi*phase*turns)
            # Negative turns indicate an ordinary wait.
            moving = turns == 0 and a != b
            return (a.lerp(b,phase) if moving else a), angle, moving
        t -= seconds


def pose(mesh, position, yaw, seconds, run, moving):
    """Approximate limb rotations on a copy of the rest vertices, in local +Y."""
    import numpy as np
    v = np.empty((len(mesh.vertices),3), dtype=np.float32)
    mesh.vertices.foreach_get("co", v.ravel())
    x,y,z = v.T
    h = max(.01, float(z.max()))
    side = np.sign(x)
    reach = np.abs(x)/h
    phase = seconds*math.tau*(1.55 if run else 1.05)
    stride = (math.sin(phase) if moving else 0)*side
    # Lower the outstretched arms, then counter-swing around the shoulders.
    arm = np.clip((reach-.107)/.065,0,1)*np.clip((z/h-.38)*10,0,1)
    angle = arm*.47
    dx = np.abs(x)-.105*h
    dz = z-.8*h
    x[:] = side*(.105*h + dx*np.cos(angle)+dz*np.sin(angle))
    z[:] = .8*h + dz*np.cos(angle)-dx*np.sin(angle)
    leg = np.clip((.51-z/h)*14,0,1)*(1-arm)
    def swing(pivot, angle):
        c,s = np.cos(angle),np.sin(angle)
        v[:,1],v[:,2] = y*c-(z-pivot)*s, pivot+y*s+(z-pivot)*c
    bend = np.maximum(0,-side*math.cos(phase)) if moving else 0
    swing(.26*h, np.clip((.30-z/h)*14,0,1)*leg*bend*(1 if run else .52))
    swing(.49*h, -stride*leg*(.62 if run else .38))
    swing(.79*h, stride*arm*(.5 if run else .33))
    z[:] -= z.min()
    c,s = math.cos(yaw),math.sin(yaw)
    v[:,0],v[:,1] = x*c-y*s, x*s+y*c
    v += tuple(position)
    return v


def draw_actor(obj, plan, seconds):
    import gpu
    from gpu_extras.batch import batch_for_shader
    state = sample(plan, seconds)
    if not state or obj.type != "MESH" or not obj.data.vertices:
        return
    position, yaw, moving = state
    mesh = obj.data
    points = pose(mesh,position,yaw,seconds,obj.obm.patrol_pace=="run",moving)
    import numpy as np
    # Use loop indices so UV seams retain both texture coordinates.
    tris = mesh.loop_triangles
    slots = np.empty(len(tris), dtype=np.int32)
    loops = np.empty(len(tris)*3, dtype=np.int32)
    ids = np.empty(len(mesh.loops), dtype=np.int32)
    tris.foreach_get("material_index", slots)
    tris.foreach_get("loops", loops)
    mesh.loops.foreach_get("vertex_index", ids)
    uv = None
    if mesh.uv_layers.active:
        uv = np.empty((len(ids), 2), dtype=np.float32)
        mesh.uv_layers.active.data.foreach_get("uv", uv.ravel())
    for slot in np.unique(slots):
        indices = loops.reshape(-1, 3)[slots == slot].ravel()
        attrs = {"pos": points[ids[indices]]}
        mat = mesh.materials[int(slot)] if slot < len(mesh.materials) else None
        image = None
        if mat and mat.use_nodes and uv is not None:
            image = next((n.image for n in mat.node_tree.nodes if n.type == "TEX_IMAGE" and n.image), None)
        shader = gpu.shader.from_builtin("IMAGE" if image else "UNIFORM_COLOR")
        shader.bind()
        if image:
            shader.uniform_sampler("image", gpu.texture.from_image(image))
            attrs["texCoord"] = uv[indices]
        else:
            shader.uniform_float("color", tuple(mat.diffuse_color) if mat else (1, .69, .15, 1))
        batch_for_shader(shader, "TRIS", attrs).draw(shader)


_network = None
_plans = {}


@bpy.app.handlers.persistent
def invalidate(scene, depsgraph=None):
    global _network
    if depsgraph is None:
        _network = navigation._checked = None
        _plans.clear()
        return
    for update in depsgraph.updates:
        obj = update.id
        if isinstance(obj, bpy.types.Object) and obj.obm.role == "NAV":
            _network = navigation._checked = None
            _plans.clear()
            return


def draw(context, seconds):
    global _network
    import gpu
    if _network is None or _network.scene_id != context.scene.as_pointer():
        try:
            _network = navigation.Network(context.scene)
        except ValueError:
            return
        _plans.clear()
    test, mask = gpu.state.depth_test_get(), gpu.state.depth_mask_get()
    try:
        gpu.state.depth_test_set("LESS_EQUAL")
        gpu.state.depth_mask_set(True)
        for obj in context.visible_objects:
            p = obj.obm
            if p.role not in {"GUARD","TARGET","WORKER"} or p.actor_lua:
                continue
            if obj.obm_routine:
                _plans[obj.name] = routine_plan(obj,_network)
                draw_actor(obj,_plans[obj.name][1], seconds)
                continue
            if not p.patrol_curve:
                continue
            key = (tuple(tuple(v) for v in stops(obj)), tuple(obj.matrix_world.translation),
                   p.patrol_mode, p.patrol_pace, p.patrol_stop_actions_json)
            cached = _plans.get(obj.name)
            if not cached or cached[0]!=key:
                cached = _plans[obj.name] = (key, schedule(obj,_network))
            draw_actor(obj, cached[1], seconds)
    finally:
        gpu.state.depth_mask_set(mask)
        gpu.state.depth_test_set(test)


def register():
    bpy.utils.register_class(OBM_OT_draw_route)
    bpy.app.handlers.depsgraph_update_post.append(invalidate)
    bpy.app.handlers.load_post.append(invalidate)


def unregister():
    bpy.app.handlers.load_post.remove(invalidate)
    bpy.app.handlers.depsgraph_update_post.remove(invalidate)
    invalidate(None)
    bpy.utils.unregister_class(OBM_OT_draw_route)
