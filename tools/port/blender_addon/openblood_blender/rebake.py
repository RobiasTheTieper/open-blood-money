"""Bakes only the light that a change can have reached.

Every bake leaves its raw results in a folder, together with what lit them: a hash, a place and a size for each face
of the scenery, every lamp, and the settings. The next bake compares that with the scene as it is now. A place needs
new light if it can see enough of what came or went, if something moved into or out of its way to a lamp, if a lamp
that lights it changed, or if it sees a place where one of those is true. Everything else keeps its stored light.

Results are close to those of a complete bake, not the same: a change that makes less than about SHARE of the light in
a place is left out. settings.bake_reuse = False bakes everything again.
"""
from collections import defaultdict
from contextlib import contextmanager
from hashlib import blake2b
import math
import os
from pathlib import Path

import bpy
from mathutils import Vector
from mathutils.bvhtree import BVHTree
import numpy as np

VERSION = 1  # raise it when a bake of the same scene comes out differently
CELL = 1.  # metres; surfaces in one cell that face the same way are decided together
SHARE = .01  # of the light in a place
DIFFERS = .5  # how much of its light a surface may lose or gain when what it sees is another thing
DARK = .004  # light that nobody notices, in the game's units
TYPICAL = .3  # light in a lit room
SOLID = .03  # square metres; smaller faces do not hide a change
GROWS = 4 << 30  # bytes in the folder before the oldest results go
ORIGIN = np.array((.137, .211, .319))  # keeps walls and floors at round numbers off the borders of the cells

_STEP = np.uint64(0x9E3779B97F4A7C15)
_ONE, _TWO = np.uint64(0xBF58476D1CE4E5B9), np.uint64(0x94D049BB133111EB)


def mix(x):
    """Spreads 64-bit numbers (splitmix64)."""
    x = np.asarray(x).astype(np.uint64)
    with np.errstate(over="ignore"):
        x = x + _STEP
        x = (x ^ (x >> np.uint64(30))) * _ONE
        x = (x ^ (x >> np.uint64(27))) * _TWO
        return x ^ (x >> np.uint64(31))


def digest(*parts):
    state = blake2b(digest_size=16)
    for part in parts:
        state.update(part if isinstance(part, bytes) else part.tobytes() if isinstance(part, np.ndarray)
                     else repr(part).encode())
        state.update(b"\0")
    return state.hexdigest()


def number(text):
    return np.uint64(int(text[:16], 16))


# What a material does to light


class Keys:
    """Hashes of materials, lamps and pictures by what they contain. Each is worked out once."""

    def __init__(self):
        self.done = {}

    def _once(self, item, make):
        key = item.as_pointer()
        if key not in self.done:
            self.done[key] = "cycle"
            self.done[key] = make(item)
        return self.done[key]

    def image(self, image):
        def make(image):
            about = image.colorspace_settings.name, image.alpha_mode, tuple(image.size), image.source
            if image.packed_file and not image.is_dirty:
                return digest(about, image.packed_file.data)
            path = bpy.path.abspath(image.filepath, library=image.library) if image.filepath else ""
            if path and not image.is_dirty and os.path.isfile(path):
                return digest(about, Path(path).read_bytes())
            if image.source in {"GENERATED", "FILE"} and image.has_data:
                pixels = np.empty(len(image.pixels), dtype=np.float32)
                image.pixels.foreach_get(pixels)
                return digest(about, pixels)
            return digest(about, path)
        return self._once(image, make)

    def value(self, value):
        if isinstance(value, (str, bool, int, float, type(None))):
            return value
        if isinstance(value, bpy.types.Image):
            return self.image(value)
        if isinstance(value, bpy.types.NodeTree):
            return self.tree(value)
        if isinstance(value, bpy.types.ID):
            return value.name_full
        if isinstance(value, bpy.types.ColorRamp):
            return (value.color_mode, value.interpolation, value.hue_interpolation,
                    [(e.position, tuple(e.color)) for e in value.elements])
        if isinstance(value, bpy.types.CurveMapping):
            return [[(tuple(p.location), p.handle_type) for p in curve.points] for curve in value.curves]
        if isinstance(value, (set, frozenset)):
            return sorted(value)
        if hasattr(value, "__len__") and not isinstance(value, bpy.types.bpy_struct):
            return [self.value(v) for v in value]
        return None

    def values(self, item, base):
        """Every setting of an item that its base type doesn't have."""
        skip = set(base.bl_rna.properties.keys())
        return [(p.identifier, self.value(getattr(item, p.identifier))) for p in item.bl_rna.properties
                if p.identifier not in skip and p.type != "COLLECTION"]

    def tree(self, tree):
        def make(tree):
            # Nodes that lead nowhere do nothing.
            into = defaultdict(list)
            for link in tree.links:
                if not link.is_muted:
                    into[link.to_node].append(link)
            ends = [n for n in tree.nodes if n.bl_idname == "NodeGroupOutput" or getattr(n, "is_active_output", False)]
            order, queue = {n: i for i, n in enumerate(ends)}, list(ends)
            links = []
            while queue:
                node = queue.pop(0)
                for link in sorted(into[node], key=lambda l: (l.to_socket.identifier, l.from_node.name)):
                    if link.from_node not in order:
                        order[link.from_node] = len(order)
                        queue.append(link.from_node)
                    links.append((order[link.from_node], link.from_socket.identifier, order[node],
                                  link.to_socket.identifier))
            nodes = []
            for node in order:
                sockets = [(s.identifier, self.value(s.default_value)) for s in (*node.inputs, *node.outputs)
                           if not (s.is_linked and not s.is_output) and hasattr(s, "default_value")]
                nodes.append((node.bl_idname, node.mute, self.values(node, bpy.types.Node), sockets))
            return digest(nodes, links)
        return self._once(tree, make)

    def material(self, mat):
        """The hash of a material, and how much light it gives off itself."""
        if not mat:
            return digest("none"), 0.
        if not mat.node_tree or not getattr(mat, "use_nodes", True):
            return digest(tuple(mat.diffuse_color)), 0.

        def make(mat):
            glow = 0.
            for node in mat.node_tree.nodes:
                names = {"BSDF_PRINCIPLED": ("Emission Strength", "Emission Color"),
                         "EMISSION": ("Strength", "Color")}.get(node.type)
                if names and all(n in node.inputs for n in names):
                    strength, colour = (node.inputs[n] for n in names)
                    glow = max(glow, (max(1, strength.default_value) if strength.is_linked else strength.default_value)
                               * (1 if colour.is_linked else max(colour.default_value[:3])))
            return self.tree(mat.node_tree), float(glow)
        return self._once(mat, make)

    def lamp(self, obj):
        data = obj.data
        matrix = tuple(round(v, 4) for row in obj.matrix_world for v in row)
        return digest(data.type, matrix, self.values(data, bpy.types.ID), data.color[:],
                      self.tree(data.node_tree) if data.node_tree else "",
                      [getattr(obj, f"visible_{ray}") for ray in ("diffuse", "glossy", "transmission")],
                      [getattr(data.cycles, name, None) for name in ("cast_shadow", "max_bounces",
                                                                    "use_multiple_importance_sampling")])


