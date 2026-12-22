"""Finds faces that are the wrong way round, with numpy alone.

The game draws the faces of a level from both sides, but light falls on the front alone, in a bake as well as from
the lamps. A piece that is inside out has the light of its inside, which is mostly none. Three signs give it away:

  inside out   a closed piece whose faces all look inwards
  mixed        neighbouring faces that disagree about which side is the outside; the smaller part is named
  hidden side  a surface with the inside of something in front of it and open space behind it. This needs rays:
               Blender's, through ray_caster().

With places to look from, only what can be seen from one of them counts. A plinth's top under its column is the wrong
way round for nobody.

tools/port/level_check.py reads this file without the add-on, so it must not import bpy.
"""
from dataclasses import dataclass
import random

import numpy as np

WELD = .0002  # metres; vertices closer than this are one
WHY = {"inside out": "is inside out", "mixed": "disagrees with its neighbours about the outside",
       "hidden side": "shows its back"}
SMALL = .0004  # square metres; smaller patches cannot be seen
ROOM = .12  # metres behind a face that somebody could look at it from


@dataclass
class Piece:
    """The triangles of one object in metres, any unit axis up. `names` are its materials, `material` one per triangle."""
    name: str
    points: np.ndarray
    triangles: np.ndarray
    names: list
    material: np.ndarray


@dataclass
class Fault:
    kind: str
    name: str
    material: str
    area: float
    faces: int
    at: tuple
    triangles: list = None


def groups(count, a, b):
    """The connected group of each of `count` things, of which a[i] and b[i] belong together, as its lowest member."""
    label = np.arange(count)
    while len(a):
        x, y = label[a], label[b]
        apart = x != y
        if not apart.any():
            break
        a, b, x, y = a[apart], b[apart], x[apart], y[apart]
        np.minimum.at(label, np.maximum(x, y), np.minimum(x, y))
        while True:
            up = label[label]
            if (up == label).all():
                break
            label = up
    return label


def weld(points):
    """The number of each point, the same for points at one place."""
    grid = np.round(points / WELD).astype(np.int64)
    key = (grid[:, 0] * 73856093) ^ (grid[:, 1] * 19349663 << 20) ^ (grid[:, 2] * 83492791 << 40)
    return np.unique(key, return_inverse=True)[1].reshape(-1)


def patches(points, triangles):
    """Splits triangles into patches whose faces agree. Returns the patch of each triangle, those that are inside
    out or a smaller part of a mixed surface, by kind."""
    ids = weld(points)[triangles]
    count = len(ids)
    keep = (ids[:, 0] != ids[:, 1]) & (ids[:, 1] != ids[:, 2]) & (ids[:, 2] != ids[:, 0])
    a = ids[:, (0, 1, 2)].reshape(-1)
    b = ids[:, (1, 2, 0)].reshape(-1)
    owner = np.repeat(np.arange(count), 3)
    live = keep[owner]
    a, b, owner = a[live], b[live], owner[live]
    ahead = a < b
    key = np.minimum(a, b).astype(np.int64) * (int(ids.max(initial=0)) + 1) + np.maximum(a, b)
    order = np.argsort(key, kind="stable")
    key, ahead, owner = key[order], ahead[order], owner[order]
    first = np.flatnonzero(np.r_[True, key[1:] != key[:-1]]) if len(key) else np.zeros(0, int)
    size = np.diff(np.r_[first, len(key)])
    pairs = first[size == 2]
    one, two = owner[pairs], owner[pairs + 1]
    agree = ahead[pairs] != ahead[pairs + 1]
    patch = groups(count, one[agree], two[agree])

    corner = points[triangles].astype(np.float64)
    normal = np.cross(corner[:, 1] - corner[:, 0], corner[:, 2] - corner[:, 0]) * .5
    area = np.linalg.norm(normal, axis=1)
    areas = np.bincount(patch, area, count)

    # Closed pieces: every edge has two faces that agree.
    odd = np.zeros(count, bool)
    lonely = np.repeat(size != 2, size)
    odd[owner[lonely]] = True
    odd[one[~agree]] = odd[two[~agree]] = True
    odd |= ~keep
    is_open = np.bincount(patch, odd, count) > 0
    middle = np.stack([np.bincount(patch, corner[:, 0, i], count) for i in range(3)], 1)
    middle /= np.maximum(np.bincount(patch, minlength=count), 1)[:, None]
    volume = np.bincount(patch, ((corner[:, 0] - middle[patch]) * normal).sum(1) / 3, count)
    inverted = ~is_open & (volume < -1e-6)

    # Neighbouring patches that disagree have opposite signs; the smaller side of each group is the wrong one.
    minor = np.zeros(count, bool)
    p, q = patch[one[~agree]], patch[two[~agree]]
    links = {}
    for i, j in {(int(i), int(j)) for i, j in zip(p, q)}:
        links.setdefault(i, []).append(j)
        links.setdefault(j, []).append(i)
    sign = {}
    for start in links:
        if start in sign:
            continue
        sign[start], stack, clear = 1, [start], True
        found = [start]
        while stack:
            i = stack.pop()
            for j in links[i]:
                if j not in sign:
                    sign[j] = -sign[i]
                    stack.append(j)
                    found.append(j)
                elif sign[j] == sign[i]:
                    clear = False  # a strip with one side, or a patch that disagrees with itself
        if not clear:
            continue
        sides = {s: sum(areas[i] for i in found if sign[i] == s) for s in (1, -1)}
        wrong = 1 if sides[1] < sides[-1] else -1
        for i in found:
            minor[i] = sign[i] == wrong
    return patch, areas, area, normal, inverted, minor


