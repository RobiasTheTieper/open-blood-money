"""level.py check: looks for faults in an exported level before anybody plays it.

  places   parts of the walkable floor that 47 cannot get to, because he is wider than the people who walk there, and
           doors whose open leaves shut the way
  faces    surfaces that are the wrong way round, which bake black and show as holes
  limits   how much of the engine's room the level uses, from a short load in the game

The first two read the world's GLB. They run in Blender's Python when it is installed, which has numpy and casts rays,
and otherwise in this one. docs/modding/levels/testing.md explains the findings.
"""
import argparse
import concurrent.futures
import importlib.util
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
CELL = .05  # metres
# The ellipsoid the game moves 47 with, and what he steps over.
RADIUS, HALF, STEP = .40, 1.0, .32
PERSON = .22  # as wide as the people the walkable floor is made for
TOP = 1.85
TILE = 8.0
NEAR_LIMIT = .9
WORTH = .05  # square metres of faces to mention


def numpy_here():
    return importlib.util.find_spec("numpy") is not None


# ------------------------------------------------------------------- the world file

class World:
    """The nodes of a GLB with their triangles in metres, Y up."""

    def __init__(self, path):
        import numpy as np
        self.np = np
        data = np.memmap(path, np.uint8, "r")
        if bytes(data[:4]) != b"glTF":
            raise ValueError(f"{path} is not a GLB")
        size = struct.unpack("<I", bytes(data[12:16]))[0]
        self.doc = json.loads(bytes(data[20:20 + size]))
        self.bin = data[28 + size:]
        self.nodes = []
        roots = self.doc["scenes"][self.doc.get("scene", 0)]["nodes"] if self.doc.get("scenes") else range(len(self.doc["nodes"]))
        stack = [(i, np.eye(4)) for i in roots]
        while stack:
            index, above = stack.pop()
            node = self.doc["nodes"][index]
            world = above @ self.matrix(node)
            self.nodes.append(dict(node, world=world, name=node.get("name", ""), extras=node.get("extras") or {}))
            stack += [(i, world) for i in node.get("children", ())]
        self.meshes = {}

    def matrix(self, node):
        np = self.np
        if "matrix" in node:
            return np.array(node["matrix"], float).reshape(4, 4).T
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        turn = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                         [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                         [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        out = np.eye(4)
        out[:3, :3] = turn * node.get("scale", (1, 1, 1))
        out[:3, 3] = node.get("translation", (0, 0, 0))
        return out

    def array(self, index):
        np = self.np
        a = self.doc["accessors"][index]
        kind = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}[a["componentType"]]
        wide = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        if "bufferView" not in a:
            return np.zeros((a["count"], wide), kind)
        view = self.doc["bufferViews"][a["bufferView"]]
        size = np.dtype(kind).itemsize * wide
        stride = view.get("byteStride", size)
        begin = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        raw = self.bin[begin:begin + stride * (a["count"] - 1) + size]
        if stride != size:
            raw = np.lib.stride_tricks.as_strided(raw, (a["count"], size), (stride, 1))
        return np.frombuffer(raw.tobytes(), kind).reshape(-1, wide)

    def mesh(self, index):
        """Points, triangles and the material of each triangle, in the mesh's own space."""
        np = self.np
        if index not in self.meshes:
            points, triangles, materials, base = [], [], [], 0
            for part in self.doc["meshes"][index]["primitives"]:
                if part.get("mode", 4) != 4:
                    continue
                p = self.array(part["attributes"]["POSITION"]).astype(np.float32)
                t = (self.array(part["indices"]).reshape(-1) if "indices" in part else np.arange(len(p))).astype(np.int64)
                t = t[:len(t) // 3 * 3].reshape(-1, 3)
                points.append(p)
                triangles.append(t + base)
                materials.append(np.full(len(t), part.get("material", -1)))
                base += len(p)
            self.meshes[index] = (np.concatenate(points), np.concatenate(triangles), np.concatenate(materials)) if points \
                else (np.zeros((0, 3), np.float32), np.zeros((0, 3), np.int64), np.zeros(0, int))
        return self.meshes[index]

    def corners(self, node):
        """The node's triangles as an array of corners in the world."""
        points, triangles, _ = self.mesh(node["mesh"])
        world = node["world"]
        placed = points @ world[:3, :3].T + world[:3, 3]
        return placed[triangles if self.np.linalg.det(world[:3, :3]) > 0 else triangles[:, ::-1]]


def author(point):
    """A place as Blender shows it, where levels are made: Z up."""
    return f"{point[0]:.1f}, {-point[2]:.1f}, {point[1]:.1f}"


# ------------------------------------------------------------------- places

def split(np, corners, longest):
    """Halves triangles until no edge is longer than this."""
    done = []
    corners = corners.astype(np.float32)
    while len(corners):
        edges = np.stack([((corners[:, i] - corners[:, (i + 1) % 3]) ** 2).sum(1) for i in range(3)], 1)
        far = edges.argmax(1)
        long_ = edges.max(1) > longest * longest
        done.append(corners[~long_])
        corners, far = corners[long_], far[long_]
        rows = np.arange(len(corners))
        a, b, c = corners[rows, far], corners[rows, (far + 1) % 3], corners[rows, (far + 2) % 3]
        m = (a + b) * .5
        corners = np.concatenate([np.stack([a, m, c], 1), np.stack([m, b, c], 1)])
    return np.concatenate(done) if done else corners


def rasterise(np, corners, origin, shape):
    """The cells under triangles, as column numbers and heights."""
    columns, heights = [], []
    flat = corners[:, :, (0, 2)]
    low = np.floor((flat.min(1) - origin) / CELL).astype(int)
    high = np.ceil((flat.max(1) - origin) / CELL).astype(int)
    for tri, lo, hi in zip(corners.astype(np.float64), np.maximum(low, 0), np.minimum(high, np.array(shape) - 1)):
        if (hi < lo).any():
            continue
        x = (np.arange(lo[0], hi[0] + 1) + .5) * CELL + origin[0]
        z = (np.arange(lo[1], hi[1] + 1) + .5) * CELL + origin[1]
        a, b, c = tri
        det = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2])
        if abs(det) < 1e-9:
            continue
        x, z = x[:, None] - c[0], z[None, :] - c[2]
        u = ((b[2] - c[2]) * x + (c[0] - b[0]) * z) / det
        v = ((c[2] - a[2]) * x + (a[0] - c[0]) * z) / det
        inside = (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6)
        i, k = np.nonzero(inside)
        columns.append((i + lo[0]) * shape[1] + k + lo[1])
        heights.append((u * a[1] + v * b[1] + (1 - u - v) * c[1])[i, k])
    if not columns:
        return np.zeros(0, int), np.zeros(0)
    return np.concatenate(columns), np.concatenate(heights)


