#!/usr/bin/env python3
"""Write a large standalone level that stretches the world loader.

  python tools/port/tests/stress_world.py build/levels/stress
  python tools/port/level.py shots build/levels/stress

Three floors of offices round a corridor, joined by ramps: about 60 rooms with
hinged and sliding doors, glass windows, a lamp in each room, props from the
installed game and people who wander. --no-rooms turns off room culling so the
two can be compared. Drive it from level.py with Lua: see STRESS in mission.lua.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import random
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from tools.port.scene import glb, make_showcase_glb as model  # noqa: E402

STOREY, HEIGHT = 4.0, 3.4           # floor to floor, floor to ceiling
WIDTH, COLUMNS = 48.0, 10
SOUTH, NORTH = (0.0, 13.0), (16.0, 29.0)
STAIRS = (48.0, 2.0, 52.0, 17.0)
HALF_WALL = .08
DOOR = 1.1
PROPS = {
    "M04": ((678, "Plc04A_PottedPlantB_05"), (721, "Fc04E_OfficeChair_01"), (790, "Fc04E_Desk_01"),
            (714, "Fc04E_FilingCabinet_02"), (1251, "Fc04C_TableDining_A_01"), (1254, "Fc04C_ChairLounge_B_02"),
            (1661, "Fc04C_BookShelf_A_03"), (1660, "Fc04C_ChairDining_A_02"), (1253, "Fc04C_TableCoffee_A_02")),
    "M08": ((5202, "Fc08B_BigDesk_01"), (5204, "Fc08A_Armchair_01"), (5205, "Fc08A_Sofa_2m_01"),
            (5206, "Fc08A_Sofa_3m_01"), (5160, "Plc12A_PlantG_01"), (6377, "Plc12A_PlantD_01"),
            (7716, "Fc03A_PianoChair_01"), (5203, "Fc08B_Cafedesk_01")),
}
PEOPLE = (
    ("civilian", "M08", 415, "Civilians!5thDeckInside!VIPBarLounge!VIPBarMale_02!VIPBarMale_02"),
    ("civilian", "M08", 421, "Civilians!5thDeckInside!VIPBarLounge!VIPBarFemale_04!VIPBarFemale_04"),
    ("civilian", "M04", 319, "Actors!MainBuilding!Staff!NurseFemale"),
    ("guard", "M04", 325, "Actors!MainBuilding!Guards!ReceptionGuards!ReceptionGuard"),
)
MISSION = """\
-- Doors work, everyone wanders from room to room and nothing ends the mission.
STRESS = { doors = {}, people = {}, trips = 0, floors = {}, rooms = %s }
local active
local function begin()
  for i, door in ipairs(%s) do
    local ref = obm.world.find_geom("Door_" .. door.id)
    local bound = ref and door.hinged and obm.world.bind_hinged_door(ref, false, false) or
      ref and not door.hinged and obm.world.bind_sliding_door(ref, false, false)
    if not bound then error("door " .. i .. " did not bind") end
    STRESS.doors[i] = { ref = ref, hinged = door.hinged, x = door.x, y = door.y, z = door.z }
  end
  for i = 1, %d do
    local actor = obm.mission.actor(("Person%%02d"):format(i - 1))
    if not actor then error("person " .. i .. " is missing") end
    obm.ai.clear_patrol(actor)
    STRESS.people[i] = { actor = actor, retry = i / 10 }
  end
  active = true
end

