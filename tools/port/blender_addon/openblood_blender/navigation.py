"""Walkability checks shared by the exporter, patrol editor and viewport."""
from collections import deque
import heapq
from mathutils import Vector
from mathutils.bvhtree import BVHTree


def solid(obj):
    if obj.type != "MESH" or obj.name == "OBM_Scale_Agent47":
        return False
    if obj.get("obm_asset"):
        return bool(obj.get("obm_solid", True))
    if obj.obm.role in {"COL", "CONTAINER", "DOOR"}:
        return True
    return obj.obm.role in {"NONE", "MESH"} and obj.obm.collide and not obj.data.get("obm_preview")


def surfaces(scene):
    meshes = [o for o in scene.objects if o.type == "MESH" and o.visible_get() and o.obm.role == "NAV"]
    return [o for o in meshes if o.name == "nav_Auto"] or meshes


def triangles(obj):
    mesh = obj.data
    world = obj.matrix_world
    vertices = [world @ v.co for v in mesh.vertices]
    for tri in mesh.loop_triangles:
        yield tuple(vertices[i] for i in tri.vertices)


class Network:
    def __init__(self, scene):
        self.scene_id = scene.as_pointer()
        self.faces = [face for obj in surfaces(scene) for face in triangles(obj)]
        if len(self.faces) > 10000:
            raise ValueError("Navigation has more than 10,000 triangles. Increase the grid size.")
        self.centres = [sum(t, Vector()) / 3 for t in self.faces]
        self.adj = [dict() for _ in self.faces]
        self.bad = set()
        edges = {}
        for i, face in enumerate(self.faces):
            a, b, c = face
            if abs((b-a).cross(c-a).z) < 1e-7:
                self.bad.add(i)
            for k, p in enumerate(face):
                q = face[(k+1) % 3]
                key = tuple(sorted(tuple(round(x, 4) for x in pt) for pt in (p, q)))
                if key in edges:
                    j = edges[key]
                    if j < 0:
                        self.bad.add(i)
                        continue
                    self.adj[i][j] = self.adj[j][i] = (p+q)*.5
                    edges[key] = -1
                else:
                    edges[key] = i
        self.group = {}
        for i in range(len(self.faces)):
            if i in self.group:
                continue
            todo = deque([i])
            self.group[i] = i
            while todo:
                for j in self.adj[todo.popleft()]:
                    if j not in self.group:
                        self.group[j] = i
                        todo.append(j)
        self.tree = BVHTree.FromPolygons([p for face in self.faces for p in face],
                                         [(3*i, 3*i+1, 3*i+2) for i in range(len(self.faces))],
                                         all_triangles=True) if self.faces else None
        self.reachable = set()
        self.problems = []
        self.broken = []

    def locate(self, point):
        if self.tree:
            return self.tree.ray_cast(point + Vector((0, 0, .45)), (0, 0, -1), .9)[2]

    def route(self, start, end):
        """Route through the centres of shared edges, skipping clear straight sections."""
        a, b = self.locate(start), self.locate(end)
        if a is None or b is None or self.group[a] != self.group[b]:
            return []
        distances, prev, todo = {a: 0}, {}, [(0, a)]
        while todo:
            d, i = heapq.heappop(todo)
            if i == b:
                break
            if d > distances[i]:
                continue
            for j in self.adj[i]:
                cost = d + (self.centres[j]-self.centres[i]).length
                if cost < distances.get(j, float("inf")):
                    distances[j], prev[j] = cost, i
                    heapq.heappush(todo, (cost, j))
        path = [end]
        while b != a:
            path.append(self.adj[b][prev[b]])
            b = prev[b]
        path.append(start)
        path.reverse()
        # Smooth only over the same walkable sheet at the interpolated height.
        out = [path[0]]
        i = 0
        while i < len(path)-1:
            j = i+1
            while j+1 < len(path):
                p, q = path[i], path[j+1]
                steps = int((q-p).length/.12)+1
                if any(self.locate(p.lerp(q, k/steps)) is None for k in range(1, steps)):
                    break
                j += 1
            out.append(path[j])
            i = j
        return out

    def inspect(self, scene):
        from . import builder_custom, coords
        objects = [o for o in scene.objects if o.visible_get()]

        def issue(obj, message, severity="warning"):
            self.problems.append(dict(object=obj.name if obj else "", severity=severity, message=message))

        if self.bad or not self.faces:
            issue(None, "Navigation needs 1–10,000 nonvertical triangles with at most two faces per edge.", "error")
        for obj in objects:
            if obj.obm.role not in {"START", "GUARD", "WORKER", "TARGET", "EXIT", "ELEVATOR"}:
                continue
            p = obj.matrix_world.translation
            i = self.locate(p)
            if i is None:
                issue(obj, f"{obj.name} is off the walkable surface.")
                self.broken.append(p)
            if obj.obm.role == "START" and i is not None:
                self.reachable.add(self.group[i])
            if obj.obm.role not in {"GUARD", "WORKER", "TARGET"} or obj.obm.actor_lua:
                continue
            if obj.obm_routine:
                for step in obj.obm_routine.nodes:
                    if step.bl_idname != "OBM_RoutineStep" or step.kind not in {"visit", "use_object"} or not step.target:
                        continue
                    point = step.target.matrix_world.translation
                    j = self.locate(point)
                    if j is None or i is None or self.group[i] != self.group[j]:
                        issue(obj, f"{obj.name} cannot reach {step.target.name}.")
                        self.broken.append(point)
            elif obj.obm.patrol_curve:
                for k, raw in enumerate(builder_custom.extract_patrol_points(obj, keep_start=True)):
                    point = Vector(coords.glacier_to_blender(raw))
                    j = self.locate(point)
                    if j is None or i is None or self.group[i] != self.group[j]:
                        issue(obj, f"{obj.name} cannot reach stop {k}.")
                        self.broken.append(point)
        lifts = []
        for obj in objects:
            if obj.obm.role in {"ELEVATOR", "CLIMBABLE"}:
                stops = set()
                ladder = obj.obm.role == "CLIMBABLE"
                step = obj.obm.climb_height if ladder else obj.obm.elevator_floor_height
                for floor in range(2 if ladder else obj.obm.elevator_floors):
                    p = obj.matrix_world.translation + Vector((0, 0, floor*step))
                    i = self.locate(p)
                    if i is None:
                        issue(obj, f"{obj.name} floor {floor+1} is off the walkable surface.")
                        self.broken.append(p)
                    else:
                        stops.add(self.group[i])
                lifts.append(stops)
        for _ in lifts:
            for stops in lifts:
                if stops & self.reachable:
                    self.reachable.update(stops)
        isolated = set(self.group.values()) - self.reachable
        if isolated:
            issue(None, f"{len(isolated)} navigation island(s) unreachable from the player start.")
        for obj in objects:
            if obj.obm.role in {"TARGET", "EXIT"} and self.group.get(self.locate(obj.matrix_world.translation)) in isolated:
                issue(obj, f"{obj.name} is on an inaccessible floor.")
        return self.problems


