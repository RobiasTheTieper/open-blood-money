# Test a level

`tools/port/level.py` has four commands that find what is wrong with a level before a player does. They work from the exported mod folder and need the same things as the [other commands](command-line.md).

```
python tools/port/level.py check build/levels/my_level
python tools/port/level.py test build/levels/my_level --tests my-level/tests
python tools/port/level.py play build/levels/my_level
python tools/port/level.py report --open
```

`check` looks at the file, `test` plays the level by itself, and `report` shows what happened while you played. Run `check` first: it takes a minute, and a doorway that is too narrow makes half of the tests fail.

## check

Reads the level and loads it once in the game. It prints:

- **Places 47 cannot get to.** Floor of the navigation meshes that he does not reach on foot or with a lift from the start, with the spot where it gets too narrow for him. He needs 80 cm.
- **Doors** that he does not get through because they are too narrow or something stands behind them, and doors whose open leaves are in his way. A door that swings [to one side only](blender-addon.md) is tested on that side.
- **Rooms** without an opening to another room. Nobody sees into them.
- **Faces that are the wrong way round.** The game draws the faces of a level from both sides, but light falls on the front alone, so they come out black. Only faces whose back can be seen from the walkable floor count. In Blender, **Turn Wrong Faces** turns them.
- **Limits.** How much of each engine limit the level uses, and which are nearly used up.
- **What the game says** in its log about the level.

Places are given as Blender shows them, in metres. The command fails when it finds anything. `--ignore REGEX` leaves out findings that are meant to be so, such as a street behind a barrier, and `--parts places,faces` leaves out the game.

## test

Plays the level in games of their own, three at a time, and prints which failed and why. A test fails when a script raises an error, the game crashes or hangs, or the log has a warning about the mod or the world. Three tests are there for every level:

| | |
| --- | --- |
| `tour` | 47 walks through every room without being seen. It fails for a room that he does not get into, and names the place where he got stuck. Locked doors are opened for him. |
| `people` | Watches everybody for four minutes. It fails when somebody wants to go somewhere and stands still for more than 20 seconds, and tells what is in the way: a locked door, a person, or nothing that it can see. |
| `random_1` … | A player without a plan. He turns up in random places, uses whatever is offered, pushes people, shoots, and saves and loads between. `--random N` sets the number of these games and `--seed` the first one's. A seed plays the same choices again. |

Name tests to play only those, with `*` for anything: `level.py test my_level tour 'random_*'`. `--list` prints the names. Each test leaves its log and pictures in `build/level-tests/<level>/<test>`, or below `--out`.

### Tests of your own

