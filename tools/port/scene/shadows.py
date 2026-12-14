"""Static, two-sided shadow rays for the optional vertex light bake (centimetres)."""
from functools import lru_cache


def sub(a, b):
    return a[0] - b[0], a[1] - b[1], a[2] - b[2]


def dot(a, b):
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]


def cross(a, b):
    return a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0]


def tree(tris):
    bounds = [(min(axis), max(axis)) for axis in zip(*(p for tri in tris for p in tri))]
    if len(tris) <= 8:
        return bounds, None, [(a, sub(b, a), sub(c, a)) for a, b, c in tris]
    axis = max(range(3), key=lambda i: bounds[i][1] - bounds[i][0])
    tris.sort(key=lambda t: sum(p[axis] for p in t))
    mid = len(tris) // 2
    return bounds, (tree(tris[:mid]), tree(tris[mid:])), None


def hit(node, origin, ray, inv, distance):
    bounds, children, faces = node
    low, high = 0.1, distance - 0.1
    for i, (a, b) in enumerate(bounds):
        if inv[i] is None:
            if origin[i] < a or origin[i] > b:
                return False
            continue
        near, far = (a - origin[i]) * inv[i], (b - origin[i]) * inv[i]
        if near > far:
            near, far = far, near
        low, high = max(low, near), min(high, far)
        if low > high:
            return False
    if children:
        return any(hit(child, origin, ray, inv, distance) for child in children)
    for a, ab, ac in faces:
        p = cross(ray, ac)
        det = dot(ab, p)
        if abs(det) < 1e-8:
            continue
        t = sub(origin, a)
        u = dot(t, p) / det
        if not 0 <= u <= 1:
            continue
        q = cross(t, ab)
        v = dot(ray, q) / det
        if v >= 0 and u + v <= 1 and 0.1 < dot(ac, q) / det < distance - 0.1:
            return True
    return False


def bake(level):
    faces = [tuple(v[0] for v in verts) for mesh in level.meshes if mesh["extras"].get("casts_shadow", True)
             for mat, verts in mesh["triangles"] if mat is None or level.materials[mat].get("alphaMode") != "BLEND"]
    root = tree(faces) if faces else None

    @lru_cache(maxsize=131072)
    def occluded(p, ray, distance):
        inv = tuple(1 / d if abs(d) > 1e-10 else None for d in ray)
        return bool(root and hit(root, p, ray, inv, distance))

    return occluded