# What there is to see


def corners(mesh, matrix):
    """The corners of a mesh's faces in the world, one after the other, and how many each face has."""
    points = np.empty((len(mesh.vertices), 3), dtype=np.float32)
    mesh.vertices.foreach_get("co", points.ravel())
    world = np.array(matrix, dtype=np.float64)
    points = points @ world[:3, :3].T + world[:3, 3]
    index = np.empty(len(mesh.loops), dtype=np.int32)
    mesh.loops.foreach_get("vertex_index", index)
    counts = np.empty(len(mesh.polygons), dtype=np.int32)
    mesh.polygons.foreach_get("loop_total", counts)
    return points[index], counts


def grid(points):
    """A hash of each point. Points a tenth of a millimetre apart have different ones."""
    q = np.round(points * 1e4).astype(np.int64).astype(np.uint64)
    return mix(q[:, 0] ^ mix(q[:, 1] ^ mix(q[:, 2])))


def vectors(points, counts, starts):
    """The normal of every face, as long as its area."""
    first = np.repeat(points[starts], counts, axis=0)
    here = points - first
    after = np.arange(1, len(points) + 1)
    after[starts + counts - 1] = starts
    return np.add.reduceat(np.cross(here, points[after] - first), starts, axis=0) / 2


def halve(a, b, c, step):
    """Points spread over triangles, no further than about `step` apart, and the triangle of each."""
    longest = np.sqrt(np.max([((p - q) ** 2).sum(axis=1) for p, q in ((a, b), (b, c), (c, a))], axis=0))
    cuts = np.clip(np.ceil(longest / step), 1, 64).astype(int)
    points, owner = [], []
    for n in np.unique(cuts):
        i, j = np.meshgrid(np.arange(n), np.arange(n), indexing="ij")
        up = i + j < n
        down = i + j < n - 1
        u = np.concatenate([(i[up] + 1 / 3) / n, (i[down] + 2 / 3) / n])
        v = np.concatenate([(j[up] + 1 / 3) / n, (j[down] + 2 / 3) / n])
        which = np.flatnonzero(cuts == n)
        p = (a[which, None] + (b - a)[which, None] * u[None, :, None] + (c - a)[which, None] * v[None, :, None])
        points.append(p.reshape(-1, 3))
        owner.append(np.repeat(which, len(u)))
    return np.concatenate(points), np.concatenate(owner)