obm.on("scene_unload", function() active = false end)
obm.on("frame", function(dt)
  if not active or dt <= 0 or obm.scene.menu_open() then return end
  for i, person in ipairs(STRESS.people) do
    person.retry = person.retry - dt
    local x, y, z = obm.world.get_pos(person.actor)
    local room = person.room
    if x and room and (x - room.x)^2 + (z - room.z)^2 < 60^2 and math.abs(y - room.y) < 100 then
      STRESS.trips = STRESS.trips + 1
      STRESS.floors[room.y] = (STRESS.floors[room.y] or 0) + 1
      person.room, person.retry = nil, 1
    elseif person.retry <= 0 then
      person.room = person.room or STRESS.rooms[math.random(#STRESS.rooms)]
      obm.ai.go_to(person.actor, person.room.x, person.room.y, person.room.z, i %% 5 == 0)
      person.retry = 3
    end
  end
end)

obm.mission.define { exit = { objects = { "Exit" } }, on = { start = { run = begin } } }
"""


def stable_id(name):
    return hashlib.md5(name.encode()).hexdigest()


def rect(*r):
    return r


def normals(pos, tris):
    """Every face of the generator has its own corners, so corners take the face's normal."""
    result = [(0.0, 1.0, 0.0)] * len(pos)
    for tri in tris:
        a, b, c = (pos[i] for i in tri)
        u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        size = math.sqrt(sum(x * x for x in n)) or 1
        for i in tri:
            result[i] = tuple(x / size for x in n)
    return result


class Level:
    def __init__(self, args):
        self.args = args
        self.random = random.Random(4)
        w = self.w = glb.GltfWriter("Stress world")
        self.mats = {}
        for name, pixels in (("tile", model.tex_marble_tiles()), ("wall", model.tex_wallpaper()),
                             ("wood", model.tex_planks()), ("plaster", model.tex_plaster()),
                             ("brick", model.tex_brick())):
            self.mats[name] = w.add_material(name, w.add_texture(name, 128, 128, pixels))
        self.mats["leaf"] = w.add_material("leaf", None, (.35, .2, .1, 1))
        self.mats["opal"] = w.add_material("opal")
        w.doc["materials"][self.mats["opal"]]["emissiveFactor"] = [1, .83, .55]
        self.mats["glass"] = w.add_material("glass", None, (.6, .8, .85, .25), alpha_mode="BLEND")
        self.rooms, self.doors, self.assets, self.views = [], [], [], []
        self.walk = {}

    def emit(self, name, mesh, extras=None, at=None):
        prims = [(self.mats[m], pos, normals(pos, tris) if self.args.detailed else None, uv, tris)
                 for m, (pos, uv, tris) in mesh.parts.items()]
        if self.args.detailed:
            extras = dict(extras or {}, obm_surface=True)
        self.w.add_node(name, self.w.add_mesh(name, prims), extras=extras,
                        translation=model.b2g(at) if at else None)

    def marker(self, name, point, **extras):
        self.w.add_node(name, translation=model.b2g(point), extras=extras or None)

    def volume(self, name, lo, hi, **extras):
        mesh = model.Mesh()
        mesh.box("wall", lo, hi, cell=1000)
        self.emit("room_" + name, mesh, extras)

    def room(self, name, x0, y0, x1, y1, z, openings=(), floor="wood", lamps=1, ceiling=True):
        """openings: (side, from, to, bottom, top) with side s, e, n or w."""
        self.volume(name, (x0, y0, z), (x1, y1, z + HEIGHT + .05))
        mesh, t = model.Mesh(), HALF_WALL
        model.floor(mesh, floor, x0 + t, y0 + t, x1 - t, y1 - t, z, cell=2)
        if ceiling:
            model.floor(mesh, "plaster", x0, y0, x1, y1, z + HEIGHT, down=True, cell=2)
        ends = dict(s=((x0, y0 + t), (x1, y0 + t)), e=((x1 - t, y0), (x1 - t, y1)),
                    n=((x1, y1 - t), (x0, y1 - t)), w=((x0 + t, y1), (x0 + t, y0)))
        for side, (a, b) in ends.items():
            holes = []
            for where, lo, hi, bottom, top in openings:
                if where == side:
                    start = a[0] if side in "sn" else a[1]
                    span = sorted((abs(lo - start), abs(hi - start)))
                    holes.append((*span, top))
                    if bottom:
                        p, q = [(a[0] + (b[0] - a[0]) * s / math.dist(a, b), a[1] + (b[1] - a[1]) * s / math.dist(a, b))
                                for s in span]
                        model.wall(mesh, "wall", p, q, z, z + bottom)
            model.wall(mesh, "wall", a, b, z, z + HEIGHT, holes, cell=2)
        lights = [((x0 + x1) / 2, (y0 + y1) / 2)] if lamps == 1 else [
            (x0 + (x1 - x0) * (i + .5) / lamps, (y0 + y1) / 2) for i in range(lamps)]
        for i, (x, y) in enumerate(lights):
            mesh.prism("opal", (x, y), .25, z + HEIGHT - .3, z + HEIGHT - .06, sides=12)
            tint = self.random.choice(((1, .77, .51), (.7, .85, 1), (1, .95, .85)))
            lamp = self.w.add_light(f"{name}_{i}", colour=tint, intensity=70, range_=8)
            self.w.add_node(f"Lamp_{name}_{i}", translation=model.b2g((x, y, z + HEIGHT - .4)), light=lamp)
        self.emit(name, mesh)
        self.rooms.append((name, x0, y0, x1, y1, z))

    def doorway(self, axis, wall, lo, hi, z, kind):
        """A reveal through the wall and, for kind h or s, a hinged or sliding leaf."""
        mesh, t, top = model.Mesh(), HALF_WALL, 2.3
        model.doorway_reveal(mesh, "wood", axis, wall, lo, hi, wall - t, wall + t, top)
        self.emit(f"Reveal_{axis}_{wall}_{lo}_{z}", mesh, at=(0, 0, z))
        if not kind:
            return
        mid = (lo + hi) / 2
        at = (wall, mid, z) if axis == "x" else (mid, wall, z)
        name = f"Leaf_{axis}_{wall:g}_{lo:g}_{z:g}"
        ident, leaf = stable_id(name), model.Mesh()
        a, b = ((wall - .025, lo, z + .01), (wall + .025, hi, z + top)) if axis == "x" else (
            (lo, wall - .025, z + .01), (hi, wall + .025, z + top))
        leaf.box("leaf", a, b, cell=10)
        self.emit(name, leaf, dict(obm_mover=ident))
        door = dict(width=(hi - lo) * 100, height=top * 100, angle=90 if axis == "x" else 0)
        if kind == "h":
            door["hinge"] = "LEFT"
        self.marker("object_Door_" + ident, at, door=door)
        x, y, up = model.b2g(at)[0] * 100, z * 100, -model.b2g(at)[2] * 100
        self.doors.append(dict(id=ident, hinged=kind == "h", x=x, y=y, z=up))

    def window(self, lo, hi, y, z):
        mesh = model.Mesh()
        mesh.box("glass", (lo, y - .01, z + .9), (hi, y + .01, z + 2.4), cell=10)
        self.emit(f"Glass_{lo:g}_{y:g}_{z:g}", mesh, dict(casts_shadow=False, breakable=True))
        frame = model.Mesh()
        for a, b in (((lo, .9), (hi, .96)), ((lo, 2.34), (hi, 2.4)), ((lo, .9), (lo + .06, 2.4)), ((hi - .06, .9), (hi, 2.4))):
            frame.box("wood", (a[0], y - .1, z + a[1]), (b[0], y + .1, z + b[1]), cell=10)
        self.emit(f"Frame_{lo:g}_{y:g}_{z:g}", frame)

    def floor(self, k):
        z, step, t = k * STOREY, WIDTH / COLUMNS, HALF_WALL
        walk = self.walk[k] = [rect(.4, 13.4, WIDTH - .4, 15.6)]
        corridor = [("e", 13.95, 15.05, 0, 2.3)]
        for side, (y0, y1), wall, outer in (("S", SOUTH, 13.0, 0.0), ("N", NORTH, 16.0, 29.0)):
            for i in range(COLUMNS):
                x0, x1 = i * step, (i + 1) * step
                mid = (x0 + x1) / 2
                name = f"{side}{k}{i:02d}"
                lo, hi = mid - DOOR / 2, mid + DOOR / 2
                holes = [("n" if side == "S" else "s", lo, hi, 0, 2.3),
                         ("s" if side == "S" else "n", x0 + 1.2, x1 - 1.2, .9, 2.4)]
                corridor.append(("s" if side == "S" else "n", lo, hi, 0, 2.3))
                if i % 2:
                    holes.append(("w", 5, 6.1, 0, 2.3))
                    self.doorway("x", x0, 5, 6.1, z, "") if side == "S" else None
                    if side == "N":
                        holes[-1] = ("w", 22, 23.1, 0, 2.3)
                        self.doorway("x", x0, 22, 23.1, z, "")
                else:
                    holes.append(("e", *((5, 6.1) if side == "S" else (22, 23.1)), 0, 2.3))
                self.room(name, x0, y0, x1, y1, z, holes, "tile" if i % 3 == 0 else "wood", lamps=1)
                self.doorway("y", wall, lo, hi, z, ("h", "s", "")[i % 3])
                self.window(x0 + 1.2, x1 - 1.2, outer, z)
                walk += [rect(x0 + .4, y0 + .4, x1 - .4, y1 - .4), rect(lo + .3, wall - .4, hi - .3, wall + .4)]
                if i % 2:
                    y = 5 if side == "S" else 22
                    walk.append(rect(x0 - .4, y + .3, x0 + .4, y + .8))
        self.room(f"Corridor{k}", 0, 13, WIDTH, 16, z, corridor, "tile", lamps=5)
        self.volume(f"Nook{k}", (20, 13, z), (24, 16, z + 2), zone=True)
        self.doorway("x", WIDTH, 13.95, 15.05, z, "")
        walk += [rect(WIDTH - .4, 14.2, WIDTH + .3, 14.8)]
        walk += [rect(a, 12.5, b, 16.6) for a, b in ((48.3, 49.8), (49.8, 50.2), (50.2, 51.7))]

    def stairs(self):
        x0, y0, x1, y1 = STAIRS
        top = STOREY * (self.args.floors - 1) + HEIGHT
        self.volume("Stairs", (x0, y0, 0), (x1, y1, top + .05))
        mesh, t = model.Mesh(), HALF_WALL
        for a, b, holes in (((x0 + 0, y0 + t), (x1, y0 + t), ()), ((x1 - t, y0), (x1 - t, y1), ()),
                            ((x1, y1 - t), (x0, y1 - t), ())):
            model.wall(mesh, "plaster", a, b, 0, top, holes)
        for k in range(self.args.floors):
            z = k * STOREY
            model.wall(mesh, "plaster", (x0 + t, y1), (x0 + t, y0), z, z + STOREY if k < self.args.floors - 1 else top,
                       [(y1 - 15.05, y1 - 13.95, 2.3)])
            model.floor(mesh, "tile", x0 + t, 12.5, x1 - t, y1 - t, z)
            model.floor(mesh, "plaster", x0 + t, 12.5, x1 - t, y1 - t, z - .2, down=True)
            if k == self.args.floors - 1:
                continue
            for lo, hi, ya, yb, za, zb in ((x0 + t, 50, 12.5, 4.5, 0, STOREY / 2), (50, x1 - t, 4.5, 12.5, STOREY / 2, STOREY)):
                a, b, c, d = (lo, ya, z + za), (hi, ya, z + za), (hi, yb, z + zb), (lo, yb, z + zb)
                uv = [(0, 0), (1, 0), (1, 5), (0, 5)]
                up = ya < yb
                mesh.quad("wood", *((a, b, c, d) if up else (b, a, d, c)), uv)
                under = [(p[0], p[1], p[2] - .15) for p in ((b, a, d, c) if up else (a, b, c, d))]
                mesh.quad("plaster", *under, uv)
            model.floor(mesh, "tile", x0 + t, y0 + t, x1 - t, 4.5, z + STOREY / 2)
            model.floor(mesh, "plaster", x0 + t, y0 + t, x1 - t, 4.5, z + STOREY / 2 - .15, down=True)
            lamp = self.w.add_light(f"Stairs{k}", colour=(1, .95, .85), intensity=70, range_=8)
            self.w.add_node(f"Lamp_Stairs{k}", translation=model.b2g((50, 14.5, z + 3)), light=lamp)
        model.floor(mesh, "plaster", x0, y0, x1, y1, top, down=True)
        self.emit("Stairs", mesh)
        self.rooms.append(("Stairs", *STAIRS, 0))

    def navigation(self):
        def add(name, rects, height):
            pos, tris = model.nav_mesh(rects, height=height)
            self.w.add_node("nav_" + name, self.w.add_mesh("nav_" + name, [(None, pos, None, None, tris)]))
        for k, rects in self.walk.items():
            z = k * STOREY
            add(f"Floor{k}", rects, lambda x, y: z)
            if k == self.args.floors - 1:
                continue
            slope = STOREY / 2 / 8
            add(f"Up{k}", [rect(48.3, 4.5, 49.8, 12.5)], lambda x, y: z + (12.5 - y) * slope)
            add(f"Turn{k}", [rect(a, 2.6, b, 4.5) for a, b in ((48.3, 49.8), (49.8, 50.2), (50.2, 51.7))],
                lambda x, y: z + STOREY / 2)
            add(f"On{k}", [rect(50.2, 4.5, 51.7, 12.5)], lambda x, y: z + STOREY / 2 + (y - 4.5) * slope)
        add("Yard", [rect(-6, -8, 56, -1)], lambda x, y: -.05)

    def furnish(self):
        everything = [(m, *p) for m, props in PROPS.items() for p in props]
        rooms = [r for r in self.rooms if r[0][0] in "SN" and r[0] != "Stairs"]
        for i in range(self.args.props):
            name, x0, y0, x1, y1, z = rooms[i % len(rooms)]
            mission, geom, prop = everything[(i * 7 + i // len(rooms)) % len(everything)]
            # Along the side walls, clear of doors and the middle.
            left, slot = i // len(rooms) % 2, i // len(rooms) // 2
            x = x0 + .6 if left else x1 - .6
            south = name[0] == "S"
            y = (y0 + .9 + slot * 1.35) if south else (y1 - .9 - slot * 1.35)
            blocked = 5.5 if south else 22.5
            if abs(y - blocked) < 1.1:
                y += 2.2 if south else -2.2
            turn = math.radians(90 if left else -90)
            c, s = math.cos(turn), math.sin(turn)
            self.assets.append(dict(kind="prop", mission=mission, name=prop, geom=geom, solid=True,
                                    matrix=[[c, -s, 0, x], [s, c, 0, y], [0, 0, 1, z], [0, 0, 0, 1]]))
        for i in range(self.args.actors):
            name, x0, y0, x1, y1, z = rooms[i * 7 % len(rooms)]
            role, mission, geom, who = PEOPLE[i % len(PEOPLE)]
            extras = dict(role=role, type="guard_hallway" if role == "guard" else "worker")
            if self.args.props:
                extras["appearance"] = dict(kind="actor", mission=mission, name=who, geom=geom)
            self.marker(f"actor_Person{i:02d}", ((x0 + x1) / 2 + i % 3 - 1, (y0 + y1) / 2 + i % 2, z), **extras)

    def look(self):
        def view(name, at, to):
            to_game = lambda p: [round(p[0] * 100, 1), round(p[2] * 100, 1), round(p[1] * 100, 1)]
            self.views.append(dict(name=name, at=to_game(at), to=to_game(to)))
        view("corridor", (47, 14.5, 1.7), (0, 14.5, 1.2))
        view("room_from_corridor", (2.4, 14.8, 1.7), (2.4, 0, 1.2))
        view("corner_office", (.7, .7, 1.7), (4, 12, 1))
        view("window", (12, 9, 1.7), (12, 0, 1.4))
        view("stairs", (51.5, 16.5, 5.7), (49, 4, 3))
        view("street", (24, -14, 1.7), (24, 0, 5))
        view("street_corner", (-14, -14, 9), (24, 14, 3))
        view("top_corridor", (1, 14.5, 9.7), (48, 14.5, 9.2))

    def build(self, out):
        for k in range(self.args.floors):
            self.floor(k)
        self.stairs()
        self.navigation()
        self.furnish()
        self.look()
        yard, top = model.Mesh(), STOREY * (self.args.floors - 1) + HEIGHT
        model.floor(yard, "tile", -30, -30, 80, 0, -.05, tile=4, cell=10)
        model.floor(yard, "tile", -30, 0, 0, 60, -.05, tile=4, cell=10)
        model.floor(yard, "tile", 52, 0, 80, 60, -.05, tile=4, cell=10)
        model.floor(yard, "tile", 0, 29, 52, 60, -.05, tile=4, cell=10)
        model.floor(yard, "tile", 0, 0, 52, 29, top + .2, tile=4, cell=10)
        # Outer faces: brick with the same window holes.
        step = WIDTH / COLUMNS
        for k in range(self.args.floors):
            z = k * STOREY
            for y, a, b in ((0, (WIDTH, -HALF_WALL), (0, -HALF_WALL)), (29, (0, 29 + HALF_WALL), (WIDTH, 29 + HALF_WALL))):
                holes = [(i * step + 1.2, (i + 1) * step - 1.2, 2.4) for i in range(COLUMNS)]
                model.wall(yard, "brick", a, b, z - .05, z + STOREY, holes, cell=4)
                for lo, hi, _ in holes:
                    ends = ((WIDTH - lo, a[1]), (WIDTH - hi, a[1])) if y == 0 else ((lo, a[1]), (hi, a[1]))
                    model.wall(yard, "brick", *ends, z - .05, z + .9)
        model.wall(yard, "brick", (-HALF_WALL, 0), (-HALF_WALL, 29), 0, top + .2, cell=4)
        model.wall(yard, "brick", (52 + HALF_WALL, 29), (52 + HALF_WALL, 0), 0, top + .2, cell=4)
        self.emit("Yard", yard)
        self.marker("start", (2.4, 14.5, 0))
        self.marker("object_Exit", (47, 14.5, 0))
        self.w.doc["extras"] = dict(obm_assets=self.assets, obm_rooms=self.args.rooms)
        if self.args.detailed:
            self.w.doc["extras"]["obm_surfaces"] = 1
        out.mkdir(parents=True, exist_ok=True)
        self.w.write(out / "world.glb")

        def lua(value):
            if isinstance(value, dict):
                return "{" + ", ".join(f"{k} = {lua(v)}" for k, v in value.items()) + "}"
            if isinstance(value, (list, tuple)):
                return "{" + ", ".join(map(lua, value)) + "}"
            return json.dumps(value)
        rooms = [dict(name=n, x=(x0 + x1) * 50, z=(y0 + y1) * 50, y=z * 100) for n, x0, y0, x1, y1, z in self.rooms]
        (out / "mission.lua").write_text(MISSION % (lua(rooms), lua(self.doors), self.args.actors), encoding="utf-8")
        manifest = dict(schema_version=1, id="openblood.stress", name="Stress world", version="1.0.0", category="level",
                        author="Open Blood Money", description="A generated level for testing the world loader.",
                        levels=[dict(id="stress", title="Stress world", world="world.glb", mission="mission.lua")])
        (out / "mod.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        out.with_name(out.name + ".views.json").write_text(json.dumps(self.views, indent=1) + "\n", encoding="utf-8")
        print(f"{len(self.rooms)} rooms, {len(self.doors)} doors, {len(self.assets)} props, {self.args.actors} people "
              f"in {out}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("out", type=Path)
    parser.add_argument("--floors", type=int, default=3)
    parser.add_argument("--props", type=int, default=900, help="props from the installed PC game (0 needs no PC game)")
    parser.add_argument("--actors", type=int, default=60)
    parser.add_argument("--detailed", action="store_true", help="use high-detail surfaces")
    parser.add_argument("--no-rooms", dest="rooms", action="store_false", help="draw everything as one room")
    args = parser.parse_args(argv)
    Level(args).build(args.out)


if __name__ == "__main__":
    main()
