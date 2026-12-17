import argparse
from array import array
from collections import Counter
import hashlib
import io
import json
import struct
import zipfile
import zlib


def swap_words(data, width):
    if width == 1:
        return data
    words = array({2: "H", 4: "I"}[width], data)
    words.byteswap()
    return words.tobytes()


def textures(data, order):
    table, extra = struct.unpack_from(order + "II", data)
    if extra != table + 8192 or extra + 8192 != len(data):
        raise ValueError("Unexpected TEX index")
    word_size = {b"DXT1": 2, b"DXT3": 2, b"RGBA": 4, b"U8V8": 2, b"I8  ": 1}
    sizes, base, chains = [], [], []
    for slot, offset in enumerate(struct.unpack_from(order + "2048I", data, table)):
        if not offset:
            continue
        size, fmt, index, width, height, levels = struct.unpack_from(order + "I4s4xIHHI", data, offset)
        if index != slot or offset + size > table or not 1 <= levels <= 16:
            raise ValueError(f"Invalid texture record {slot}")
        if order == "<":
            fmt = fmt[::-1]
            width, height = height, width
        end = data.index(b"\0", offset + 36, offset + size)
        name = data[offset + 36:end]
        if not name or name.startswith((b"Fonts/", b"UserInterface/")):
            continue
        key = name, fmt, width, height
        hashes = []
        cursor = end + 1
        for _ in range(levels):
            length, = struct.unpack_from(order + "I", data, cursor)
            cursor += 4
            pixels = data[cursor:cursor + length]
            cursor += length
            if order == ">":
                pixels = swap_words(pixels, word_size[fmt])
            hashes.append(hashlib.sha256(pixels).digest())
        if cursor != offset + size:
            raise ValueError(f"Unexpected mip data for texture {slot}")
        sizes.append(key)
        base.append((key, hashes[0]))
        chains.append((key, tuple(hashes)))
    return {"named_textures": sizes, "base_images": base, "mip_chains": chains}


def geometry(data, buf, order):
    raw = data[9:] if data[8] else zlib.decompress(data[9:], -15)
    tree, = struct.unpack_from(order + "I", raw)
    count, = struct.unpack_from(order + "I", raw, tree)
    placements = []
    for i in range(count):
        word, = struct.unpack_from(order + "I", raw, tree + 4 + 8 * i)
        offset = (word & 0xffffff) * 4
        name, matrix, position, _, _, kind = struct.unpack_from(order + "6I", raw, offset)
        if kind in (0x200002, 0x2003e9, 0x2003e8, 0x100021):
            label = buf[name:buf.index(b"\0", name)]
            xyz = struct.unpack_from(order + "3I", raw, position)
            axes = struct.unpack_from(order + "9I", raw, matrix)
            placements.append((kind, label, xyz, axes))
    return placements


def mesh_triangles(blocks, obj, order):
    mesh_list, keys = struct.unpack_from(order + "II", obj, 40)
    mesh, = struct.unpack_from(order + "I", blocks[mesh_list])
    vertices, vb, _, ib = struct.unpack_from(order + "4I", blocks[mesh])
    count = vertices * (keys if obj[12] == 1 else 1)
    stream = blocks[vb]
    if not count or vertices > 65536:
        raise ValueError(f"Invalid vertex count in block {mesh}")
    for stride in (16, 36, 40, 52):
        if ((stride * count + 15) & ~15) == len(stream):
            break
    else:
        raise ValueError(f"Unknown vertex layout in block {vb}")
    if order == ">":
        stream = swap_words(stream, 4)
    points = [stream[i * stride:i * stride + 12] for i in range(vertices)]
    kind, length = struct.unpack_from(order + "HH", blocks[ib])
    if kind != 1 or length % 3:
        raise ValueError(f"Expected a triangle list in block {ib}")
    indices = struct.unpack_from(order + f"{length}H", blocks[ib], 4)
    triangles = []
    for i in range(0, length, 3):
        a, b, c = indices[i:i + 3]
        if a != b and a != c and b != c:
            triangles.append(b"".join(sorted((points[a], points[b], points[c]))))
    return triangles