def spots(points, counts, normals=None):
    """Points on faces that speak for them: the middle of a small one, several across a large one.
    Returns the points and the face of each."""
    starts = np.concatenate([[0], np.cumsum(counts)[:-1]]).astype(np.int64)
    middle = np.add.reduceat(points, starts, axis=0) / counts[:, None]
    size = np.maximum.reduceat(points, starts, axis=0) - np.minimum.reduceat(points, starts, axis=0)
    large = np.flatnonzero(size.max(axis=1) > CELL)
    small = np.setdiff1d(np.arange(len(counts)), large)
    if not len(large):
        return middle, small
    # A fan of a face that isn't convex leaves it, but not its plane, so the cells are still near.
    face = np.repeat(large, counts[large] - 2)
    corner = np.concatenate([np.arange(1, n - 1) for n in counts[large]])
    a, b, c = points[starts[face]], points[starts[face] + corner], points[starts[face] + corner + 1]
    extra, owner = halve(a, b, c, CELL * .7)
    return np.concatenate([middle[small], extra]), np.concatenate([small, face[owner]])


def cells(points, normals):
    """The cell of each point, and of the side that it faces."""
    at = np.floor(points / CELL + ORIGIN).astype(np.int64) + (1 << 19)
    axis = np.abs(normals).argmax(axis=1)
    side = axis * 2 + (normals[np.arange(len(normals)), axis] < 0)
    return (at[:, 0] << 43) | (at[:, 1] << 23) | (at[:, 2] << 3) | side


LAMP = [("key", "U32"), ("kind", "U8"), ("at", "f8", 3), ("way", "f8", 3), ("power", "f8"), ("size", "f8"), ("cone", "f8")]


class Scenery:
    """Everything that takes part in a bake, as it is now."""

    def __init__(self, context, geometry, keys=None):
        self.keys = keys = keys or Keys()
        scene = context.scene
        settings = scene.obm
        self.gain = settings.light_scale / 25
        graph = context.evaluated_depsgraph_get()
        face, lo, hi, area, glow, normal, points, counts, solid = ([] for _ in range(9))
        for obj in sorted(geometry, key=lambda o: o.name):
            if obj.hide_render or not obj.data.polygons:
                continue
            shaped = obj.modifiers or obj.data.shape_keys
            owner = obj.evaluated_get(graph) if shaped else obj
            mesh = owner.to_mesh() if shaped else obj.data
            try:
                if not mesh.polygons:
                    continue
                p, n = corners(mesh, obj.matrix_world)
                index = np.zeros(len(n), dtype=np.int32)
                mesh.polygons.foreach_get("material_index", index)
            finally:
                if shaped:
                    owner.to_mesh_clear()
            starts = np.concatenate([[0], np.cumsum(n)[:-1]]).astype(np.int64)
            mats = [keys.material(slot.material) for slot in obj.material_slots] or [keys.material(None)]
            index = np.minimum(index, len(mats) - 1)
            seen = [getattr(obj, f"visible_{ray}") for ray in ("diffuse", "glossy", "transmission", "shadow")]
            flags = number(digest(seen))
            with np.errstate(over="ignore"):
                h = np.add.reduceat(grid(p), starts)
                h = mix(h ^ np.array([number(m[0]) for m in mats], dtype=np.uint64)[index] ^ flags)
            v = vectors(p, n, starts)
            size = np.linalg.norm(v, axis=1)
            face.append(h)
            lo.append(np.minimum.reduceat(p, starts))
            hi.append(np.maximum.reduceat(p, starts))
            area.append(size)
            glow.append(1 + np.array([m[1] for m in mats])[index] * self.gain / (TYPICAL / 2))
            normal.append(v / np.maximum(size, 1e-12)[:, None])
            points.append(p)
            counts.append(n)
            solid.append((size > SOLID) & bool(seen[0] and seen[3]))
        if not face:
            raise ValueError("There is no visible scenery")
        # `glow` is how bright a face is next to one in a lit room.
        self.face, self.lo, self.hi, self.area, self.glow, self.normal = (
            np.concatenate(k) for k in (face, lo, hi, area, glow, normal))
        self.points, self.counts, self.solid = (np.concatenate(k) for k in (points, counts, solid))
        lamps = []
        for obj in sorted(scene.objects, key=lambda o: o.name):
            if (obj.type != "LIGHT" or obj.hide_render or obj.obm.role not in {"NONE", "LIGHT"}
                    or obj.obm.light_dynamic or not obj.visible_get()):
                continue
            data = obj.data
            power = data.energy * max(data.color) * 2 ** getattr(data, "exposure", 0)
            size = {"SUN": 0, "AREA": max(data.size, data.size_y) / 2 if data.type == "AREA" else 0}.get(
                data.type, getattr(data, "shadow_soft_size", 0))
            cone = math.cos(data.spot_size / 2) if data.type == "SPOT" else -1
            lamps.append((keys.lamp(obj), data.type, tuple(obj.matrix_world.translation),
                          tuple((obj.matrix_world.to_3x3() @ Vector((0, 0, -1))).normalized()), power, size, cone))
        self.lamps = np.array(lamps, dtype=LAMP)
        cycles = scene.cycles
        world = scene.world
        self.about = digest(
            VERSION, bpy.app.version[:2], settings.bake_samples, settings.bake_indirect,
            settings.bake_bounces if settings.bake_indirect else 0, round(settings.bake_distance, 5),
            [getattr(cycles, name, None) for name in (
                "glossy_bounces", "transmission_bounces", "transparent_max_bounces", "sample_clamp_direct",
                "sample_clamp_indirect", "caustics_reflective", "caustics_refractive", "blur_glossy")],
            (keys.tree(world.node_tree) if world.node_tree else tuple(world.color)) if world else "")
        with np.errstate(over="ignore"):
            self.id = digest(self.about, mix(self.face).sum(), len(self.face), sorted(self.lamps["key"].tolist()))
        self._groups = self._tree = None

    def save(self, path):
        write(path, face=self.face, lo=self.lo.astype(np.float32), hi=self.hi.astype(np.float32),
              area=self.area.astype(np.float32), glow=self.glow.astype(np.float32), lamps=self.lamps, about=np.array(self.about))

    @property
    def groups(self):
        """The surfaces of each cell that face the same way: key, corners, area, and three points with their normals."""
        if self._groups is None:
            at, owner = spots(self.points, self.counts)
            normal = self.normal[owner]
            area = (self.area / np.maximum(np.bincount(owner, minlength=len(self.counts)), 1))[owner]
            key = cells(at, normal)
            order = np.argsort(key, kind="stable")
            key, at, normal, area = key[order], at[order], normal[order], area[order]
            starts = np.flatnonzero(np.r_[True, key[1:] != key[:-1]])
            size = np.diff(np.r_[starts, len(key)])
            some = starts[:, None] + (size[:, None] * np.array((.17, .5, .83))).astype(np.int64)
            self._groups = dict(key=key[starts], lo=np.minimum.reduceat(at, starts), hi=np.maximum.reduceat(at, starts),
                                area=np.add.reduceat(area, starts), at=at[some], normal=normal[some])
        return self._groups

    @property
    def tree(self):
        """Tells what hides a change. Only faces large enough to do so are in it."""
        if self._tree is None:
            starts = np.concatenate([[0], np.cumsum(self.counts)[:-1]]).astype(np.int64)
            which = np.flatnonzero(self.solid)
            keep = np.repeat(self.solid, self.counts)
            index = np.cumsum(keep) - 1
            faces = [range(a, a + n) for a, n in zip(index[starts[which]].tolist(), self.counts[which].tolist())]
            self._tree = BVHTree.FromPolygons(self.points[keep].tolist(), faces) if faces else False
        return self._tree

    def free(self, start, end, short=0.):
        """Whether nothing solid lies between two points, except in the last `short` metres."""
        if not self.tree:
            return True
        way = Vector(end) - Vector(start)
        return self.clear(start, way, way.length - short)

    def clear(self, start, way, far):
        """Whether nothing solid lies on the first `far` metres of a way."""
        return far <= .01 or far > .01 and (not self.tree or self.tree.ray_cast(start, way, far)[0] is None)


