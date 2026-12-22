"""The scripted example with one of everything a save has to keep.

  python tools/port/level.py export tools/port/tests/save_world.py build/levels/save
  python tools/port/level.py run build/levels/save --lua tools/port/tests/save_world.lua --lua tools/port/tests/save_world.lua

save_world.lua uses it all, saves, changes everything and loads the save; the
second run compares.
"""
from pathlib import Path
import runpy

import bpy
from mathutils import Vector
from openblood_blender import external_wizard, ops_create

EXAMPLE = Path(__file__).resolve().parents[1] / "scene/examples/scripted_level/scene.py"
LUA = """
require("story").start(level)
level.define({on = {exit = function(_, ctx) SAVE.exit = ctx.exit end}})
-- For save_world.lua, which cannot see the locals of this file.
SAVE = {level = level, note = "", loads = 0}
level.keep("note", function() return {text = SAVE.note} end, function(kept)
  SAVE.note, SAVE.loads = kept.text, SAVE.loads + 1
  SAVE.door = level.door("Office_Door").opened
end)
function SAVE.state()
  local lift = editorSandbox.elevators[1].id
  local guard = places[updates[level.actor("Night_Guard")]]
  return {
    signals = signals.ready or 0, clock = routineClock, elapsed = sbElapsed, lamp = lightStates[level.object("Lamp_Switch").target],
    used = switches[level.object("Lamp_Switch").id] == true, presses = (hooks[level.object("Bell").id] or {}).presses,
    bodies = sbContainerBodies[level.object("Crate").id], floor = sbElevatorFloor[lift] or 1, riding = journeys[lift] ~= nil,
    guard = guard.kind, step = guard.save().index,
  }
end
"""
BELL = """
state.presses = (state.presses or 0) + 1
state.helper = print
"""


def spawn(role, name, at, **settings):
    obj = ops_create.spawn_entity(role, name, Vector(at))
    for key, value in settings.items():
        setattr(obj.obm, key, value)
    return obj


def chain(tree, *nodes):
    """Links an event to its actions, each given as (type, settings)."""
    last = None
    for kind, settings in nodes:
        node = tree.nodes.new(kind)
        for key, value in settings.items():
            setattr(node, key, value)
        if last:
            tree.links.new(last.outputs[0], node.inputs[0])
        last = node


def main():
    runpy.run_path(str(EXAMPLE))
    settings = bpy.context.scene.obm
    settings.level_title = "Save Test"
    settings.custom_lua = LUA

    spawn("PICKUP", "Lost_Coin", (2, -3, 0), pickup_custom_template="Item_Coin_01")
    spawn("DISGUISE", "Work_Clothes", (5.3, 1.2, 0), disguise_custom_outfit="Clothbundles!HMAS_DrugLabWorker_01")
    spawn("CONTAINER", "Crate", (5, 2.4, 0))
    lift = spawn("ELEVATOR", "Lift", (3, -5.5, 0), elevator_floor_height=1.2, lift_speed=.25)
    cab = bpy.data.objects.new("Cab_Floor", ops_create._make_box_mesh("Cab_Floor", 1.8, 1.8, .06))
    cab.data.materials.append(ops_create.get_or_make_material("Boards", (1, 1, 1, 1)))
    bpy.context.scene.collection.objects.link(cab)
    cab.parent = lift
    # 47 is in the second one when the game is saved: a load is no walking in.
    for name, at in (("Welcome", (1.4, -6.5, 0)), ("Below", (3, -5.5, 0))):
        spawn("TRIGGER", name, at, trigger_activation="enter", trigger_effect="message", trigger_message=name, trigger_once=False)
    spawn("TRIGGER", "Papers", (3, 1.2, 0), trigger_activation="enter", trigger_effect="required", trigger_message="Read the papers")
    lamp = spawn("LIGHT", "Desk_Lamp", (4, 3.6, 1.2), light_dynamic=True, light_on_start=False)
    spawn("SWITCH", "Lamp_Switch", (2.4, .1, 1.2), linked_target=lamp, switch_once=True)
    spawn("EXIT", "Side_Gate", (.4, -2.8, 0))
    bell = bpy.data.texts.new("Bell")
    bell.write(BELL)
    spawn("SWITCH", "Bell", (.2, 4.6, 1.2), switch_action="script", use_script=bell, switch_label="Ring")

    tree = bpy.data.node_groups.new("Mission", "OBM_MissionTree")
    bpy.context.scene.obm_mission = tree
    chain(tree, ("OBM_Event", dict(event="start")), ("OBM_Action", dict(kind="add", value="starts")),
          ("OBM_Action", dict(kind="wait", duration=1)), ("OBM_Action", dict(kind="add", value="early")),
          ("OBM_Action", dict(kind="wait", duration=20)), ("OBM_Action", dict(kind="add", value="late")))
    chain(tree, ("OBM_Event", dict(event="time", seconds=2)), ("OBM_Action", dict(kind="add", value="timed")))
    bpy.context.view_layer.update()
    external_wizard.generate_walkable_navmesh(bpy.context)


main()