def ray_caster(pieces):
    """A function that tells how far the first face is that a ray meets, and whether it is seen from behind. None
    without Blender."""
    try:
        from mathutils import Vector
        from mathutils.bvhtree import BVHTree
    except ImportError:
        return None
    points, triangles, base = [], [], 0
    for piece in pieces:
        points.append(piece.points)
        triangles.append(piece.triangles + base)
        base += len(piece.points)
    if not base:
        return None
    points, triangles = np.concatenate(points), np.concatenate(triangles)
    tree = BVHTree.FromPolygons(points.tolist(), triangles.tolist(), all_triangles=True)

    def cast(origin, direction, far=60.):
        ray = Vector(direction)
        hit, normal, _, distance = tree.ray_cast(Vector(origin), ray, far)
        return (distance, normal.dot(ray) > 0) if hit is not None else (far, False)
    return cast


def looks_in(cast, middle, normal, directions):
    """Whether a face has mostly insides in front of it and few behind."""
    score = []
    for side in (normal, -normal):
        behind, room = 0, []
        for d in directions:
            slope = d @ side
            d = d if slope > 0 else -d
            if abs(slope) < .2:
                d = d + side
                d = d / np.linalg.norm(d)
            distance, back = cast(middle + side * .0006, d)
            behind += back
            room.append(distance)
        score.append(behind)
    return score[0] >= 5 and score[1] <= 2 and sorted(room)[len(room) // 2] > ROOM


def in_view(cast, middles, normals, eyes, rng):
    """Whether the back of some faces can be seen from one of the places to look from."""
    for middle, normal in zip(middles, normals):
        way = eyes - middle
        far = np.linalg.norm(way, axis=1)
        near = np.flatnonzero((far < 40) & ((way @ normal) < -.05 * far))
        # The nearest ones, and some of the others.
        order = near[np.argsort(far[near])]
        for i in [*order[:12], *rng.sample(order[12:].tolist(), min(28, max(0, len(order) - 12)))]:
            if cast(middle - normal * .002, way[i] / far[i], float(far[i]))[0] >= far[i] - .01:
                return True
    return False


def check(pieces, cast=None, samples=5, eyes=None):
    """The faults of all pieces, the largest first. A piece may appear once per kind and material. `eyes` are places to
    look from."""
    rng = random.Random(4)
    directions = []
    while len(directions) < 7:
        d = np.array([rng.gauss(0, 1) for _ in range(3)])
        d /= np.linalg.norm(d)
        if (np.abs(d) > .15).all():
            directions.append(d)
    faults = []
    for piece in pieces:
        if not len(piece.triangles):
            continue
        patch, areas, area, normal, inverted, minor = patches(piece.points, piece.triangles)
        wrong = {}
        for kind, which in (("inside out", inverted), ("mixed", minor)):
            for i in np.flatnonzero(which & (areas > SMALL)):
                wrong[i] = kind
        if cast:
            order = np.argsort(patch, kind="stable")
            starts = np.flatnonzero(np.r_[True, patch[order][1:] != patch[order][:-1]])
            for begin, end in zip(starts, np.r_[starts[1:], len(order)]):
                members = order[begin:end]
                i = int(patch[members[0]])
                if areas[i] <= SMALL or wrong.get(i) == "inside out":
                    continue
                # The largest faces and some between them speak for the patch.
                by_size = members[np.argsort(-area[members], kind="stable")]
                chosen = by_size[np.unique(np.linspace(0, max(len(by_size) // 2, 0), samples).astype(int))]
                votes = [looks_in(cast, piece.points[piece.triangles[t]].mean(0).astype(float), normal[t] / area[t], directions)
                         for t in chosen if area[t] > 1e-9]
                if votes and sum(votes) * 2 > len(votes):
                    wrong[i] = "hidden side"
                elif wrong.get(i) == "mixed":
                    # Two surfaces that only share an edge, both seen from the right side.
                    del wrong[i]
        if not wrong:
            continue
        kinds = {}
        for t in np.flatnonzero(np.isin(patch, list(wrong))):
            m = int(piece.material[t])
            kinds.setdefault((wrong[int(patch[t])], m), []).append(t)
        for (kind, m), found in kinds.items():
            largest = found[int(np.argmax(area[found]))]
            if cast and eyes is not None and len(eyes):
                some = sorted(found, key=lambda t: -area[t])
                some = [t for t in (*some[:8], *rng.sample(some[8:], min(16, max(0, len(some) - 8)))) if area[t] > 1e-9]
                if not in_view(cast, [piece.points[piece.triangles[t]].mean(0).astype(float) for t in some],
                               [normal[t] / area[t] for t in some], eyes, rng):
                    continue
            at = tuple(round(float(v), 2) for v in piece.points[piece.triangles[largest]].mean(0))
            faults.append(Fault(kind, piece.name, piece.names[m] if m < len(piece.names) else "",
                                float(area[found].sum()), len(found), at, found))
    return sorted(faults, key=lambda f: -f.area)