# What changed


AIMS = np.array(((0, 0, 0), (.7, -.6, .8), (-.6, .7, -.8)))  # where to look in a box, in parts of its half


def clusters(lo, hi, area, glow, facing=None):
    """Boxes round what changed, few enough to look at one by one, how large and bright each looks from a side, and the
    only side that it is seen from, or zero. `facing` keeps surfaces apart that face different ways."""
    size = CELL
    middle = (lo + hi) / 2
    while True:
        at = np.floor(middle / size).astype(np.int64)
        large = (hi - lo).max(axis=1) > 2 * size
        at = at.astype(np.uint64)
        key = mix(at[:, 0] ^ mix(at[:, 1] ^ mix(at[:, 2])))
        if facing is not None:
            key = mix(key ^ (facing @ (1, 3, 9)).astype(np.int64).astype(np.uint64))
        key[large] = mix(np.arange(large.sum()))
        order = np.argsort(key, kind="stable")
        starts = np.flatnonzero(np.r_[True, key[order][1:] != key[order][:-1]])
        if len(starts) <= 1500 or size > 1000:
            lo, hi = np.minimum.reduceat(lo[order], starts), np.maximum.reduceat(hi[order], starts)
            whole = np.add.reduceat(area[order], starts)
            bright = np.add.reduceat((area * glow)[order], starts) / np.maximum(whole, 1e-12)
            # A shelf hides no more than its outline, however many books are in it.
            a, b, c = (hi - lo).T
            if facing is None:
                return lo, hi, np.minimum(whole / 2, a * b + b * c + c * a) * bright, np.zeros(lo.shape)
            return lo, hi, whole * bright, facing[order][starts]
        size *= 2


