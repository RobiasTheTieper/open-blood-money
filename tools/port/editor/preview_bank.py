"""Local editor previews. Only the original mission and geometry ID go into a mod."""
from functools import lru_cache
import struct

from tools.port.editor import missions, world_catalog
from tools.port.scene import prm, tex


class PreviewBank:
    def __init__(self, install, code):
        builder = missions.read_mission_scene(install, code)
        self.prims = builder.prims
        self.dump = prm.as_dump(builder.prims)
        self.textures = builder.textures
        self.texture_handles = tex.handles_by_id(builder.textures)
        self.models = {}
        self.names = {}
        nodes = {n.compiled.geom_nr: n for _, n in builder.root.walk() if n.compiled}
        for kind, entries in world_catalog.entries(install, code).items():
            for number, name, _ in entries:
                node = nodes.get(number)
                if not node:
                    continue
                meshes = node.children if kind in ("outfit", "pickup") else [node]
                self.models[number] = tuple(
                    (n.compiled.prim, n.geom.object.get("m_lVariantId", 0))
                    for n in meshes if n.compiled and n.compiled.prim
                    and (kind != "outfit" or n.name == "Ground"))
                self.names[number] = (kind, name)

    def image(self, texture, size):
        handle = self.texture_handles.get(texture)
        if not handle:
            return None
        record = tex.record(self.textures, handle)
        pixels = self.textures.data(record["m_lOffsetTextureData"])
        if pixels.startswith(b"PCTX"):
            return tex._pc_image(pixels, max_size=size)
        return tex.images(self.textures, [texture]).get(texture)

    def _parts(self, handle, variant):
        root = prm.record(self.prims, handle)
        if not root:
            return
        if variant and root.get("lVariantArray"):
            # Variants have their own material and LOD for each linked part.
            # The renderer clamps stale wardrobe indices to the final variant.
            variant = min(variant, root["lNumVariants"] - 1)
            table = self.prims.data(root["lVariantArray"])
            count, index = struct.unpack_from("<II", table, 8 * variant)
            data = self.prims.data(index)
            for i in range(count):
                view = prm.prm_dump.read_fields(data, 32 * i, prm.prm_dump.VARIANT_FIELDS)
                yield view["lPrim"], view
        else:
            seen = set()
            while handle and handle not in seen:
                seen.add(handle)
                item = prm.record(self.prims, handle)
                if not item or item["lType"] not in (0, 1, 6):
                    break
                yield handle, item
                handle = item["lNextPrim"]

    def geometry(self, number):
        kind, _ = self.names[number]
        parts = []
        stats = prm.prm_dump.new_stats()
        for handle, variant in self.models[number]:
            items = [(h, r) for h, r in self._parts(handle, variant)
                     if h and not r["lDrawMode"] & prm.PRIMDRAWMODE_HIDDEN]
            if kind != "prop":
                items = [(h, r) for h, r in items if r["lLODControl"] & 1] or items
            for h, item in items:
                record = prm.record(self.prims, h)
                if not record or record["lType"] not in (0, 1, 6) or not record["lNrChunks"]:
                    continue
                part = prm.prm_dump.decode_subprim(self.dump, h, stats)
                if not part["triangles"]:
                    continue
                xyz = [v["p"] for v in part["vertices"]]
                if kind in ("actor", "outfit"):
                    # Rest coordinates face -Z. Editor markers face local +Y.
                    xyz = [(-x, y, -z) for x, y, z in xyz]
                parts.append((item["lTextureId"], xyz, [v["uv"] for v in part["vertices"]], part["triangles"]))
        if not parts:
            raise ValueError("No visible model for " + self.names[number][1])
        axes = list(zip(*(v for _, points, _, _ in parts for v in points)))
        pivot = [(min(a) + max(a)) / 2 for a in axes]
        pivot[1] = min(axes[1])
        if kind in ("actor", "outfit"):
            pivot[0] = pivot[2] = 0  # keep the rig origin at the feet
        for _, points, _, _ in parts:
            points[:] = [(x - pivot[0], y - pivot[1], z - pivot[2]) for x, y, z in points]
        return parts


@lru_cache(maxsize=2)
def _load(install, code, stamp, converter_stamp):
    return PreviewBank(install, code)


def bank(install, code):
    if code not in missions.MISSIONS:
        raise ValueError("Unknown game library " + code)
    return _load(install, code, world_catalog.archive(install, code).stat().st_mtime_ns,
                 install.converter.stat().st_mtime_ns)
