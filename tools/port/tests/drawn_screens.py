"""The scripted example with pages of its own in place of the game's screens.

  python tools/port/level.py export tools/port/tests/drawn_screens.py build/drawn/level
  python tools/port/level.py run build/drawn/level --briefing --lua tools/port/tests/screens.lua (x4)

front_end.lua goes through the game's own screens in the example itself.
"""
from pathlib import Path
import runpy

import bpy

EXAMPLE = Path(__file__).resolve().parents[1] / "scene/examples/scripted_level/scene.py"
LUA = """
require("story").start(level)
level.define({
  briefing = {
    native = false,
    title = "Night Shift",
    place = "A yard behind the docks, 21:40",
    pages = {
      {
        text = "The manager keeps a second set of books, and somebody would like them to stay closed.",
        camera = { from = { 60, 240, -640 }, to = { 160, 200, -560 }, at = { 420, 90, 0 }, seconds = 9 },
      },
      {
        title = "The Office",
        text = "The door is the only way in.",
        camera = { from = { 560, 230, 60 }, to = { 520, 230, 120 }, at = { 420, 90, 440 }, seconds = 9 },
      },
    },
  },
  results = { native = false },
})
"""

runpy.run_path(str(EXAMPLE))
bpy.context.scene.obm.custom_lua = LUA