def brightness(lamps, gain, at, normal):
    """The light of each lamp on each point if nothing is in between: an array of points by lamps."""
    way = lamps["at"][None] - at[:, None]
    far = np.maximum((way ** 2).sum(axis=2), .01)
    way /= np.sqrt(far)[:, :, None]
    sun = lamps["kind"] == "SUN"
    way[:, sun] = -lamps["way"][sun]
    light = lamps["power"] / (4 * math.pi ** 2 * far)
    light[:, sun] = lamps["power"][sun] / math.pi
    along = -(way * lamps["way"]).sum(axis=2)
    area, spot = lamps["kind"] == "AREA", lamps["kind"] == "SPOT"
    light[:, area] *= 4 * np.maximum(along[:, area], 0)
    light[:, spot] *= along[:, spot] > lamps["cone"][spot] - .02
    # A surface that faces away still takes light from a lamp as large as this from its edge.
    facing = (way * normal[:, None]).sum(axis=2)
    return light * np.where(facing > -.3, np.maximum(facing, .1), 0) * gain


class Change:
    """Where the light may differ between a stored state of the scene and the scenery as it is now."""

    def __init__(self, old, now):
        self.now = now
        self.everything = str(old["about"]) != now.about
        if self.everything:
            return
        gone = ~np.isin(old["face"], now.face)
        new = ~np.isin(now.face, old["face"])
        lo, hi, area, glow = (np.concatenate([old[k][gone], getattr(now, k)[new]]) for k in ("lo", "hi", "area", "glow"))
        self.faces = int(gone.sum() + new.sum())
        lamps = old["lamps"]
        same = np.isin(now.lamps["key"], lamps["key"])
        moved = np.concatenate([lamps[~np.isin(lamps["key"], now.lamps["key"])], now.lamps[~same]])
        self.lamps = len(moved)
        self.everything = area.sum() > .25 * now.area.sum()
        if self.everything or not (self.faces or self.lamps):
            return
        g = now.groups
        self.count = len(g["key"])
        self.stirred = np.zeros(self.count)  # how much the light may have changed, 1 for all of it in a lit room
        self.boxes = np.zeros((0, 3)), np.zeros((0, 3)), np.zeros(0), np.zeros((0, 3))
        if self.faces:
            self.boxes = clusters(lo, hi, area, glow)
            self.stirred = self.seen(self.boxes, g["lo"], g["hi"], g["at"], g["normal"])
            self.shadows(now.lamps[same])
        if self.lamps:
            self.lit(moved)
        # Surfaces with other light than before light up others.
        bright = self.stirred > .1
        if bright.any():
            flat = np.round(g["normal"][bright])
            flat[(np.abs(g["normal"][bright]).max(axis=2) < .99).any(axis=1) | (flat != flat[:, :1]).any(axis=(1, 2))] = 0
            boxes = clusters(g["lo"][bright], g["hi"][bright], g["area"][bright], self.stirred[bright], flat[:, 0])
            boxes = [k[boxes[2] > SHARE] for k in boxes]
            still = np.flatnonzero(self.stirred == 0)
            self.stirred[still] = self.seen(boxes, *(g[k][still] for k in ("lo", "hi", "at", "normal")), enough=SHARE)
            self.boxes = tuple(np.concatenate(pair) for pair in zip(self.boxes, boxes))
        self.known = self.stirred > 0

    def seen(self, boxes, from_lo, from_hi, at, normal, least=SHARE, enough=math.inf):
        """How much the clusters may change the light in each of some boxes, or 0 where that is less than `least`.
        Stops looking when it has found `enough`."""
        result = np.zeros(len(at))
        lo, hi, view, facing = boxes
        middle, half = (lo + hi) / 2, (hi - lo) / 2
        back = np.where(facing > 0, lo * facing, hi * facing).sum(axis=1)
        for first in range(0, len(at), 2048):
            part = slice(first, first + 2048)
            gap = np.maximum(0, np.maximum(lo[None] - from_hi[part, None], from_lo[part, None] - hi[None]))
            share = view / (view + math.pi * (gap ** 2).sum(axis=2) + 1e-12)
            if normal is not None:
                # Something behind a surface does not light it.
                n, p = normal[part], at[part]
                reach = (np.einsum("gsk,ck->gsc", n, middle) - (n * p).sum(axis=2)[:, :, None]
                         + np.einsum("gsk,ck->gsc", np.abs(n), half)).max(axis=1)
                share[reach < .005] = 0
            # Nor does the back of one.
            front = np.maximum(facing, 0) @ from_hi[part].T + np.minimum(facing, 0) @ from_lo[part].T
            share[((front.T < back + .005) & facing.any(axis=1))] = 0
            share *= DIFFERS
            share[share < least / 8] = 0
            total = share.sum(axis=1)
            for i in np.flatnonzero(total > least).tolist():
                order = np.argsort(-share[i])[:24]
                close = share[i, order]
                left, found = float(close.sum()), 0.
                touches = gap[i, order].max(axis=1) < .02
                start, way, far = self.aim(at[first + i], None if normal is None else normal[first + i],
                                           middle[order], half[order], facing[order], back[order])
                for j, more in enumerate(close.tolist()):
                    if found > enough or found + left <= least:
                        break
                    left -= more
                    if touches[j] or any(self.now.clear(*ray) for ray in zip(start, way[j], far[j])):
                        found += more
                if found > least:
                    result[first + i] = min(1., found)
        return result

    @staticmethod
    def aim(at, normal, middle, half, facing, back):
        """Rays from three points to some boxes that end where they enter them: starts, ways and lengths. The length is
        nan if one of the two is behind the other."""
        start = at if normal is None else at + normal * .02
        way = middle[:, None] + half[:, None] * AIMS - start
        far = np.linalg.norm(way, axis=2)
        inside = (half[:, None] * (1 + np.sign(way) * AIMS) / np.maximum(np.abs(way), 1e-9)).min(axis=2)
        length = far * (1 - inside) - .02
        if normal is not None:
            behind = (way * normal).sum(axis=2) + (half[:, None] * np.abs(normal)).sum(axis=2) < 0
            length[behind] = np.nan
        length[(start @ facing.T).T < back[:, None]] = np.nan
        return start.tolist(), way.tolist(), length.tolist()

    def shadows(self, lamps):
        """Finds what changed on the way from a surface to a lamp."""
        g = self.now.groups
        at, normal = g["at"][:, 1], g["normal"][:, 1]
        lo, hi, view, _ = self.boxes
        middle, half = (lo + hi) / 2, (hi - lo) / 2
        for lamp in lamps:
            sun = lamp["kind"] == "SUN"
            # Only what the lamp shines at casts a shadow.
            towards = middle - lamp["way"] * 500 if sun else np.broadcast_to(lamp["at"], middle.shape)
            span = np.linalg.norm(towards - middle, axis=1)
            hits = brightness(lamp[None], self.now.gain, middle, (towards - middle) / np.maximum(span, 1e-6)[:, None])[:, 0]
            lit = [j for j in np.flatnonzero(hits > DARK).tolist()
                   if any(self.now.free(Vector(middle[j] + half[j] * aim), Vector(towards[j]), lamp["size"] + .1)
                          for aim in AIMS)]
            if not lit:
                continue
            light = brightness(lamp[None], self.now.gain, at, normal)[:, 0]
            near = np.flatnonzero(light > DARK)
            wide = lamp["size"] + .03
            p = at[near]
            way = np.broadcast_to(-lamp["way"] * 500, p.shape) if sun else lamp["at"] - p
            # Where the line enters and leaves each box, as a part of its length.
            step = np.where(np.abs(way) < 1e-9, 1e-9, way)[:, None]
            a = (lo[None, lit] - wide - p[:, None]) / step
            b = (hi[None, lit] + wide - p[:, None]) / step
            enter = np.maximum(np.minimum(a, b).max(axis=2), 0)
            leave = np.maximum(a, b).min(axis=2)
            hit = (enter <= leave) & (leave > 0) & (enter < 1)
            # A shadow grows with the distance from what casts it. A small one changes little of a surface.
            grows = np.ones(enter.shape) if sun else np.maximum(1 - enter, .05) ** -2
            share = np.minimum(1, hit * view[lit] * grows / np.maximum(g["area"][near], .25)[:, None]).sum(axis=1)
            strength = np.minimum(light[near] / TYPICAL, 8) * np.minimum(share, 1)
            first = np.where(hit, enter, 1).min(axis=1)
            for i in np.flatnonzero((strength > SHARE) & (strength > self.stirred[near])).tolist():
                if self.now.free(Vector(p[i] + normal[near[i]] * .02), Vector(p[i] + way[i] * first[i])):
                    self.stirred[near[i]] = strength[i]

    def lit(self, lamps):
        """Finds what a lamp lights or did light."""
        g = self.now.groups
        for k in range(3):
            at, normal = g["at"][:, k], g["normal"][:, k]
            light = brightness(lamps, self.now.gain, at, normal)
            for i, j in np.argwhere(light > DARK).tolist():
                strength = min(8., light[i, j] / TYPICAL)
                if strength <= self.stirred[i]:
                    continue
                lamp = lamps[j]
                end = at[i] - lamp["way"] * 500 if lamp["kind"] == "SUN" else lamp["at"]
                if self.now.free(Vector(at[i] + normal[i] * .02), Vector(end), lamp["size"] + .1):
                    self.stirred[i] = max(self.stirred[i], strength, .02)

    @property
    def nothing(self):
        return not self.everything and not (self.faces or self.lamps)

    def at(self, points, normals):
        """Which of some points on the scenery need new light."""
        if self.everything or self.nothing:
            return np.full(len(points), self.everything)
        key, known = self.now.groups["key"], self.known
        want = cells(points, normals)
        where = np.minimum(np.searchsorted(key, want), len(key) - 1)
        result = known[where]
        # A point that faces another way than the scenery there takes the answer of the whole cell.
        lost = np.flatnonzero(key[where] != want)
        if len(lost):
            low = want[lost] >> 3 << 3
            first, last = np.searchsorted(key, low), np.searchsorted(key, low + 8)
            any_known = np.concatenate([[0], np.cumsum(known)])
            result[lost] = (first == last) | (any_known[last] > any_known[first])
        return result

    def faces_at(self, points, counts, normals):
        """The same for whole faces, given by their corners. `normals` has one entry per face."""
        at, owner = spots(points, counts)
        result = np.zeros(len(counts), dtype=bool)
        result[owner[self.at(at, normals[owner])]] = True
        return result

    def around(self, point, box=None):
        """Whether a picture taken at a point can show the change."""
        if self.everything or self.nothing:
            return self.everything
        point = np.asarray(point, dtype=float)
        if box is not None and np.any(np.all((self.boxes[0] <= box[1]) & (self.boxes[1] >= box[0]), axis=1)):
            return True
        return bool(self.seen(self.boxes, point[None], point[None], np.tile(point, (1, 3, 1)), None, .001, .001)[0])


