"""The scripted example with the new animations of examples/animations in it.

  python tools/port/level.py export tools/port/tests/animated_level.py build/levels/animated
  python tools/port/level.py run build/levels/animated --lua tools/port/tests/animated_level.lua --lua tools/port/tests/animated_level.lua

animated_level.lua plays them on 47 and the guard, saves and loads; the second
run goes on from there. Blender needs a Steam installation or a PS2 disc image.
"""
from pathlib import Path
import runpy

import bpy

EXAMPLES = Path(__file__).resolve().parents[1] / "scene/examples"
runpy.run_path(str(EXAMPLES / "scripted_level/scene.py"))
runpy.run_path(str(EXAMPLES / "animations/gestures.py"))
settings = bpy.context.scene.obm
settings.level_title, settings.mod_id = "Animation Test", "openblood.animation_test"
