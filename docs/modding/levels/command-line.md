# Build and test a level from the command line

`tools/port/level.py` exports a level from Blender without opening it, photographs it, runs scripts in it and measures it. It starts the game in a throwaway user directory with a hidden window, so your profiles, saves and settings are not touched. Any Python 3.10 or newer runs it, including the one Blender ships.

```
python tools/port/level.py export my-level/scene.py build/levels/my_level
python tools/port/level.py shots build/levels/my_level
python tools/port/level.py run build/levels/my_level --lua my-level/check.lua
python tools/port/level.py play build/levels/my_level
```

The game's executable is found in `build/port` or in `OPENBLOOD_GAME`, Blender in its usual folders or in `OPENBLOOD_BLENDER`, and the game data in the launcher's settings. `--game`, `--blender` and `--data` override them.

## export

The source is a `.blend` file or a Python script that builds the scene with `bpy`. The [scripted level](../../../tools/port/scene/examples/scripted_level/scene.py) is a small complete example: two rooms, a window, a door, a guard with a patrol, a target, an exit, cameras and a hand-written part of the mission in `files/scripts/story.lua`. A script gets the add-on's own operators and properties, so everything the sidebar can do is there for it. `--save scene.blend` also writes the scene for a look in Blender, `--log build.txt` keeps everything Blender and the script print, and `--overlay folder` copies hand-written files over the result. Arguments after `--` reach the scene script.

An export replaces the earlier one in that folder. The game finds mods by their id, so do not keep two copies of a level side by side. Every camera in the scene becomes a view for `shots`.

## shots

Takes a picture from every camera and prints what each view costs: frame time, the port's own work, draw calls and vertices. `--rooms` adds two views of every room, `--only REGEX` limits them by name, `--views FILE` reads others from JSON, and `--hud` keeps the HUD. A view is `{"name", "at": [x, y, z], "to": [x, y, z], "fov": degrees}` in game units.

`--show all` draws the level's structure over the pictures: rooms, the openings between them, the walkable floor and people with their names. `--show rooms,openings` picks parts. The option also works with `run` and `play`. In the game, use **Level view** in the [Workbench](../builtin.md) or `obm.dev.view`.

A mission code in place of the folder photographs the campaign to compare with: `level.py shots M05`.

## run

Runs each `--lua` file inside the level as [`/lua`](../../development/port/debug-server.md) does, one after another in the same game. A file that raises an error fails the run. So do a level that does not load, a crash, and any warning or error in the log that names the mod or the world. The result, the log and the files that a script saves with `obm.dev.screenshot` go to `build/level-runs/<level>`, or to `--out`.

`obm.dev.env("mod.id")` returns a mod's own environment, so that a test can reach its modules:

```lua
local story = obm.dev.env("example.hotel").require("story")
local level = story.level
obm.world.set_pos(obm.player.get().ref, 135, 0, -110, 0)
obm.dev.press("E", 3)
obm.dev.wait_until(function() return level.door("Office_Door").opened end, 1200)
assert(level.door("Office_Door").opened, "the door did not open")
```

A file can restart the mission or load a save as its last step, and the next one goes on in the new scene. Globals of the test scripts stay.

When the game stands still for 25 seconds the run ends and, on Windows, prints the functions it hangs in. `python tools/port/hang_stack.py` does the same for a game you started yourself.

The [briefing](mission-script.md#briefing-and-results) is left out unless you pass `--briefing`. Other options: `--set display.frame_rate=60` for a setting, `--mod-set openblood.hud_style:style=Reprisal` for an option of a mod, `--with openblood.randomiser` for another mod, `--visible` for a window, and `--keep` to leave the game and its debug server running after the scripts.

## play

Opens the level in an ordinary window with its briefing, and lists the problems in its log when you quit. `--user-settings` takes your display, graphics and control settings.

## Tests that ship with the port

| | |
| --- | --- |
| `tools/port/scene/examples/scripted_level/check.lua` | Plays through the scripted level's story. |
| `tools/port/tests/screens.lua` | Briefing, pause menu, objectives, death, failure, newspaper and results. Run it four times in one go with `--briefing`. |
| `tools/port/tests/senses.lua` | Who sees 47 through walls, doors, glass and open windows, what surfaces are made of, and what breaks. |
| `tools/port/tests/save_world.py`, `save_world.lua` | A level with doors, a lift, routines and objectives, saved and loaded again. Run the script twice. |
| `tools/port/tests/playthrough.lua` | The same level as a player goes through it: picks up a pistol, shoots the target, changes clothes and leaves by the exit. |
| `tools/port/tests/stress_world.py`, `stress_world.lua` | A three-storey office building with 67 rooms, 42 doors and 60 people, for the limits and the frame time. |

Export the first three from `scripted_level/scene.py`. The other two Python files write their levels themselves.