# Where the results are


def write(path, **arrays):
    part = path.with_suffix(".part")
    with open(part, "wb") as out:
        np.savez(out, **arrays)
    os.replace(part, path)


class Store:
    """The folder with the results of earlier bakes. Each names the state of the scene that lit it."""

    def __init__(self, folder, read=True):
        self.folder = Path(folder)
        self.read = read

    def path(self, kind, key):
        return self.folder / f"{kind}-{key}.npz"

    def load(self, kind, key):
        path = self.path(kind, key)
        if not self.read or not path.is_file():
            return None
        try:
            with np.load(path, allow_pickle=False) as data:
                result = {name: data[name] for name in data.files}
            os.utime(path)
            return result
        except (OSError, ValueError, KeyError, EOFError):  # cut short or from something else
            return None

    def save(self, kind, key, scenery, **arrays):
        self.folder.mkdir(parents=True, exist_ok=True)
        note = self.folder / "README.txt"
        if not note.exists():
            note.write_text("Light from earlier bakes, so that the next one can leave out what has not changed.\n"
                            "Open Blood Money's Blender add-on makes this folder again if it is deleted.\n", encoding="utf-8")
        state = self.path("state", scenery.id)
        if not state.exists():
            scenery.save(state)
        write(self.path(kind, key), state=np.array(scenery.id), **arrays)

    def tidy(self):
        """Drops the oldest results if there are too many, and the states that no result needs."""
        files = sorted(((p.stat().st_mtime, p.stat().st_size, p) for p in self.folder.glob("*-*.npz")
                        if not p.name.startswith("state-")), reverse=True)
        total, needed = 0, set()
        for _, size, path in files:
            total += size
            if total > GROWS:
                path.unlink(missing_ok=True)
                continue
            try:
                with np.load(path, allow_pickle=False) as data:
                    needed.add(f"state-{data['state']}.npz")
            except (OSError, ValueError, KeyError, EOFError):
                path.unlink(missing_ok=True)
        for path in self.folder.glob("state-*.npz"):
            if path.name not in needed:
                path.unlink(missing_ok=True)


