# Mission scripts

A level's mission is a Lua file in the level mod, `levels/<level id>/mission.lua`. The
port's Lua mod runtime runs it while the level is played, and a standard library,
`obm.mission.define`, turns a table of targets, exits, objectives and events into a
working mission. Standalone levels declare `world` and `mission` in [mod.json](packages.md). Use `WorldExit` for the standard exit action and omit `cutsequence`.

See [Level missions](../lua.md#level-missions) for the Lua runtime and [API reference](../api.md) for individual functions.

## Legacy scene example

The Contract (`tools/port/scene/specs/contract.json`, mission file
`tools/port/scene/levels/contract/mission.lua`):

```lua
obm.mission.define {
  targets = { "Don", "DonSon", "Broker" },
  exit = {
    objects = { "Exit" },                   -- the cloned PlaneExit with its Escape action
    message = "M01_ExitPlane",              -- what that action sends to the level control
    cutsequence = "Controllers!EscapeCut",  -- M01's escape; its end calls MissionCompleted
  },
  on = {
    target_killed = { text = "Target down: {killed} of {total}" },
    all_targets_killed = {
      sound = { file = "sounds/openblood_alarm.wav", at = "AlarmSpeaker", range = 3000 },
      warning = "Alarm! Get to the exit in the hall.",
    },
    enter_room = {
      { room = "Office", text = "Victor Kane's office." },
    },
  },
}
```

The Gallery Contract runs as follows.

1. When the level's scene loads, the three targets are found by name and registered with
   the level control (target numbers 1 to 3), and the exit's **Escape** action is hidden.
2. Each kill ticks off its objective (the OSD tick-off mark) and shows "Target down: n of 3".
3. The last kill shows the exit, plays the alarm at the `AlarmSpeaker` marker in the hall
   and shows the warning.
4. Using **Escape** completes objective 4 and starts the escape sequence; its end reaches
   the base mission's C++ level control, which calls `MissionCompleted`: MISSION
   ACCOMPLISHED, the statistics, the newspaper, save and continue.
5. If 47 dies, the engine fails the mission ("Agent 47 died.").

## How a level declares its mission

In `mod.json`, the level's entry names the file:

```json
"levels": [
  { "id": "contract", "title": "Contract", "base_scene": "M01/Contract_main",
    "briefing": "...", "mission": "levels/contract/mission.lua" }
]
```

The runtime loads the file when the active custom level has a `mission` and the scene
loading is its `base_scene`: with the scene's first script, before `scene_loaded`. It runs
in an environment of its own (globals fall back to the mod's), and everything it registers
is removed when the scene goes. A stock mission, or another level, never sees it: a stock
M01 played with the level active and its mod enabled runs exactly as without it (below).
For a test run without the launcher, `OPENBLOOD_CUSTOM_LEVEL=<level id>` makes the level
the active one.

`obm.mission.define` also works from an ordinary entry script; then give it `level` (a
level id) or `scene` (a scene's base name) so it acts only there.

## What the scene needs

The builder (`tools/port/scene/mission_script.py`) prepares the scene; a hand-built scene
needs the same:

| | Why |
| --- | --- |
| The level control's `ScriptC` runs `alllevels\levelcontrol`. | The shared base level control is in every disc module and has no mission logic (it relays light-switch messages to the actors). The base mission's own script (M01's registers Don and his son, hides and shows M01's exits, completes M01's objectives) would fight the Lua. A script must stay on the object: the exits' action messages are delivered to it, and that is where the Lua sees them. |
| `ScriptCModule` stays the base mission's (`M01`). | The port runs the base level’s built-in native scripts; the actors' scripts (`alllevels\guard`, `civilian`) come from it. No module is shipped. |
| The targets are actors whose script gives them `characterType` 3 (target). | `ZHM3LevelControl::CharacterKilled` counts a target by its character type: the debriefing's kills and the rating. |
| Each exit is an object with a `ZAction` (M01's `PlaneExit`) whose message goes to the level control. | The library hides and shows it (`ActionHide`, `ActionShow`) and listens for its message. |
| An escape sequence (M01's `EscapeCut`, a `ZVideoPlayer`) whose end message goes to the level control, or none. | Its `CutSequence_End` reaches the C++ level control (`ZHM3LevelControlM01::Command`), which calls `MissionCompleted`. Without one, the library calls `obm.mission.complete()` itself. |
| Objective and briefing entries in the scene LOC under the scene code. | Targets come first, then extra tasks, the exit and optional entries. Set `exit.objective` when extra tasks move the exit past its default index. Lua can update an existing objective’s text. |
| Event sounds as WAV files in the mod, and named marker objects where they play. | `obm.audio` plays mod files; a marker gives a position the Lua names. Sounds that loop from an emitter in a room stay in the scene's `.SND`/`.WAV` as before. |

## `obm.mission.define(def)`

Use `local ok, reason = obm.mission.validate(def)` to check target entries, objective slots, exit options and optional objective types without starting the mission. Pass `true` as the second argument once the scene exists to also resolve actors. Missing or duplicate actors fail before level control receives any target. The mission repeats these checks at startup.

`mission.state` begins as `"idle"` and changes to `"active"` after validation. An exit transitions through `"exiting"`, ignoring recursive attempts. An error in the exit action or a rejected cut sequence send permits another attempt. The runtime cannot undo an action’s side effects, so make retries safe. A running escape sequence leaves the state `"escaped"` until the outcome. After `"complete"` or `"failed"`, subsequent outcomes, kills and frame updates are ignored.

| Field | Meaning |
| --- | --- |
| `targets` | Up to 8 entries: an actor's name, or `{ name, actor, objective, on_killed }`. `name` is the name `obm.world.actors()` reports (an actor called `Ground` takes its group's name, so the actor of `ROOT\Level\Don\Ground` is `Don`); `actor` a different name or a scene path; `objective` the objective it completes (default: its position in the list). Several targets may share an objective, which completes when the last of them dies. The first 6 are registered with the level control (`Silevelcontrol__Settargetnum`), which keeps the weapon each was killed with for the debriefing. |
| `exit` | `{ objects, message, cutsequence, cutsequence_message, objective, show, at, radius }`, or `false` for a mission that completes when the last target dies. `objects`: the exits (names or paths), hidden at the start and shown when the last target dies (`show = "always"` shows them at once, `"never"` leaves them alone: hide them in `start` with `mission:send_exits("ActionHide")`, or their actions are offered from the first second and do nothing, and call `mission:show_exits()` when they open). To close one of several, send it `"ActionHide"`: `obm.scripts.send(obm.mission.object("Exit_Roof"), "ActionHide")`. `message`: the message the exits' actions send (defaults to `WorldExit` and `M01_ExitPlane`; a list is allowed). `cutsequence`: the escape sequence to start (with `cutsequence_message`, default `CutSequence_StartScene2`); without it, using the exit completes the mission at once. `objective`: the exit's objective (default: the highest target objective + 1). `at` and `radius` (default 150): an object; once the exits are shown, 47 coming within `radius` of it in 3D (including height) counts as using the exit, for an exit without an action. |
| `optional` | Optional objectives, checked when 47 uses the exit: a list of `{ type = "no_bodies_found" }`, `{ type = "no_witnesses" }`, `{ type = "suit_only" }` or `{ check = function(mission) ... end }`, each with `objective` (default: the exit objective + its position). |
| `objectives` | What the briefing, the objectives page and the results say for each objective, by number: `{ [1] = "Eliminate the director", [2] = "Leave" }`. A target, the exit and an optional objective can also have a `text` of their own. Without either, the text comes from the target's name. |
| `briefing` | Pages shown before the mission starts. See [Briefing and results](#briefing-and-results). |
| `results` | What the results screen of a standalone level adds, or `false` for no results. |
| `fail` | `{ protect = { names }, time_limit = seconds, reason = locale key }`: the mission fails when a protected actor dies or the time runs out. 47's death fails it through the engine as always. |
| `on` | Events, below. |
| `level`, `scene` | Only act while this custom level, or this scene (base name), is played. A level's own mission file does not need them. |

### Events

| Event | When | Context fields |
| --- | --- | --- |
| `start` | the scene has loaded, the briefing is over and the mission has started. Not after loading a save. | |
| `resume` | a save of this mission was loaded, in place of `start`. The mission's progress is back already. | |
| `target_killed` | a target dies (after its objective is ticked off) | `name`, `index`, `killed`, `total`, `remaining` |
| a target's `on_killed` | that target dies | the same |
| `all_targets_killed` | the last target dies (after the exits are shown) | the same |
| `actor_killed` | an actor that is neither a target nor protected dies | `name`, `ref` |
| `protected_killed` | a protected actor dies (then the mission fails) | `name` |
| `enter_room` | a list of `{ room, once = true, ... }`: 47 enters that room (checked four times a second; `once = false` repeats) | `room` |
| `time` | a list of `{ at = seconds, ... }`: that long after the start | `time` |
| `body_found` | the level control counts another body found | `bodies` |
| `exit` | 47 uses an exit, before the escape starts | `exit` (its name in `exit.objects`), `source` |
| `complete`, `failed` | the level control ends the mission | `reason` |

### Actions

An event's value is an action table, a list of them, or a function `function(mission, ctx)`.

| Key | Action |
| --- | --- |
| `text`, `warning` | an OSD info or warning line; `{name}`-style fields are filled from the context |
| `subtitle`, `seconds` | a subtitle for `seconds` (default 4) |
| `sound` | a WAV path (relative to the mission file's folder, then to the mod), or `{ file, at = object, pos = {x, y, z}, range = 2500, volume = 1, loop = false }` (3D when `at` or `pos` is given, default volume 1.0 in 3D and 0.85 in 2D), or `{ scene = Sound index of the scene's .SND, at = object }` (the engine's own sound). The default volume is 1 for a positional sound and 0.85 for a 2D sound. |
| `objective` | complete that objective |
| `send` | `{ to = object, msg = "MessageName" }` or a list of them |
| `run` | a function `function(mission, ctx)` |
| `fail` | `true` or a locale key: fail the mission |
| `complete` | complete the mission |

### The mission object

`define` returns the mission. Its fields: `targets` (each `{ name, ref, objective, dead }`),
`exits`, `exit_objective`, `time`, `escaped`, `ended`, `briefing` (true while the briefing
keeps it waiting), `reason` (why it ended) and `data` (below). Its methods:
`mission:complete_objective(n)`, `mission:complete()`, `mission:fail([reason])`,
`mission:show_exits()`, `mission:remaining()`.

### Saves

Players can save in a standalone level as in the campaign. The mission keeps its own
progress: targets, objectives, exits, time and the events that have happened. It is in place
when `on.resume` runs. `mission.data` is a table for your own values, which starts empty and
comes back with the save. It takes strings, numbers, booleans and tables of them, and people
and objects by name, since their refs change.

A script without a mission object keeps values with
[`obm.save.keep(key, save, load)`](../api.md#obmcheats-obmsave-obmmovies), and `obm.save.loading()` tells it that
the scene starts from a save. The missions that the Blender add-on writes also keep their
doors, lifts, switches, routines and event chains.

### Briefing and results

```lua
obm.mission.define {
  targets = { { name = "Director", text = "Eliminate the director" } },
  exit = { objects = { "Exit" }, text = "Leave by the service door" },
  briefing = {
    title = "Late Checkout",
    place = "Hotel Oriole, 23:10",
    pages = {
      { text = "The director is in the bar.\n\nHe goes upstairs at midnight.",
        camera = { from = { 0, 300, -900 }, to = { 0, 260, -700 }, at = "BarCounter", seconds = 9 } },
      { title = "The Suite", image = "suite.png", voice = "suite.wav", text = "It has one door." },
    },
  },
  results = {
    newspaper = function(result)
      return {
        name = "The Morning Oriole", date = "Tuesday", price = "10 cents",
        headline = result.stats.witnesses == 0 and "Hotel director found dead" or "Gunman in hotel bar",
        text = "Police were called to the Hotel Oriole last night.\n\nGuests heard nothing.",
      }
    end,
  },
}
```

**Briefing.** The scene loads behind the first page and stands still until the player has read or skipped the pages. Then the mission starts and its clock with it. A page has `text`, where an empty line starts a paragraph, and optionally a `title`, a PNG `image`, a `voice` (WAV) and `seconds` after which it turns by itself. `camera` shows the level behind the text, from `from` towards `at`, moving to `to` and `at_to` over `seconds`. A place is `{ x, y, z }`, a marker's name or a ref. `music` beside `pages` names a WAV that repeats until the last page closes. The last page lists the objectives. Restarting the mission or loading a save leaves the briefing out.

**During the mission.** The game's Briefing button opens the same pages again, or the list of objectives in a level without a briefing.

**Results.** When the mission ends, the screen shows the reason for a failure, the rating, statistics and objectives. After a success the player continues to the launcher or plays again, after a failure they load their last save, restart or quit. `results` adds a `newspaper` (`name`, `date`, `price`, `headline`, `subhead`, `text`, `image`, `caption`), shown first after a success, a line of `text`, a background `image`, a `title`, and the `delay` before the screen opens. `text` and `newspaper` can be functions of the result, whose fields are `complete`, `reason`, `rating`, `time`, `stats`, `targets`, `targets_killed` and `objectives`. `on_close(choice, result)` runs with `"leave"`, `"restart"` or `"load"`, and returning `false` keeps the default from happening, for an ending of your own. The launcher returns unless the script keeps the level open with `obm.mission.stay`.

Files are looked up beside the mission file and then in the mod. `obm.mission.briefing(def, done)` and `obm.mission.results(def, mission)` show the same screens at any other moment, and `obm.mission.screen_open()` tells whether one is open.

### Custom Lua in a Blender level

A level from the [Blender add-on](blender-addon.md) has a generated `mission.lua`. Put your own part in a Lua module and call it from **Custom Lua Snippet**. Set **Mod Files** to a folder with `scripts/story.lua`, which is copied into every export, and the snippet to `require("story").start(level)`. `level` finds things by the names they have in Blender:

| Function | |
| --- | --- |
| `level.define(fields)` | Adds `briefing`, `results`, `objectives`, `optional`, `fail` and `on` to the generated mission. Handlers in `on` run after the level's own. |
| `level.on_use(name, fn)` | `fn(item, player, action, state)` when 47 uses a door, switch, container, lift or other gadget. Return `false` to prevent what it does. |
| `level.door(name [, action [, actor]])` | `"open"`, `"close"`, `"toggle"`, `"lock"` or `"unlock"`. Without an action: `locked`, `opened` and `ref`. |
| `level.lift(name [, floor])`, `level.on_arrive(name, fn)` | Sends a lift to a floor, and `fn(floor, ridden)` when it gets there. |
| `level.camera(name, on)` | Switches a security camera. |
| `level.pane(name [, "break"])` | A breakable object's `ref` and whether it is `broken`. |
| `level.actor(name)` | A person's ref. |
| `level.routine(name, steps [, loop])`, `level.patrol(name, points [, mode [, run]])`, `level.stop(name)` | Gives a person something else to do. |
| `level.signal(name)`, `level.signals(name)` | Starts routines that await this signal, and counts it. |
| `level.keep(key, save, load)` | Keeps your own value in saves. |
| `level.object(name)` | The gadget's `id`, `name`, position and `yaw`. |
| `level.mission()` | The mission object, once it has started. |

Call `define`, `on_use`, `on_arrive` and `keep` while the script loads. The [scripted level](../../../tools/port/scene/examples/scripted_level/files/scripts/story.lua) uses most of these, and [level.py](command-line.md) tests such a script without playing.

### Helpers

`obm.mission.actor(name)`, `obm.mission.object(name)`, `obm.mission.play(sound)`,
`obm.mission.say(text, kind, seconds)` and `obm.mission.dir()` (the mission file's folder)
are the library's own helpers, for missions that do more than `define` covers. Everything
the library does goes through the public API, so a mission can always do it by hand:
`obm.on`, `obm.scripts.on_message`, `obm.scripts.send`, `obm.mission.complete_objective`,
`obm.mission.complete`, `obm.mission.fail`, `obm.world.ref`, `obm.audio.play_3d` and
`obm.api.<Interface>` (any script interface with integer, float and string arguments, such
as `obm.api.Silevelcontrol__Settargetnum(ref, 1)`).

Every step logs a `[mod:<id>] mission: ...` line, which is the first place to look.

## Limits the engine sets

- **6 objectives** in all. Targets, the exit and optional objectives share slots 1–6.
  The briefing has six text and path entries. Assign shared objectives when necessary.
- **6 target slots** in `ZHM3LevelControl` (`m_arTargets`): targets 7 and 8 work and count
  as kills, but the debriefing does not record their weapons.
- The level control is the base mission's C++ class. M01's (`ZHM3LevelControlM01`) starts
  M01's music for objectives 1 and 2 and calls `MissionCompleted` at the end of the escape.
- Text the menus show comes from the `.LOC`; Lua can change an objective's text at run time
  (`obm.mission.set_objective_text`) and add them with `obm.mission.add_objective` within the same limit.

## Building a level with a Lua mission

The scene builder takes the mission file in the spec's `mission`:

```json
"mission": {
  "level_control": "ROOT\\M01/M01_CHARACTERS.zip\\Controllers!Levelcontroller",
  "lua": "tools/port/scene/levels/contract/mission.lua",
  "targets": [ { "actor": "@Don", "text": { "who": "...", "objective": "..." } }, ... ],
  "exit_objective": { ... }, "optional": [ { "text": { ... } } ],
  "text": { ... }, "sounds": [ ... ]
}
```

`mission.py` hands such a spec to `mission_script.py`, which:

1. sets the level control's `ScriptC` to `alllevels\levelcontrol` and leaves `ScriptCModule` alone;
2. copies the file to `levels/<level id>/mission.lua` and adds `"mission"` to the level's `mod.json` entry;
3. puts sounds with `emitters` into the scene's `.SND`/`.WHD`/`.WAV` (they loop from their
   emitter, as before) and writes every other sound to `levels/<level id>/sounds/<name>.wav`;
   an `at` position adds a marker object named `source_name` (default `<name>_Source`) in the
   room there;
4. writes the objectives, target pages, briefing, location and hints into the `.LOC`.

`python -I tools/port/scene/build_scene.py tools/port/scene/specs/contract.json --out <mods>/contract`
takes about 3 seconds and needs no WSL, Docker or PS2 compiler. Two builds give the same
bytes. The mod holds no script module.

Set `mission.script` in `level.json` to `mission.lua`. The builder supplies `mission.lua` to the scene spec and writes the resulting mission path in the built mod’s manifest.

### The compiled script (retired)

Until 24 November 2026 a level could instead run a level script written with the script
SDK and compiled with ee-gcc into a copy of M01's module (`mission.script` in a spec). The
port now runs the scene scripts as native code built from `src/scripts` and loads no
script module from a mod, so that route is gone: `mission.py` refuses a spec with
`mission.script`, and the C file was removed. Level logic is Lua.


## What the C++ builder (phase C) must reproduce

The Python builder stays the reference. For a level with a Lua mission, the C++ builder must:

- set the level control's `ScriptC` to `alllevels\levelcontrol` with no imports, and leave
  `ScriptCModule` as the base's;
- write the objectives as `T` (targets), extra tasks (`R`, `O`, `P`), `E` (exit), `O` (optional) in that order, and the
  rest of the text, as `mission.apply_text` does;
- put emitter sounds into the `.SND`/`.WHD`/`.WAV` (`snd.add_sound`) and add a named marker
  `ZSTDOBJ` in the room for each positioned event sound;
- write no script module. The mission file and the event WAVs stay in the mod; the port reads
  them from there, so the cache needs only the scene files.
