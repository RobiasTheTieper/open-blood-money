"""Optional source for the hotel model. Pass the destination GLB path."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[5]))
from tools.port.scene import glb, make_showcase_glb as model, paint

ROOMS = [("Lobby", -8, -8), ("Lounge", 0, -8), ("Suite", 0, 0), ("Laundry", -8, 0)]


def hotel(path):
    w = glb.GltfWriter("Night Audit")
    mats = {}
    for name, pixels in (("tile", model.tex_marble_tiles()), ("wall", model.tex_wallpaper()),
                         ("wood", model.tex_planks()), ("linen", model.tex_plaster())):
        mats[name] = w.add_material(name, w.add_texture(name, 128, 128, pixels))
    mats["brass"] = w.add_material("brass", None, (0.76, 0.47, 0.17, 1))
    mats["velvet"] = w.add_material("velvet", None, (0.38, 0.05, 0.07, 1))
    mats["opal"] = w.add_material("opal")
    w.doc["materials"][mats["opal"]]["emissiveFactor"] = [1, .83, .55]
    sign = paint.Canvas(256, 64, (24, 47, 48, 255))
    gold = (240, 197, 125, 255)
    sign.frame(3, 3, 253, 61, gold, 2)
    sign.text_centred(128, 12, "HOTEL ORIOLE", gold, 3)
    sign.text_centred(128, 42, "PORT HALDEN", gold, 1)
    mats["sign"] = w.add_material("Hotel sign", w.add_texture("Oriole", 256, 64, bytes(sign.px)))

    def emit(name, mesh, extras=None):
        prims = [(mats[m], pos, None, uv, tris) for m, (pos, uv, tris) in mesh.parts.items()]
        w.add_node(name, w.add_mesh(name, prims), extras=extras)

    def marker(name, point, **kw):
        w.add_node(name, translation=model.b2g(point), extras=kw or None)

    walk = []
    for name, x, y in ROOMS:
        volume = model.Mesh()
        volume.box("wall", (x, y, 0), (x + 8, y + 8, 3.7), cell=100)
        emit("room_" + name, volume)
        room = model.Mesh()
        model.floor(room, "tile" if name in ("Lobby", "Laundry") else "wood",
                    x + .08, y + .08, x + 7.92, y + 7.92, 0)
        model.floor(room, "linen", x, y, x + 8, y + 8, 3.6, down=True)
        corners = [(x, y), (x + 8, y), (x + 8, y + 8), (x, y + 8)]
        for a, b in zip(corners, corners[1:] + corners[:1]):
            door = any(a[i] == b[i] == 0 for i in (0, 1))
            # Separate opposite faces at shared walls, including their door jambs.
            shift = ((a[1] - b[1]) / 100, (b[0] - a[0]) / 100)
            start, end = [(p[0] + shift[0], p[1] + shift[1]) for p in (a, b)]
            model.wall(room, "linen" if name == "Laundry" else "wall", start, end, 0, 3.6,
                       [(3, 5, 2.6)] if door else [])
        for i in (2, 6):
            pos = x + i, y + 4
            room.prism("brass", pos, .045, 3, 3.6)
            room.prism("opal", pos, .27, 2.8, 3.04, sides=12)
            colour = (.6, .8, 1) if name == "Laundry" else (1, .77, .51)
            lamp = w.add_light(f"{name}_{i}", colour=colour, intensity=47, range_=6)
            w.add_node(f"Lamp_{name}_{i}", translation=model.b2g((*pos, 2.72)), light=lamp)
        emit(name, room, {"room": name})
        walk.append((x + .4, y + .4, x + 7.6, y + 7.6))
    for a, b, x, y in (("Lobby", "Lounge", 0, -4), ("Laundry", "Suite", 0, 4),
                       ("Lobby", "Laundry", -4, 0), ("Lounge", "Suite", 4, 0)):
        dx, dy = (0, 1) if x == 0 else (1, 0)
        quad = [(x + sign * dx, y + sign * dy, z) for sign, z in ((-1, 0), (1, 0), (1, 2.6), (-1, 2.6))]
        name = f"portal_{a}_{b}"
        w.add_node(name, w.add_mesh(name, [(None, [model.b2g(p) for p in quad], None, None, [(0, 1, 2), (0, 2, 3)])]))
        rx, ry = (.4, .6) if not dx else (.6, .4)
        walk.append((x - rx, y - ry, x + rx, y + ry))
    furnishing = model.Mesh()
    for offset in (-4, 4):
        for axis in ("x", "y"):
            model.doorway_reveal(furnishing, "wood", axis, 0, offset - 1, offset + 1, -.08, .08, 2.6)
    furnishing.quad("sign", (-5, -.11, 2.74), (-3, -.11, 2.74), (-3, -.11, 3.24), (-5, -.11, 3.24),
                    [(0, 1), (1, 1), (1, 0), (0, 0)])
    for x in (-5.08, -2.92):
        furnishing.box("wood", (x - .08, -.19, 0), (x + .08, -.08, 2.68))
        furnishing.box("brass", (x - .11, -.22, 2.55), (x + .11, -.08, 2.68))
    for x in (-6.2, -1.8):
        furnishing.box("brass", (x - .04, -.23, 1.4), (x + .04, -.08, 2.2))
        furnishing.prism("opal", (x, -.26), .095, 1.62, 2.09)
    rug = model.Mesh()
    model.floor(rug, "velvet", -4.85, -7.8, -3.15, -.2, .009)
    for x in (-4.78, -3.27):
        model.floor(rug, "brass", x, -7.8, x + .05, -.2, .014)
    emit("nocol_Runner", rug, {"casts_shadow": False})
    furnishing.box("wood", (-7.15, -5.6, 0), (-6.25, -2.4, 1.05))
    furnishing.box("brass", (-7.2, -5.65, 1.05), (-6.2, -2.35, 1.11))
    furnishing.box("wood", (1.3, 5.5, 0), (3.4, 7.7, .45))
    furnishing.box("linen", (1.3, 5.5, .45), (3.4, 7.7, .68))
    furnishing.box("velvet", (1.3, 5.5, .68), (3.4, 6.05, .73))
    furnishing.box("wood", (-5, -7.95, 0), (-3, -7.87, 2.65))
    for x in (-4.15, -3.85):
        furnishing.box("brass", (x, -7.87, .8), (x + .05, -7.79, 1.3))
    # Lounge seating and two tables. Only original meshes travel with the mod.
    furnishing.box("wood", (2.4, -7.65, 0), (5.6, -6.65, .34))
    furnishing.box("velvet", (2.4, -7.66, .32), (5.6, -7.45, 1.05))
    for x in (2.4, 5.32):
        furnishing.box("velvet", (x, -7.6, .32), (x + .28, -6.6, .75))
    for x in (2.7, 3.58, 4.46):
        furnishing.box("velvet", (x, -7.4, .34), (x + .84, -6.55, .53))
    for x, y, width in ((6.75, 6.7, .85), (-4, 7.1, 2.5)):
        for edge in (-1, 1):
            leg = x + edge * (width / 2 - .09)
            furnishing.box("wood", (leg - .05, y - .35, 0), (leg + .05, y + .35, .76))
        furnishing.box("wood", (x - width / 2, y - .4, .76), (x + width / 2, y + .4, .83))
    emit("Furniture", furnishing)
    pos, tri = model.nav_mesh(walk, [(-8, -6.1, -5.8, -1.9), (1, 5.1, 3.8, 8), (2, -8, 6, -6.2),
                                      (6, 6, 8, 8), (-5.6, 6, -2.4, 8)])
    w.add_node("nav_Hotel", w.add_mesh("Ground", [(None, pos, None, None, tri)]))
    marker("start", (-4, -6, 0))
    marker("object_Exit", (-4, -7.35, 0))
    marker("object_HallHum", (-5, 6, 2))
    marker("object_AlarmSpeaker", (-4, -2, 2))
    # Spawn transforms only. Night Audit's Lua defines all three routines.
    marker("actor_Director", (6, 4, 0), type="target_don")
    marker("actor_Porter", (-4, 5, 0), type="worker")
    marker("actor_Watch", (5, -4, 0), type="guard_hallway")
    w.write(path)


if __name__ == "__main__":
    hotel(Path(sys.argv[1]))