_checked = None


def analyze(scene):
    global _checked
    try:
        _checked = Network(scene)
        return _checked.inspect(scene)
    except ValueError as exc:
        _checked = None
        return [dict(severity="error", object="", message=str(exc))]


def draw(context, shader, batch):
    s = context.scene.obm
    if s.show_collision:
        for obj in context.visible_objects:
            if not solid(obj):
                continue
            obj = obj.evaluated_get(context.evaluated_depsgraph_get())
            points = [obj.matrix_world @ v.co for v in obj.data.vertices]
            if not points or not obj.data.edges:
                continue
            shader.bind()
            shader.uniform_float("color", (.15, .76, 1, .45))
            batch(shader, "LINES", {"pos": points}, indices=[tuple(e.vertices) for e in obj.data.edges]).draw(shader)
    if s.show_access and _checked and _checked.scene_id == context.scene.as_pointer():
        for ok, color in [(True, (.05, .86, .35, .29)), (False, (1, .08, .03, .57))]:
            points = [p for i, face in enumerate(_checked.faces)
                      if ((_checked.group[i] in _checked.reachable and i not in _checked.bad) == ok) for p in face]
            if points:
                shader.bind()
                shader.uniform_float("color", color)
                batch(shader, "TRIS", {"pos": points}).draw(shader)
        if _checked.broken:
            lines = [p+Vector(offset) for p in _checked.broken for offset in
                     [(-.3, 0, 0), (.3, 0, .6), (.3, 0, 0), (-.3, 0, .6)]]
            shader.bind()
            shader.uniform_float("color", (1, .05, .04, 1))
            batch(shader, "LINES", {"pos": lines}).draw(shader)