def folder(settings):
    """Where the results go, or None for a file that has not been saved yet."""
    path = settings.bake_cache
    if not path or path.startswith("//") and not bpy.data.filepath:
        return None
    return Path(bpy.path.abspath(path))


class Session:
    """What one bake, or several of a scene that stays the same, can take over from earlier ones."""

    def __init__(self, context, geometry):
        settings = context.scene.obm
        place = folder(settings)
        self.store = Store(place, settings.bake_reuse) if place else None
        self.scenery = Scenery(context, geometry) if place else None
        self.keys = self.scenery.keys if place else Keys()
        self.changes = {}
        self.lines = []

    def load(self, kind, key):
        """A stored result and what changed since then, or two times None."""
        found = self.store and self.store.load(kind, key)
        if not found:
            return None, None
        state = str(found["state"])
        if state not in self.changes:
            old = None if state == self.scenery.id else self.store.load("state", state)
            if state != self.scenery.id and not old:
                return None, None
            self.changes[state] = Change(old, self.scenery) if old else Same()
        return found, self.changes[state]

    def like(self, kind, name, want, size):
        """The keys of stored results that have the most in common with some hashes, best first."""
        found = []
        for path in self.store.folder.glob(f"{kind}-*.npz") if self.store and self.store.read else ():
            try:
                with np.load(path, allow_pickle=False) as data:
                    if name in data.files and int(data["size"]) == size:
                        count = int(np.isin(want, data[name]).sum())
                        if count:
                            found.append((count, path.stat().st_mtime, path.stem.partition("-")[2]))
            except (OSError, ValueError, KeyError, EOFError):
                continue
        return [key for _, _, key in sorted(found, reverse=True)]

    def save(self, kind, key, **arrays):
        if self.store:
            self.store.save(kind, key, self.scenery, **arrays)

    def shape(self, obj, *more):
        """A hash of an object's form and materials, the same wherever it stands and whichever way it is turned."""
        mesh = obj.data
        world = np.array(obj.matrix_world.to_3x3(), dtype=np.float64)
        _, scale, turn = np.linalg.svd(world)
        points, counts = corners(mesh, np.block([[(turn.T * scale) @ turn, np.zeros((3, 1))], [np.zeros((1, 3)), 1]]))
        normals = np.empty((len(mesh.loops), 3), dtype=np.float32)
        mesh.corner_normals.foreach_get("vector", normals.ravel())
        index = np.zeros(len(counts), dtype=np.int32)
        mesh.polygons.foreach_get("material_index", index)
        layer = next((uv for uv in mesh.uv_layers if uv.active_render), None)
        uv = np.empty((len(mesh.loops) if layer else 0, 2), dtype=np.float32)
        if layer:
            layer.uv.foreach_get("vector", uv.ravel())
        return digest(np.round(points, 4) + 0., counts, np.round(normals, 3) + 0., index, np.round(uv, 4) + 0.,
                      [self.keys.material(slot.material)[0] for slot in obj.material_slots], obj.visible_shadow,
                      np.linalg.det(world) < 0, more)

    @staticmethod
    def place(obj):
        """Tells apart things of the same form."""
        return np.round(np.array(obj.matrix_world), 4) + 0.

    def loose(self, name, points, counts, normals, planes, *more):
        """For a bake of your own that lights the corners of faces: see Loose."""
        return Loose(self, name, points, counts, normals, planes, more)

    def close(self):
        if self.store and self.store.folder.is_dir():
            self.store.tidy()


