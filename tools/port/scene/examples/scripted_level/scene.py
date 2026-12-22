"""A small level built by a script: an office with a window on a yard.

  python tools/port/level.py export tools/port/scene/examples/scripted_level/scene.py build/levels/scripted
  python tools/port/level.py shots build/levels/scripted
  python tools/port/level.py play build/levels/scripted

level.py runs this file inside Blender with the level editor add-on loaded.
Units are metres with Z up. Pass --save scene.blend to look at the result in
Blender. files/scripts/story.lua is the hand-written part of the mission.
"""
import math
from pathlib import Path

import bpy
from mathutils import Vector
from openblood_blender import external_wizard, ops_create

THICK = .2


def material(name, colour, alpha=1.0):
    mat = ops_create.get_or_make_material(name, (*colour, alpha))
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Alpha"].default_value = alpha
    if alpha < 1:
        mat.surface_render_method = "BLENDED"
    return mat


def box(name, lo, hi, mat, role="MESH", collide=True):
    """An axis-aligned box from one corner to the other."""
    mesh = ops_create._make_box_mesh(name, *(b - a for a, b in zip(lo, hi)))
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    obj.location = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2])
    obj.obm.role = role
    obj.obm.collide = collide
    ops_create.link_exclusively(obj, ops_create.ensure_collection("Rooms" if role == "ROOM" else "Building"))
    return obj


def room(name, lo, hi, part_of=""):
    """A room volume. Its openings are found when the level loads. Give an
    L-shaped room a second volume with part_of set to the first one's name."""
    volume = box("room_" + name, lo, hi, ops_create.get_or_make_material("OBM_Room", (.2, .6, 1, .1)), "ROOM")
    volume.display_type = "WIRE"
    volume.hide_render = True
    volume.obm.room_part_of = part_of
    return volume


def wall(name, a, b, height, mat, holes=()):
    """A wall along x or y with holes given as (from, to, bottom, top)."""
    axis = 0 if a[1] == b[1] else 1
    start, end = a[axis], b[axis]

    def piece(i, lo, hi, bottom, top):
        if hi - lo < .01 or top - bottom < .01:
            return
        p, q = [a[0] - THICK / 2, a[1] - THICK / 2, bottom], [a[0] + THICK / 2, a[1] + THICK / 2, top]
        p[axis], q[axis] = lo, hi
        box(f"{name}_{i}", p, q, mat)

    at = start
    for i, (lo, hi, bottom, top) in enumerate(sorted(holes)):
        piece(f"{i}a", at, start + lo, 0, height)
        piece(f"{i}b", start + lo, start + hi, 0, bottom)
        piece(f"{i}c", start + lo, start + hi, top, height)
        at = start + hi
    piece("end", at, end, 0, height)


def map_floor(name, height):
    """Names a floor of the pause map. Without any, the floors are found from
    the rooms and called Ground Floor, First Floor and so on."""
    bpy.context.scene.cursor.location = (0, 0, height)
    bpy.ops.obm.add_map_floor(floor=name)


def camera(name, eye, target):
    """Every camera becomes a picture in level.py shots."""
    data = bpy.data.cameras.new(name)
    data.angle = math.radians(75)
    obj = bpy.data.objects.new(name, data)
    obj.location = eye
    obj.rotation_euler = (Vector(target) - Vector(eye)).to_track_quat("-Z", "Y").to_euler()
    bpy.context.scene.collection.objects.link(obj)


def main():
    ops_create.clear_active_scene(bpy.context)
    settings = bpy.context.scene.obm
    settings.mode = "CUSTOM"
    settings.level_title = "Scripted Level"
    settings.time_of_day = "sunset"
    settings.mod_files = str(Path(__file__).with_name("files"))
    settings.custom_lua = 'require("story").start(level)'
    settings.briefing_text = "The manager works late. Leave through the yard gate."

    plaster = material("Plaster", (.62, .58, .5))
    boards = material("Boards", (.36, .24, .15))
    paving = material("Paving", (.4, .41, .43))
    glass = material("Glass", (.75, .85, .9), .25)
    wood = material("Desk", (.3, .17, .09))

    room("Office", (0, 0, 0), (6, 5, 3))
    room("Yard", (0, -8, 0), (6, -THICK, 5))
    room("Gateway", (4, -8, 0), (6, -6, 5), part_of="Yard")
    box("Office_Floor", (0, 0, -.1), (6, 5, 0), boards)
    box("Office_Ceiling", (0, 0, 3), (6, 5, 3.1), plaster)
    box("Yard_Floor", (0, -8, -.1), (6, 0, 0), paving)
    middle = -THICK / 2
    # The wall between the rooms has a doorway and a window.
    wall("Front", (0, middle), (6, middle), 3, plaster, [(.8, 1.9, 0, 2.2), (3, 5, .9, 2.1)])
    window = box("Window", (3, middle - .01, .9), (5, middle + .01, 2.1), glass)
    window.obm.breakable = True
    wall("Back", (0, 5 + THICK / 2), (6, 5 + THICK / 2), 3, plaster)
    for name, x in (("West", -THICK / 2), ("East", 6 + THICK / 2)):
        wall(name, (x, 0), (x, 5), 3, plaster)
        wall(name + "_Yard", (x, -8), (x, 0), 2.5, plaster)
    wall("Gate", (0, -8 - THICK / 2), (6, -8 - THICK / 2), 2.5, plaster)
    desk = box("Desk", (3.2, 3.2, 0), (5, 4, .75), wood)
    desk.obm.nav_obstacle = True

    door = ops_create.spawn_entity("DOOR", "Office_Door", Vector((1.35, middle, 0)))
    door.dimensions = (1.1, .06, 2.2)

    ops_create.spawn_entity("START", "Start_47", Vector((1.4, -6.5, 0)), yaw_deg=180)
    target = ops_create.spawn_entity("TARGET", "Manager", Vector((4.1, 4.5, 0)), yaw_deg=0)
    target.obm.objective_title = "Kill the manager"
    guard = ops_create.spawn_entity("GUARD", "Night_Guard", Vector((4.6, -2, 0)), yaw_deg=90)
    ops_create.create_patrol_curve_for_actor(guard, [Vector(p) for p in ((4.6, -2, 0), (1, -2, 0), (1, -5, 0))])
    leave = ops_create.spawn_entity("EXIT", "Gate_Exit", Vector((5, -7.2, 0)))
    leave.obm.objective_title = "Leave through the gate"
    for name, at, power in (("Lamp_Office", (3, 2.5, 2.7), 60), ("Lamp_Yard", (3, -4, 4.2), 90)):
        lamp = ops_create.spawn_entity("LIGHT", name, Vector(at))
        lamp.data.energy = power

    map_floor("Front Office", 0)
    camera("office", (.5, 4.6, 1.8), (4, 0, 1))
    camera("yard", (5.6, -7.6, 1.8), (1.5, 0, 1.2))
    bpy.context.view_layer.update()
    external_wizard.generate_walkable_navmesh(bpy.context)


main()