def models(data, order):
    table, count = struct.unpack_from(order + "II", data)
    if table + 16 * count != len(data):
        raise ValueError("Unexpected PRM handle table")
    blocks = []
    for i in range(count):
        offset, size = struct.unpack_from(order + "II", data, table + i * 16)
        if offset + size > table:
            raise ValueError(f"Invalid PRM block {i}")
        blocks.append(data[offset:offset + size])
    shapes = []
    palettes = {}
    for header in blocks:
        if len(header) != 64 or struct.unpack_from(order + "BBH", header) != (0, 1, 7):
            continue
        length, objects = struct.unpack_from(order + "II", header, 20)
        triangles = []
        for handle in struct.unpack_from(order + f"{length}I", blocks[objects]):
            obj = blocks[handle]
            kind, = struct.unpack_from(order + "H", obj, 2)
            if kind != 8:
                continue
            triangles.extend(mesh_triangles(blocks, obj, order))
            if obj[12] == 3:
                pairs, palette = struct.unpack_from(order + "II", obj, 56)
                spans = struct.unpack_from(order + f"{pairs * 2}I", blocks[palette])
                palettes[handle] = sum(spans[::2]) // 12
        if triangles:
            shapes.append(hashlib.sha256(b"".join(sorted(triangles))).digest())
    return shapes, list(palettes.values())


def animation_names(data, order):
    cursor = 16
    while cursor < len(data):
        kind, size = struct.unpack_from("<II", data, cursor)
        size &= 0x3fffffff
        if size < 8 or cursor + size > len(data):
            raise ValueError("Invalid ANM chunk")
        if kind == 4:
            count, blob, bones, names = struct.unpack_from(order + "4I", data, cursor + 8)
            start = cursor + 8 + 52 + 64 * count + blob + bones
            entries = data[start:start + names].split(b"\0")
            if len(entries) <= count or start + names > cursor + size:
                raise ValueError("Invalid animation name table")
            return entries[:count]
        cursor += size
    raise ValueError("No animation database")


def inspect_scene(scene, order):
    paths = {name.rsplit(".", 1)[-1].upper(): name for name in scene.namelist()}
    with scene.open(paths["PRP"]) as properties:
        header = properties.read(15)
    if header != b"IOPacked v0.1\0" + bytes([order == ">"]):
        raise ValueError("Expected PC data first and Xbox 360 data second")
    result = textures(scene.read(paths["TEX"]), order)
    result["placements"] = geometry(scene.read(paths["GMS"]), scene.read(paths["BUF"]), order)
    result["models"], palettes = models(scene.read(paths["PRM"]), order)
    result["animation_names"] = animation_names(scene.read(paths["ANM"]), order)
    stats = {
        "weighted_meshes": len(palettes),
        "max_bones": max(palettes, default=0),
        "meshes_over_30_bones": sum(n > 30 for n in palettes),
    }
    return result, stats


def compare(pc, xbox):
    left, pc_stats = inspect_scene(pc, "<")
    right, xbox_stats = inspect_scene(xbox, ">")
    report = {}
    for key in left:
        shared = Counter(left[key]) & Counter(right[key])
        report[key] = {"pc": len(left[key]), "xbox360": len(right[key]), "matching": sum(shared.values())}
    report["bone_palettes"] = {"pc": pc_stats, "xbox360": xbox_stats}
    return report


def main():
    parser = argparse.ArgumentParser(description="Compare Blood Money mission data without writing any game files.")
    parser.add_argument("pc", help="Steam installation ZIP or the matching PC mission ZIP")
    parser.add_argument("xbox360", help="Xbox 360 mission ZIP, for example M00_Main.ZIP")
    args = parser.parse_args()
    try:
        with zipfile.ZipFile(args.xbox360) as xbox, zipfile.ZipFile(args.pc) as pc:
            names = [name.lower() for name in xbox.namelist() if name.lower().endswith("_main.gms")]
            if len(names) != 1:
                raise ValueError("Expected one Xbox 360 main mission scene")
            mission = names[0][:-4]
            archives = [n for n in pc.namelist() if ("/" + n.lower()).endswith("/" + mission + ".zip")]
            if len(archives) == 1:
                with zipfile.ZipFile(io.BytesIO(pc.read(archives[0]))) as scene:
                    report = compare(scene, xbox)
            elif names[0] in [n.lower() for n in pc.namelist()]:
                report = compare(pc, xbox)
            else:
                raise ValueError(f"Expected a matching PC archive for {mission}")
    except (OSError, ValueError, IndexError, KeyError, zipfile.BadZipFile, struct.error, zlib.error) as error:
        parser.error(str(error))
    print(json.dumps({"scene": mission, **report}, indent=2))


if __name__ == "__main__":
    main()