class Same:
    """No change."""
    everything, nothing = False, True

    def at(self, points, normals):
        return np.zeros(len(points), dtype=bool)

    def faces_at(self, points, counts, normals):
        return np.zeros(len(counts), dtype=bool)

    def around(self, point, box=None):
        return False


def names(points, counts, normals=None, more=0):
    """A hash of each face by its corners, in order. `more` has one number per face."""
    starts = np.concatenate([[0], np.cumsum(counts)[:-1]]).astype(np.int64)
    within = (np.arange(len(points)) - np.repeat(starts, counts)).astype(np.uint64)
    with np.errstate(over="ignore"):
        corner = grid(points) ^ mix(within)
        if normals is not None:
            corner = corner ^ mix(grid(np.round(normals, 2)))
        return mix(np.add.reduceat(mix(corner), starts) ^ mix(more) ^ counts.astype(np.uint64))


def match(want, have):
    """Where each of some keys is in others, or -1."""
    if not len(have):
        return np.full(len(want), -1)
    order = np.argsort(have, kind="stable")
    where = order[np.minimum(np.searchsorted(have, want, sorter=order), len(have) - 1)]
    return np.where(have[where] == want, where, -1)


def same_corners(have, where, counts, old_counts):
    """The corners of the faces in `have`, and those of the stored faces that `where` names."""
    starts, had = (np.concatenate([[0], np.cumsum(n)[:-1]]).astype(np.int64) for n in (counts, old_counts))
    corner = np.arange(counts.sum()) - np.repeat(starts, counts)
    keep = np.repeat(have, counts)
    return np.flatnonzero(keep), (np.repeat(had[where], counts) + corner)[keep]


class Loose:
    """The light at the corners of loose faces. `todo` tells which faces need new light, `light` has that of the
    others. Put the missing values into `light` and call save()."""

    def __init__(self, session, name, points, counts, normals, planes, more):
        self.session, self.name = session, name
        self.keys = names(points, counts, normals, number(digest(more)))
        self.counts = counts
        self.light = np.zeros((len(points), 3), dtype=np.float32)
        self.todo = np.ones(len(counts), dtype=bool)
        found, change = session.load("corners", name)
        if not found or change.everything:
            return
        where = match(self.keys, found["keys"])
        have = where >= 0
        if not change.nothing:
            have &= ~change.faces_at(points, counts, planes)
        keep, source = same_corners(have, where, counts, found["counts"])
        self.light[keep] = found["light"][source]
        self.todo = ~have

    def save(self):
        self.session.save("corners", self.name, keys=self.keys, counts=self.counts,
                          light=np.minimum(self.light, 65000).astype(np.float16))


_held = None


def held():
    return _held is not None


@contextmanager
def hold(context, geometry):
    """Compares the scene only once for several bakes in a script. Nothing in it may change until the end."""
    global _held
    if _held:
        yield _held
        return
    _held = Session(context, geometry)
    try:
        yield _held
    finally:
        _held.close()
        _held = None


@contextmanager
def session(context, geometry):
    if _held:
        yield _held
        return
    one = Session(context, geometry)
    try:
        yield one
    finally:
        one.close()


def size(settings):
    """Megabytes in the folder, for the panel."""
    place = folder(settings)
    if not place or not place.is_dir():
        return 0
    return sum(p.stat().st_size for p in place.glob("*.npz")) / 1e6
