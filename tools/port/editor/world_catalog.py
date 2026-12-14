"""Index installed game assets by mission and stable geometry number.

The PC archive's name buffer and geometry table are enough for the picker.
Open the more expensive model and texture data only for an actual placement.
"""
from functools import lru_cache
from pathlib import Path
import struct
import zipfile
import zlib

from tools.port.scene.pc_source import child


def archive(root, code):
    return child(child(child(Path(root), "Scenes"), code), code + "_main.zip")


def _member(z, ext):
    path, = [name for name in z.namelist() if name.lower().endswith("_main." + ext)]
    return z.read(path)


def objects(gms, names):
    size, _, stored = struct.unpack_from("<IIB", gms)
    data = gms[9:] if stored else zlib.decompress(gms[9:], -15)
    if len(data) != size:
        raise ValueError("Invalid scene object table")
    tree, = struct.unpack_from("<I", data)
    count, = struct.unpack_from("<I", data, tree)
    stack = []
    for i in range(count):
        ref, = struct.unpack_from("<I", data, tree + 4 + 8*i)
        offset = (ref & 0xffffff) * 4
        rec = struct.unpack_from("<13I", data, offset)
        start, prim, kind, number = rec[0], rec[3], rec[5], rec[12]
        name = names[start:names.index(b"\0", start)].decode("latin1")
        if ref >> 25:
            del stack[-(ref >> 25):]
        yield kind, name, prim, number, stack[-1] if stack else "", tuple(stack)
        if ref & 0x1000000:
            stack.append(name)


@lru_cache(maxsize=24)
def _index(path, stamp, size):
    with zipfile.ZipFile(path) as z:
        records = list(objects(_member(z, "gms"), _member(z, "buf")))
    result = dict(actor=[], prop=[], outfit=[], pickup=[])
    for kind, name, prim, number, parent, parents in records:
        if not name or not name.isascii():
            continue
        if kind == 0x2003e9 and prim and parent:
            # The stock animal rigs also use Ground, but cannot take a
            # humanoid marker's animation set.
            if "Animals" in parent.split("!") or parent.startswith("Rats!") or parent.endswith(("!Rat", "!1st_Dog")):
                continue
            label, group = parent, "actor"
        elif kind == 0x100446 and name != "HitmanTemplate":
            label, group = name, "outfit"
        elif kind == 0x100428:
            label, group = name, "pickup"
        elif kind == 0x200002 and prim and not any(
                p.lower().startswith(("clonegroup_", "alllevels/")) for p in parents):
            label, group = name, "prop"
        else:
            continue
        result[group].append((number, label, prim))
    return result


def entries(install, code):
    path = archive(install, code)
    stat = path.stat()
    return _index(path, stat.st_mtime_ns, stat.st_size)


def preview(install, code, number):
    """Use exactly the chosen instance, including duplicate prop names."""
    from tools.port.editor import level_assets, missions
    from tools.port.scene import prm
    builder = missions.read_mission_scene(install, code)
    node = next(n for _, n in builder.root.walk() if n.compiled and n.compiled.geom_nr == number)
    return level_assets.geometry(builder, node, prm.as_dump(builder.prims))
