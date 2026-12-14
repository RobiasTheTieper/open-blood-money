"""Static prop references. Recipes contain names and transforms only."""
import math
from collections import defaultdict

from tools.port.editor import catalog, missions
from tools.port.scene import build_scene, prm, tex


def library(builder, code):
    result = {}
    for path, node in build_scene.path_index(builder.root).items():
        if node.compiled and node.compiled.prim and missions.is_architecture_path(path, code):
            result.setdefault(node.name, node)
    return result


def geometry(builder, node, dump):
    parts = catalog.mesh_parts(builder, node, dump)
    points = [p for part in parts for p in part["positions"]]
    if not points:
        raise ValueError(f"{node.name} has no visible triangles")
    bounds = [(min(axis), max(axis)) for axis in zip(*points)]
    centre = [(a + b) / 2 for a, b in bounds]
    centre[1] = bounds[1][0]
    for part in parts:
        part["positions"] = [tuple(x - c for x, c in zip(p, centre)) for p in part["positions"]]
    return parts


def _transform(item, parts, materials):
    x, y, z = item["position"]
    sx, sy, sz = item.get("scale", [1, 1, 1])
    angle = math.radians(item.get("yaw", 0))
    c, s = math.cos(angle), math.sin(angle)
    if min(sx, sy, sz) <= 0 or not all(math.isfinite(v) for v in (x, y, z, sx, sy, sz, angle)):
        raise ValueError(f"Invalid transform for {item['name']}")
    triangles = []
    for part, mat in zip(parts, materials):
        vertices = []
        for (u, h, v), uv in zip(part["positions"], part["uv"]):
            point = (100 * x + u * sx * c - v * sy * s, 100 * z + h * sz, 100 * y + u * sx * s + v * sy * c)
            vertices.append((point, None, uv, None))
        triangles.extend((mat, tuple(vertices[i] for i in tri)) for tri in part["triangles"])
    return dict(name=item["name"], extras={}, collide=item.get("solid", True), triangles=triangles)


def insert(builder, placements):
    groups = defaultdict(list)
    for item in placements:
        groups[item["mission"]].append(item)
    for code, items in groups.items():
        local = code == builder.recipe["base"]
        src = builder if local else missions.read_mission_scene(builder.iso, code)
        nodes = library(src, code)
        dump = prm.as_dump(src.prims)
        models, textures = {}, {0: 0}
        for item in items:
            name = item["name"]
            if name not in nodes:
                raise ValueError(f"Missing static prop {code}/{name} in the selected game data")
            if name not in models:
                parts = geometry(src, nodes[name], dump)
                materials = []
                for part in parts:
                    rec = part["record"]
                    tid = rec["lTextureId"]
                    if not local and tid not in textures:
                        w, h, pixels = tex.images(src.textures, [tid])[tid]
                        textures[tid] = tex.add_texture(builder.textures, pixels, w, h, f"{code}_{tid}", fmt="pc")
                    mode = rec["lDrawMode"]
                    alpha = ("BLEND" if mode & prm.PRIMDRAWMODE_ALPHA_BLEND else
                             "MASK" if mode & prm.PRIMDRAWMODE_TRANSPARENT else "OPAQUE")
                    mat = len(builder.level.materials)
                    builder.level.materials.append(dict(alphaMode=alpha, alphaCutoff=rec["lAlphaCutoff"] / 128))
                    builder.prop_textures[mat] = tid if local else textures[tid]
                    materials.append(mat)
                models[name] = parts, materials
            builder.level.meshes.append(_transform(item, *models[name]))
        builder.log.append(f"assets: {len(items)} placements from {code}, {len(models)} unique props")