def widen(np, grid, radius):
    """Everything within `radius` cells of a marked one."""
    n = int(radius)
    out = np.zeros_like(grid)
    if not grid.any():
        return out
    total = np.zeros((grid.shape[0] + 2 * n + 1, grid.shape[1]), np.int32)
    total[n + 1:n + 1 + grid.shape[0]] = np.cumsum(grid, 0)
    total[n + 1 + grid.shape[0]:] = total[n + grid.shape[0]]
    for j in range(-n, n + 1):
        w = int((radius * radius - j * j) ** .5)
        middle = np.arange(grid.shape[0]) + n
        run = total[middle + w + 1] - total[middle - w] > 0
        if j >= 0:
            out[:, j:] |= run[:, :grid.shape[1] - j]
        else:
            out[:, :j] |= run[:, -j:]
    return out


class Places:
    """The floor of a level in cells of 5 cm, on all storeys, and where 47 fits."""

    def __init__(self, world):
        self.np = np = world.np
        self.world = world
        nav, solid, self.rooms, self.doors, self.lifts, doors, leaves, start = [], [], [], [], [], {}, {}, None
        for node in world.nodes:
            if node["name"].startswith("object_Door_") and "door" in node["extras"]:
                doors[node["name"][12:].lower()] = node
        for node in world.nodes:
            name, extras = node["name"], node["extras"]
            if name == "start":
                start = node["world"][:3, 3]
            if "mesh" not in node:
                continue
            if name.startswith("portal_"):
                continue
            if name.startswith("room_"):
                c = world.corners(node)
                if len(c) and not extras.get("zone"):
                    self.rooms.append((extras.get("room") or name[5:], c.min((0, 1)), c.max((0, 1))))
                continue
            if name.startswith("nav_"):
                nav.append(world.corners(node))
                continue
            mover = str(extras.get("obm_mover") or "").lower()
            if mover:
                if extras.get("obm_travel"):
                    c = world.corners(node)
                    self.lifts.append((c.min((0, 1)), c.max((0, 1)), float(extras["obm_travel"])))
                elif mover in doors:
                    c = world.corners(node)
                    leaves.setdefault(mover, [node, []])[1].append(c)
                continue
            if extras.get("collide", True) and not name.startswith("nocol_"):
                solid.append(world.corners(node))
        if start is None:
            raise ValueError("the world has no start")
        self.start = start
        for mover, (node, parts) in leaves.items():
            c = np.concatenate(parts)
            shown = re.sub(r"_\d+$", "", re.sub(r"^(geo|nocol|col)_", "", node["name"]))
            self.doors.append((shown, c.min((0, 1)), c.max((0, 1)), doors[mover]["extras"]["door"]))
        self.nav = np.concatenate(nav) if nav else np.zeros((0, 3, 3))
        solid = np.concatenate(solid) if solid else np.zeros((0, 3, 3))
        self.pieces = split(np, solid, 2.0)
        self.build()

    def build(self):
        np = self.np
        every = [a.reshape(-1, 3) for a in (self.nav, self.pieces) if len(a)]
        low = np.min([a.min(0) for a in every], 0)
        high = np.max([a.max(0) for a in every], 0)
        if len(self.nav):
            # A backdrop far away does not matter to anybody's way.
            low = np.maximum(low, self.nav.min((0, 1)) - 5)
            high = np.minimum(high, self.nav.max((0, 1)) + 5)
        self.origin = np.array([low[0], low[2]]) - .5
        self.shape = tuple(int(v) for v in np.ceil((np.array([high[0], high[2]]) + .5 - self.origin) / CELL))
        c1, y1 = rasterise(np, self.nav, self.origin, self.shape)
        cross = np.cross(self.pieces[:, 1] - self.pieces[:, 0], self.pieces[:, 2] - self.pieces[:, 0])
        size = np.linalg.norm(cross, axis=1)
        up = (cross[:, 1] > .7 * size) & (size > .01)
        c2, y2 = rasterise(np, self.pieces[up], self.origin, self.shape)
        column = np.r_[c1, c2]
        height = np.r_[y1, y2]
        walked = np.r_[np.ones(len(c1), bool), np.zeros(len(c2), bool)]
        column, height, walked = self.layers_of(column, height, walked)
        # He walks over a gap in the floor that is narrower than he is, such as the one under a door.
        for _ in range(2):
            c, y = self.bridges(column, height)
            if not len(c):
                break
            column, height, walked = self.layers_of(np.r_[column, c], np.r_[height, y], np.r_[walked, np.zeros(len(c), bool)])
        self.column, self.y, self.walked = column, height, walked
        self.first = np.searchsorted(self.column, np.arange(self.shape[0] * self.shape[1]))
        self.layers = np.bincount(self.column, minlength=self.shape[0] * self.shape[1])
        self.x = (self.column // self.shape[1] + .5) * CELL + self.origin[0]
        self.z = (self.column % self.shape[1] + .5) * CELL + self.origin[1]
        self.next = self.neighbours()
        self.fits = self.room_for((RADIUS, PERSON))

    def layers_of(self, column, height, walked):
        """Sorted cells, one for each floor of a column."""
        np = self.np
        order = np.lexsort((height, column))
        column, height, walked = column[order], height[order], walked[order]
        # Floors less than 30 cm apart are one. What people walk on tells its height.
        new = np.r_[True, (column[1:] != column[:-1]) | (height[1:] - height[:-1] > .3)] if len(column) else np.zeros(0, bool)
        cell = np.cumsum(new) - 1
        count = int(new.sum())
        on_foot = np.bincount(cell, walked, count) > 0
        top = np.full(count, -1e9)
        np.maximum.at(top, cell, np.where(walked | ~on_foot[cell], height, -1e9))
        return column[new], top, on_foot

    def bridges(self, column, height):
        """Cells to close the gaps of up to 45 cm between two floors of much the same height."""
        np = self.np
        columns, heights = [], []
        # Floors of one storey follow each other in the order; those above and below are elsewhere.
        # Two ways to tell storeys apart, or one that lies on a boundary would fall into two.
        for step, shift in ((self.shape[1], 0), (self.shape[1], .5), (1, 0), (1, .5)):
            across, down = column // self.shape[1], column % self.shape[1]
            along, line = (across, down) if step > 1 else (down, across)
            storey = np.floor(height / 1.2 + shift).astype(int)
            order = np.lexsort((along, storey, line))
            one, two = order[:-1], order[1:]
            gap = along[two] - along[one]
            found = np.flatnonzero((line[one] == line[two]) & (storey[one] == storey[two]) & (gap > 1) & (gap <= 9)
                                   & (np.abs(height[two] - height[one]) < .35))
            for i in range(1, 9):
                part = found[gap[found] > i]
                columns.append(column[one[part]] + i * step)
                heights.append(height[one[part]] + (height[two[part]] - height[one[part]]) * i / gap[part])
        return np.concatenate(columns), np.concatenate(heights)

    def neighbours(self):
        """The cell one step away in four directions, or -1."""
        np = self.np
        x, z = self.column // self.shape[1], self.column % self.shape[1]
        out = []
        for dx, dz in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            inside = (x + dx >= 0) & (x + dx < self.shape[0]) & (z + dz >= 0) & (z + dz < self.shape[1])
            beside = np.where(inside, self.column + dx * self.shape[1] + dz, 0)
            count = np.where(inside, self.layers[beside], 0)
            best, gap = np.full(len(x), -1), np.full(len(x), .35)
            for layer in range(int(self.layers.max(initial=0))):
                have = layer < count
                cell = np.where(have, self.first[beside] + layer, 0)
                far = np.where(have, np.abs(self.y[cell] - self.y), 9)
                closer = far < gap
                best[closer], gap[closer] = cell[closer], far[closer]
            out.append(best)
        return np.stack(out)

    def room_for(self, radii):
        """For every radius, the cells where somebody so wide can stand upright."""
        np = self.np
        out = [np.zeros(len(self.y), bool) for _ in radii]
        x, z = self.column // self.shape[1], self.column % self.shape[1]
        n = int(TILE / CELL)
        margin = int(RADIUS / CELL) + 2
        low, high = self.pieces.min(1), self.pieces.max(1)
        tile = (x // n) * 10000 + z // n
        order = np.lexsort((self.y, tile))
        begins = np.flatnonzero(np.r_[True, tile[order][1:] != tile[order][:-1]]) if len(order) else np.zeros(0, int)
        bands = np.arange(STEP, TOP, .1)
        for begin, end in zip(begins, np.r_[begins[1:], len(order)]):
            cells = order[begin:end]
            corner = np.array([x[cells[0]] // n * n - margin, z[cells[0]] // n * n - margin])
            a = corner * CELL + self.origin
            b = a + (n + 2 * margin) * CELL
            wide = (n + 2 * margin,) * 2
            bottom, top = self.y[cells].min(), self.y[cells].max()
            near = (high[:, 0] > a[0]) & (low[:, 0] < b[0]) & (high[:, 2] > a[1]) & (low[:, 2] < b[1])
            near = np.flatnonzero(near & (high[:, 1] > bottom + STEP) & (low[:, 1] < top + TOP + .1))
            level = np.round(self.y[cells] * 10).astype(int)
            grounds = np.unique(level)
            # Floors and ceilings are above or below everybody.
            near = near[((high[near, 1] > grounds[:, None] * .1 + STEP - .1) & (low[near, 1] < grounds[:, None] * .1 + TOP + .2)).any(0)]
            if not len(near):
                for o in out:
                    o[cells] = True
                continue
            points = split(np, self.pieces[near], .08).mean(1)
            i = np.floor((points[:, (0, 2)] - a) / CELL).astype(int)
            keep = ((i >= 0) & (i < wide)).all(1)
            i, points = i[keep], points[keep]
            # The steps of a stair are not in the way of whoever walks up. The walkable floor lies over them.
            steps = cells[self.walked[cells]]
            for layer_y in self.storeys(steps, corner, wide):
                points_y = layer_y[i[:, 0], i[:, 1]]
                keep = ~((points[:, 1] <= points_y + .17) & (points[:, 1] > points_y - .6))
                i, points = i[keep], points[keep]
            flat = i[:, 0] * wide[1] + i[:, 1]
            by_height = np.argsort(points[:, 1], kind="stable")
            flat, heights = flat[by_height], points[by_height, 1].astype(np.float64)
            for value in grounds:
                mine = cells[level == value]
                ground = float(self.y[mine].mean())
                # Only the part of the tile that has floor at this height.
                at = np.stack([x[mine], z[mine]], 1) - corner
                lo, hi = at.min(0) - margin, at.max(0) + margin + 1
                window = tuple(slice(max(int(p), 0), int(q)) for p, q in zip(lo, hi))
                blocked = [np.zeros(wide, bool)[window] for _ in radii]
                grids = {}
                for h in bands:
                    p, q = np.searchsorted(heights, (ground + h, ground + h + .1))
                    if p == q:
                        continue
                    middle = min(max(h + .05, 0), 2 * HALF)
                    share = (1 - ((middle - HALF) / HALF) ** 2) ** .5
                    grid = np.zeros(wide[0] * wide[1], bool)
                    grid[flat[p:q]] = True
                    grids.setdefault(round(share, 1), []).append(grid.reshape(wide)[window])
                for share, some in grids.items():
                    grid = np.logical_or.reduce(some)
                    for k, radius in enumerate(radii):
                        blocked[k] |= widen(np, grid, radius * share / CELL - .5)
                for k in range(len(radii)):
                    out[k][mine] = ~blocked[k][at[:, 0] - window[0].start, at[:, 1] - window[1].start]
        return out

    def storeys(self, cells, corner, wide):
        """The heights of the walkable floor around a tile as grids, one for each storey, a little wider than it is."""
        np = self.np
        if not len(cells):
            return
        x, z = self.column[cells] // self.shape[1] - corner[0], self.column[cells] % self.shape[1] - corner[1]
        place = np.zeros(len(cells), int)
        order = np.lexsort((self.y[cells], self.column[cells]))
        column = self.column[cells][order]
        run = np.flatnonzero(np.r_[True, column[1:] != column[:-1]])
        place[order] = np.arange(len(cells)) - np.repeat(run, np.diff(np.r_[run, len(cells)]))
        for layer in range(place.max() + 1):
            here = place == layer
            grid = np.full(wide, -1e9)
            grid[x[here], z[here]] = self.y[cells][here]
            for axis in (0, 1):
                for shift in (1, 2, -1, -2):
                    grid = np.maximum(grid, np.roll(grid, shift, axis))
            yield grid

    def near(self, point, far=1.5, only=None):
        """The cells around a point, the nearest first."""
        np = self.np
        apart = (self.x - point[0]) ** 2 + (self.z - point[2]) ** 2 + 4 * (self.y - point[1]) ** 2
        found = np.flatnonzero((apart < far * far) & (True if only is None else only))
        return found[np.argsort(apart[found])]

    def flood(self, seeds, free, back=None, steps=1 << 30):
        """Every cell that connects to the seeds through free ones. `back` takes the cell each was reached from."""
        np = self.np
        reached = np.zeros(len(self.y), bool)
        reached[seeds] = True
        front = np.asarray(seeds)
        while len(front) and steps:
            steps -= 1
            to = self.next[:, front]
            origin = np.broadcast_to(front, to.shape)
            good = to >= 0
            to, origin = to[good], origin[good]
            good = free[to] & ~reached[to]
            to, origin = to[good], origin[good]
            to, one = np.unique(to, return_index=True)
            if back is not None:
                back[to] = origin[one]
            reached[to] = True
            front = to
        return reached

    def walk(self, free, back=None):
        """Where somebody gets to from the start, on foot and with the lifts."""
        np = self.np
        seeds = self.near(self.start, 1.5, free)[:1]
        if not len(seeds):
            return np.zeros(len(self.y), bool)
        reached = self.flood(seeds, free, back)
        x, z = self.x, self.z
        waiting = list(self.lifts)
        moved = True
        while waiting and moved:
            moved = False
            for lift in list(waiting):
                low, high, travel = lift
                stops = (x > low[0] - 1.2) & (x < high[0] + 1.2) & (z > low[2] - 1.2) & (z < high[2] + 1.2) & \
                    (self.y > low[1] - .5) & (self.y < low[1] + travel + .6)
                if reached[stops].any():
                    waiting.remove(lift)
                    fresh = np.flatnonzero(stops & free & ~reached)
                    if len(fresh):
                        reached |= self.flood(fresh, free & ~reached, back)
                        moved = True
        return reached

    def room_at(self, point):
        best, least = "", 1e18
        for name, low, high in self.rooms:
            size = float((high - low).prod())
            if size < least and (point > low - .05).all() and (point < high + .05).all():
                best, least = name, size
        return best or "outside every room"

    def middle(self, cell):
        return self.np.array([self.x[cell], self.y[cell], self.z[cell]], float)

    def findings(self, groups):
        """What a player cannot get to, as (kind, text)."""
        np = self.np
        wide, slim = self.fits
        if not self.walked.any():
            return [("places", "the level has no walkable floor (nav_ meshes), so nobody can walk in it")]
        reached = self.walk(wide)
        if not reached.any():
            return [("places", f"47 does not fit at the start, {author(self.start)}")]
        back = np.full(len(self.y), -1)
        people = self.walk(slim, back)
        # A person's floor ends closer to the walls than 47's.
        close = self.flood(np.flatnonzero(reached), np.ones(len(self.y), bool), steps=11)
        missed = self.walked & ~close
        found = []
        cells = np.flatnonzero(missed)
        number = np.full(len(self.y), -1)
        number[cells] = np.arange(len(cells))
        a, b = [], []
        for way in (0, 2):
            to = self.next[way, cells]
            good = (to >= 0) & (number[to] >= 0)
            a.append(np.flatnonzero(good))
            b.append(number[to[good]])
        label = groups(len(cells), np.concatenate(a), np.concatenate(b))
        for group, count in zip(*np.unique(label, return_counts=True)):
            area = count * CELL * CELL
            if area < .8:
                continue
            mine = cells[label == group]
            spread = np.stack([self.x[mine], self.z[mine]], 1)
            heart = mine[np.argmin(((spread - np.median(spread, 0)) ** 2).sum(1))]
            at = self.middle(heart)
            text = f"{self.room_at(at + (0, .9, 0))}: 47 does not get to {area:.1f} m2 around {author(at)}"
            through = mine[people[mine] & (back[mine] >= 0)]
            if len(through):
                cell, narrow = int(through[0]), []
                while cell >= 0 and not reached[cell]:
                    if not wide[cell]:
                        narrow.append(cell)
                    cell = int(back[cell])
                if narrow:
                    text += f"; it is too narrow for him at {author(self.middle(narrow[-1]))}"
            else:
                text += "; no way leads there"
            found.append((-area, text))
        return [("places", text) for _, text in sorted(found)] + [("doors", text) for text in self.door_findings()]

    def door_findings(self):
        """Doors he does not fit through, that lead nowhere, or whose open leaves are in his way."""
        np = self.np
        wide = self.fits[0]
        for name, low, high, door in sorted(self.doors, key=lambda d: d[0]):
            at = (low + high) / 2
            if not door.get("hinge") or any((at > a - (1.2, 1, 1.2)).all() and (at < b + (1.2, 1 + t, 1.2)).all() for a, b, t in self.lifts):
                continue  # one that slides, or the gate of a lift
            angle = np.radians(float(door.get("angle", 0)))
            along = np.array([-np.sin(angle), -np.cos(angle)])  # the engine mirrors Z
            middle = (low + high) / 2
            at, half = middle[[0, 2]], float(door["width"]) / 200
            # The floor at the door's own height: the top of a crate behind it is no way out.
            local = np.flatnonzero((np.abs(self.x - at[0]) < 3.5) & (np.abs(self.z - at[1]) < 3.5) & (np.abs(self.y - low[1]) < STEP) & wide)
            x, z = self.x[local] - at[0], self.z[local] - at[1]
            u = along[0] * x + along[1] * z

            def behind(across, open_):
                """The floor he reaches on the side that `across` points to, from the other side."""
                v = across[0] * x + across[1] * z
                free = np.zeros(len(self.y), bool)
                free[local[open_]] = True
                seeds = local[open_ & (np.abs(u) < max(half - .3, .1)) & (np.abs(v + .5) < .3)]
                return float((self.flood(seeds, free)[local] & (v > .5)).sum()) * CELL * CELL if len(seeds) else 0.

            everywhere = np.ones(len(u), bool)
            ways = {side: behind(np.array([-along[1], along[0]]) * side, everywhere) for side in (1, -1)}
            if min(ways.values()) < .3:
                yield (f"{name} at {author((at[0], low[1], at[1]))}: 47 does not get through ({half * 200:.0f} cm wide). "
                       "It is too narrow, or something stands right behind it")
                continue
            # A door that swings to one side alone names its own +Y side as 1. Here that is -1, because glTF mirrors it.
            for side in (-door["side"],) if door.get("side") else (1, -1):
                across = np.array([-along[1], along[0]]) * side
                v = across[0] * x + across[1] * z
                ends = [(-1, half), (1, half)] if door["hinge"] == "DOUBLE" else [(1 if door["hinge"] == "RIGHT" else -1, half * 2)]
                leaf = np.zeros(len(u), bool)
                for end, length in ends:
                    leaf |= (u - end * half) ** 2 + (v - np.clip(v, 0, length)) ** 2 < RADIUS ** 2
                left = behind(across, ~leaf)
                if left < ways[side] * .5:
                    yield (f"{name} at {author((at[0], low[1], at[1]))}: opened towards {across[0]:+.0f}, {-across[1]:+.0f}, "
                           f"its leaves leave him {left:.1f} of {ways[side]:.1f} m2 behind it")


# ------------------------------------------------------------------- faces

def shared_mesh_check():
    path = HERE / "blender_addon/openblood_blender/meshcheck.py"
    spec = importlib.util.spec_from_file_location("openblood_meshcheck", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def face_findings(world, meshcheck):
    """Surfaces that look the wrong way, in the level's shown meshes."""
    np = world.np
    names = [m.get("name", f"material {i}") for i, m in enumerate(world.doc.get("materials", ()))]
    pieces, seen = [], set()
    for node in world.nodes:
        name = node["name"]
        if "mesh" not in node or name.startswith(("col_", "nav_", "room_", "portal_", "Sandbox_")):
            continue
        points, triangles, material = world.mesh(node["mesh"])
        m = node["world"]
        placed = points @ m[:3, :3].T + m[:3, 3]
        if np.linalg.det(m[:3, :3]) < 0:
            triangles = triangles[:, ::-1]
        piece = meshcheck.Piece(re.sub(r"^(nocol_)?(geo_)?", "", name), placed, triangles, [*names, "no material"],
                                np.where(material < 0, len(names), material))
        piece.again = node["mesh"] in seen
        seen.add(node["mesh"])
        pieces.append(piece)
    # Eyes above the places where people walk.
    eyes = []
    for node in world.nodes:
        if "mesh" in node and node["name"].startswith("nav_"):
            points, triangles, _ = world.mesh(node["mesh"])
            points = points @ node["world"][:3, :3].T + node["world"][:3, 3]
            eyes.append(points[triangles].mean(axis=1) + (0, 1.6, 0))
    eyes = np.concatenate(eyes).astype(float) if eyes else None
    return meshcheck.check(pieces, meshcheck.ray_caster(pieces), eyes=eyes), len(pieces)


# ------------------------------------------------------------------- the command

def static(world_path, parts):
    """The findings of the file alone, as a list of [part, text]."""
    world = World(world_path)
    meshcheck = shared_mesh_check()
    out = []
    if "places" in parts:
        out += Places(world).findings(meshcheck.groups)
    if "faces" in parts:
        faults, _ = face_findings(world, meshcheck)
        for f in faults:
            if f.area < WORTH:
                break
            out.append(("faces", f"{f.name}, {f.material}: {f.area:.2f} m2 ({f.faces} faces) {meshcheck.WHY[f.kind]}, at {author(f.at)}"))
    return [list(f) for f in out]


def run_static(level, world_path, parts, blender):
    """Checks parts of the file in a process of its own."""
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "findings.json"
        tail = [str(world_path), ",".join(parts), str(out)]
        if blender:
            command = [blender, "--background", "--factory-startup", "--python-exit-code", "1", "--python", str(Path(__file__).resolve()), "--", *tail]
        else:
            command = [sys.executable, str(Path(__file__).resolve()), *tail]
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
        if done.returncode or not out.is_file():
            last = [line for line in done.stdout.splitlines() if line.strip()][-1:]
            raise RuntimeError(f"cannot check the {' and '.join(parts)} of {Path(world_path).name}: {''.join(last)}")
        return json.loads(out.read_text(encoding="utf-8"))


def limits(lines):
    """The engine's limits from the loader's log lines: name, used, most."""
    found = {}
    for line in lines:
        text = line.partition("world: limits ")[2]
        for part in text.split("; ") if text else ():
            match = re.fullmatch(r"(.+?) (\d+) of (\d+)", part.strip())
            if match:
                found[match[1]] = (int(match[2]), int(match[3]))
    return sorted(((name, used, most) for name, (used, most) in found.items()), key=lambda f: -f[1] / max(f[2], 1))


def load(level, args, mod, stage, exe, out):
    """Loads the level once and returns the limits and what the game says is wrong."""
    wrong = []
    settings = [["display.vsync", "false"], ["display.frame_rate", "240"]]
    game = level.Game(exe, mod, stage, out, settings=settings, config=level.game_config(args), args=args.args)
    try:
        with game:
            game.wait_for_level()
            closed = game.lua("local t = {} for _, r in ipairs(obm.world.rooms()) do if not r.outside and r.openings == 0 "
                              "then t[#t + 1] = r.name end end return table.concat(t, '\\n')")
    except (RuntimeError, OSError) as exc:
        wrong.append(("game", str(exc)))
        closed = [""]
    wrong += [("game", line) for line in game.problems()]
    return limits(game.lines()), wrong, set(str(closed[0] if closed else "").splitlines())


def check(level, args, exe):
    mod = Path(args.mod).resolve()
    manifest = level.read_manifest(mod)
    level.check_alone(mod, manifest)
    stage = level.pick_level(manifest, args.level)
    world = mod / stage["world"]
    out = Path(args.out).resolve() if args.out else level.ROOT / "build/level-checks" / stage["id"]
    parts = args.parts.split(",") if args.parts else ["places", "faces", "limits"]
    unknown = set(parts) - {"places", "faces", "limits"}
    if unknown:
        raise ValueError(f"no such part: {', '.join(sorted(unknown))}; choose from places, faces, limits")
    blender = args.blender or level.find_blender()
    if not blender and not numpy_here():
        raise ValueError("the check needs Blender or numpy: set OPENBLOOD_BLENDER, or install numpy for this Python")
    ignore = [re.compile(text, re.I) for text in args.ignore]
    findings, table, broken = [], [], []
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        jobs = {part: pool.submit(run_static, level, world, [part], blender) for part in ("places", "faces") if part in parts}
        played = pool.submit(load, level, args, mod, stage, exe, out) if "limits" in parts else None
        for part, job in jobs.items():
            try:
                findings += [tuple(f) for f in job.result()]
            except RuntimeError as exc:
                broken.append(str(exc))
        if played:
            table, wrong, closed = played.result()
            findings += wrong
            findings += [("limits", f"{name}: {used} of {most}") for name, used, most in table if used >= most * NEAR_LIMIT]
            mine = {n["name"][5:] for n in json_nodes(world) if n.get("name", "").startswith("room_")}
            findings += [("rooms", f"{name}: no opening leads to another room, so nobody sees into it")
                         for name in sorted(closed & mine)]
    shown = 0
    dropped = 0
    for part, title in (("game", "The game"), ("places", "Places 47 cannot get to"), ("doors", "Doors"), ("rooms", "Rooms"),
                        ("faces", "Faces that are the wrong way round"), ("limits", "Close to a limit")):
        rows = [text for kind, text in findings if kind == part]
        kept = [text for text in rows if not any(rule.search(text) for rule in ignore)]
        dropped += len(rows) - len(kept)
        if kept:
            print(f"{title}:")
            for text in kept[:args.most]:
                print("  " + text)
            if len(kept) > args.most:
                print(f"  and {len(kept) - args.most} more")
        shown += len(kept)
    if table:
        print("Used of what the engine has:")
        for name, used, most in table[:12]:
            print(f"  {used / max(most, 1):6.1%}  {name}: {used:,} of {most:,}")
    if "faces" in parts and not blender:
        print("Without Blender, single surfaces that show their back are not found.")
    for text in broken:
        print("error:", text, file=sys.stderr)
    left_out = f", {dropped} ignored" if dropped else ""
    print(f"{shown or 'no'} finding{'' if shown == 1 else 's'}{left_out}. Places are given as Blender shows them, in metres.")
    out.mkdir(parents=True, exist_ok=True)
    (out / "check.json").write_text(json.dumps(dict(findings=findings, limits=table, errors=broken), indent=2, ensure_ascii=False) + "\n",
                                    encoding="utf-8")
    return int(bool(shown or broken))


def json_nodes(path):
    with open(path, "rb") as file:
        head = file.read(20)
        return json.loads(file.read(struct.unpack("<I", head[12:16])[0]))["nodes"]


if __name__ == "__main__":
    words = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    parser = argparse.ArgumentParser()
    parser.add_argument("world")
    parser.add_argument("parts")
    parser.add_argument("out")
    options = parser.parse_args(words)
    Path(options.out).write_text(json.dumps(static(options.world, options.parts.split(","))), encoding="utf-8")