`--tests` names a folder. Every Lua file in it is a test. Files whose names start with `_` hold what they share and run first in each. Tests run in the level as [`run`](command-line.md#run) does and have some helpers besides. This one plays an accident:

```lua
play.speed(4)
play.check(play.go(1240, 0, 860), "no way to the balcony")
play.speed(1)
play.check(play.act("LOOSEN THE BOLTS"), "nothing to loosen")
local victim = play.wait_until(function()
  local who = play.person("Director")
  return who and not who.alive and who
end, 120)
play.check(victim, "the chandelier missed the director")
play.shot("after")
play.done()
```

| Helper | |
| --- | --- |
| `play.go(x, y, z, options)` | Walks there as a player would: opens doors and goes round what is in the way. Returns `false` and the reason when he does not arrive. Options: `run`, `limit` in seconds (90), `near` in centimetres (45) and `stuck`, a function that runs whenever he stands still. |
| `play.act(what, seconds)` | Presses the button of an action the game offers, by its name or a part of its text, as soon as it appears. `false` when it does not within `seconds` (2). |
| `play.offer(what)`, `play.offers()` | An action on offer now, or all of them |
| `play.check(ok, ...)` | Notes a failure and goes on, so that one run finds them all |
| `play.done()` | Ends the test, and fails it if a check failed |
| `play.wait(seconds)`, `play.wait_until(fn, seconds)` | Wait in game time. The second returns what `fn` returned, or `nil` when the time is up. |
| `play.speed(scale)` | Makes the game run faster. 1 is normal. |
| `play.put(x, y, z, yaw)`, `play.look_at(x, y, z)` | Puts 47 somewhere, or turns him |
| `play.ghost(on)` | Nobody sees or hurts him |
| `play.scene(name, seconds)` | Waits for the scene of the `briefing`, the `level`, the `results` or the `newspaper`. `false` when it does not come within `seconds` (60). |
| `play.choose(text, seconds)`, `play.menu()` | Chooses the button of the open menu that has this text, `false` when there is none, and the name of that menu |
| `play.person(name)`, `play.room()`, `play.rooms()`, `play.here()`, `play.where()` | Somebody by name, the room 47 is in, all rooms, his place, and both as text |
| `play.shot(name, from, to, fov)` | A picture, from the game's camera or from a place of your own |
| `play.log(...)` | A line in the log. What people [notice](#why-did-they-notice-me) is logged too, unless `play.quiet` is set. |

`tests.json` in the same folder changes tests or adds more:

```json
{
  "chandelier": {"before": "SEED = 3", "expect": ["Director dead"], "timeout": 600},
  "after_a_load": {"files": ["steal.lua", "save.lua", "escape.lua"]},
  "one_hour": {"manual": true}
}
```

| Key | |
| --- | --- |
| `files` | The Lua files, one after another in one game. By default the one named like the test. A file can end by restarting the mission, finishing it or loading a save; the next goes on in the scene that follows. The level's Lua starts anew there. |
| `before` | Lua to run before the files, such as a value that they read |
| `expect` | Patterns that the log has to contain |
| `timeout` | Seconds for each file, 300 by default |
| `briefing` | `true` starts in the briefing, a scene before the level's, instead of in the level |
| `set`, `mod_set`, `with` | As the options of `run`, each a list |
| `prompts` | `"keyboard"` or `"pad"`: whose buttons the game shows |
| `size` | `[1920, 1080]` for a larger picture |
| `manual` | `true` plays it only when it is named |

## report

`level.py play` writes down the way you take and what happens on it. `report` makes a page of the last session: your way on a plan of every storey, coloured from early to late, with a mark wherever somebody noticed you, where you walked on the spot against something, and what else happened. Move the slider to follow yourself through the mission. The command also prints the main points:

```
The Last Lot: 24:10, mission complete, Specialist
Noticed 6 times:
    4 x trespassing, worst suspicious: Guard at 7:31 in Corridor
    2 x holding weapon, worst threatening: Porter at 15:02 in Loading Bay
Walked on the spot, perhaps against something in his way:
   14 s at 9:12 in Library, 32.3, 13.0, 5.0
Nothing happened for a long time:
  4:05 from 17:20, mostly in Kitchen, Yard
```

`--list` names the sessions and `--number 2` takes the one before the last. `--no-record` with `play` leaves the recording out.

The recorder also works in the ordinary game, in the campaign too: turn on **Record play** of the built-in [`play_recorder`](../builtin.md) mod. Its files are in the user folder under `mod_saves/openblood.play_recorder`. Everything stays on your computer; ask a player to send you the file or the page.

## Why did they notice me?

`level.py play my_level --show sight` draws what everybody sees while you play, and so does **Level view → Sight** in the [Workbench](../builtin.md#mod-workbench). Around each person and camera near you are the bounds of their sight, coloured by how tense they are. Above them stands the last thing they noticed, how seriously they take it and how long ago it was, such as `threatening: holding weapon  4 s ago`.

The reason is the game's own. Lua gets it from `obm.ai.noticed(ref)` and from the `noticed` [event](../lua.md), which a mission can use as well:

```lua
obm.on("noticed", function(who, what)
  if what.reason == "body" then obm.mission.say("Somebody call an ambulance!") end
end)
```

## campaign

```
python tools/port/level.py campaign
python tools/port/level.py campaign M05 M09 --random 120
```

For changes to the port itself. Starts every mission of the campaign, walks, takes a picture, saves five times and loads. `--random 120` adds a player without a plan for two minutes in each. The tutorial is left out because it only starts from the menu, and the last mission does not save.

## When the game crashes or hangs

All commands watch the game from outside. After a crash they print the kind of crash and, on Windows, the functions it happened in, also when the crash handler inside the game could not write its report. After 25 seconds without a frame they print where the game hangs. `crash.txt`, the log and the pictures are in the output folder.
