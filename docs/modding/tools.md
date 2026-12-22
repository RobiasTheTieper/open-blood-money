# Console, Testing and Hotkeys

The port's tools for writing and testing a mod: the F12 console, test runs from a working folder, the environment variables and command-line switches, the hotkeys, and the community contract files.

## Authoring from a terminal

Run the following from the repository root with Lua on the path or build the optional `obm-lua` target in your port build directory. Set `OBM_LUA` to select a standalone interpreter. The game embeds Lua 5.5. Use the same interpreter for mods that use its language features. The CLI works with `mise run obm-mod` or `python tools/port/obm_mod.py`.

```sh
mise run obm-mod new example.tour --template mission
mise run obm-mod validate example.tour
mise run obm-mod lint example.tour
mise run obm-mod run example.tour --frames 180
mise run obm-mod test example.tour
mise run obm-mod package example.tour -o tour.zip
mise run obm-mod inspect tour.zip
```

Run `python tools/port/obm_mod.py doctor port/builtin_mods --mods port/bundled_mods --mods port/mods/examples` to check a proposed set together. Each argument can name a directory of packages, a package or a ZIP. The command reports duplicate IDs, missing dependencies, cycles and declared conflicts. Shared asset paths are warnings because a later package can intentionally replace an asset. It never activates the packages.

Choose `basic`, `hud`, `mission`, `director` or `panel` when creating a project. The director template runs a branching encounter. The panel template saves widget state. New projects include LuaLS settings, VS Code tasks for linting, running and testing, and a debugpy launch configuration for the Python test host. Use the in-game debugger for Lua breakpoints. Validation checks the manifest, script syntax, required packages and declared files. Use `--mods path` to add another package root. Lint also checks direct SDK calls and literal file references. Packages are sorted and reproducible. Choose an unused destination outside the mod. Tests and local editor settings stay out of the archive.

The portable runner supplies a simulated player, frame clock and in-memory storage, and loads the same Lua helpers as the game. It runs `tests/*.lua` after simulated readiness, before stepping at 60 Hz. It only supplies a subset of engine calls. On a desktop build, add `--runtime build/openblood_mod_runtime_test` (use the corresponding `.exe` on Windows) to run the real bindings with temporary mod and user directories. That host has no rendered scene or player. Use a live scene to test rendering and world interaction. Both hosts execute trusted scripts.

### Generate settings

Keep the declarations in `settings.lua` in the mod root. Return an array of up to 32 entries using the [manifest fields](manifest.md). For example, a boolean switch takes a key, label and default.

```lua
return {
    { key = "show_timer", type = "bool", label = "Show timer", default = true },
}
```

Run `mise run obm-mod settings path/to/mod` to validate the declarations and replace the `settings` array in `mod.json`. Run it before packaging whenever the declarations change. The [shader example](../../port/mods/examples/shader_visions/settings.lua) uses a choice list.

## The F12 console

F12 in game opens the mod console, with or without mods. It has:

- Hot-Reload All Mods, which reloads at the start of the next frame (like `obm.reload()`), and the number of active mods and the scene.
- Lua Mods lists loaded packages and initialization errors. Reload reruns that package on the next frame, including after a failed load.
- Lua REPL: a line is run as `return <line>` if that compiles, otherwise as a statement, and the results are printed. The prompt has its own environment (mod id `@console`), separate from every mod's: it sees the `obm` API but not a mod's globals. The first line of each error, from the console or a mod, is listed here.
- Aim-to-Inspect & Contracts: casts a ray from the camera and shows the object it hits (name, ref, distance, position), with buttons to teleport 47 there, toggle the enforcer and ally marks of an actor, open a door, disable a camera, and add an actor to a contract draft; the draft can be saved as a contract and made active.

### Debug a task

1. Open **Debugger**. Choose **View source** on an error, or enter the package ID followed by the script path, such as `openblood.return_route/scripts/main.lua`.
2. Select an executable line and click **Break here**. Run the code again. A breakpoint captures the call stack and local variables.
3. Use **Into**, **Over**, **Out** or **Continue** in a managed task. Enter a scalar local name and its expected value for a conditional breakpoint, or select **Break on change in this file** to watch the local. Synchronous callbacks capture a snapshot by default. On desktop, enable **Pause synchronous callbacks in a modal dialog** to step without re-entering the engine.
4. Use **Remove** to clear a breakpoint. For missing values and argument errors, the panel includes checks to try.

**API explorer** searches generated signatures, argument types and descriptions. Select a result to see its help and edit the expression. Choose a namespace example from **Examples**, review the expression, then run it in the console environment. Some samples change live state. Try the vector example without a mission, or inspect the current player and competing resource owners in a loaded scene.

The **Flame graph** tab samples Lua call stacks while enabled. Width reflects instruction samples. Native work and time spent waiting are best checked with the callback timings. In Workbench, capture a **Resource growth** baseline, repeat an action, close it and inspect increases by mod and source line. A positive count can also represent an intentional long-lived resource. `obm.debug.retained(previous)` returns a fresh snapshot and the increases. `obm.debug.scopes("*")` lists individual cleanup scopes.

### Edit a scene in Workbench

Enable Workbench and load a mission. In **Placements**, choose a kind and use **Record here** or **Place at crosshair**. Select multiple placements to translate, rotate or duplicate them together. Enable **Drag axes and yaw in scene** and drag the colored tips or the yaw handle. Set the distance and angle increments for snapping. Choose **Draw points in game** to preview them. Test a patrol with a selected person and two to twelve patrol points. Object previews and trigger tests are temporary. Use **Save** for the scene or **Copy JSON** to reuse the placements in a mod.

In **Object tree**, select a writable property, enter its value as JSON and click **Apply**. **Undo** and **Redo** cover the last 64 edits in this session. Enable **Remember edits for this scene** before applying to store changes by object path. Manage saved values under **Persistent overrides**.

In **Runtime**, select **Conflicts only** to show layered overrides with competing owners. The active request has the highest priority, with the most recent request winning a tie. Inspect the value and source location before changing priority. Direct writes to game state are outside this list.

### Build and preview a mission

In Workbench, open **Mission editor**. Each encounter has objectives with a position, trigger radius and completion destination. Add an objective at the player, drag the marker and select the next encounter. Lines connect branches to their first destination. Choose **Save draft** to keep a per-scene copy, **Copy JSON** to export it, or **Test from start** to run a snapshot. Stop and restart the preview after editing. Entering a trigger completes its objective and follows its selected branch immediately.

- **Animation preview** uses the actor selected in **People**. Filter clip names, set looping, speed, blend duration and weight, then play. Weight can change during playback. Stop the clip to release the actor.
- **Physics inspector** uses the prop selected in **Object tree**. Inspect the world bounding box, velocity vector, mass, contact material and registered events. Attach a preview body to supported props or tether one to a fixed point. Release the spring and detach temporary bodies when finished.
- **Navigation** records start and end points, places removable obstacles and draws paths. Sample a 5 by 5 grid around the player to see which positions the pathfinder can reach from the start.
- **Level view** draws rooms, openings, the walkable floor and people over the game, as [`obm.dev.view`](api.md#obmdev) does. Use it to find out why a room is not drawn, why someone does not get somewhere, or [why they noticed 47](levels/testing.md#why-did-they-notice-me).
- **Lua variables** evaluates an expression in the selected mod. Expand nested tables or filter top-level keys. Continuous evaluation runs the expression every draw, so use read-only expressions. For local variables, pause in the debugger.
- **Resource dependencies** lists scope ownership, nested handles and competing effects. Active layers appear in green. Release a temporary override to see the previous winner return.

## Testing a mod

- Point the port at your working folder with `OPENBLOOD_MODS_DIR=<folder>`, so you can edit the mod in place. `OPENBLOOD_MODS_DIR=port/mods/examples` loads the examples.
- Enable mods for one run with `OPENBLOOD_ENABLE_MOD=id1,id2` and select a gamemode with `OPENBLOOD_GAMEMODE=<gamemode id>`, without changing `obm.config.json`. Add `OPENBLOOD_ONLY_MODS=1` to turn every other mod off for that run.
- Check syntax before starting the game. A `luac` for Lua 5.5 builds from `tools/third_party/port/lua-5.5.1/src`; `luac -p file.lua` reports syntax errors.
- In game, F6 reloads everything after an edit. F12 shows errors and runs Lua against the live scene. Try `obm.mods.reload("my.mod")` for a single package or `obm.debug.inspect(obm.debug.resources("my.mod"))` for its live counts and last error.
- The F10 or Shift+F1 debug overlay's **Mods** tab shows what each mod costs per frame: its Lua time (average, peak and a graph of the last 120 frames, with a breakdown by event and hook), the engine's calls into it, its live Lua memory, listeners, hooks, tasks, dropped events and errors (`docs/development/port/debug-ui.md`).
- For a standalone level, [`tools/port/level.py`](levels/command-line.md) loads it in a hidden window, runs your Lua tests, takes pictures from fixed views and reports script errors, crashes and hangs. `/lua` requests and tests can reach a mod's own environment with `obm.dev.env("mod.id")`.
- `--no-mods` starts without any user mod, to tell whether a problem comes from a mod.
- To change a built-in mod, copy `port/builtin_mods` and point `OPENBLOOD_BUILTIN_MODS_DIR` at the copy; F6 reloads it like any mod.
- `obm.log` and the errors also go to the SDL log, which the debug overlay's **Log** tab lists and `log.txt` in the user directory keeps. On Windows the game opens no terminal; start it with `--console` to have the log in one too.

## Environment variables and command line

| Variable or argument | Effect |
| --- | --- |
| `--no-mods`, `OPENBLOOD_NO_MODS=1` | Safe mode: no mods folder is scanned, no user mod runs or overrides files; the built-in mods still run |
| `OPENBLOOD_MODS_DIR=<folder>` | An extra folder searched for mods first |
| `OPENBLOOD_BUILTIN_MODS_DIR=<folder>` | Loads the built-in mods from this folder instead of the one beside the executable |
| `OPENBLOOD_BUNDLED_MODS_DIR=<folder>` | Loads the mods shipped for the MODS screen from this folder instead of the `bundled_mods` beside the executable |
| `--user-dir <folder>`, `OPENBLOOD_USER_DIR=<folder>` | Uses that folder as the user directory (`obm.config.json`, `*.obmprofile.json`, `mods/`, `contracts/`, `mod_saves/`, `crash.txt`, `log.txt`), so a test run leaves the player's own untouched. It is created if missing; falls back to the platform directory if not writable. |
| `--print-user-dir` | Prints the resolved user directory and exits |
| `OPENBLOOD_ENABLE_MOD=<id>[,<id>...]` | Enables these mods for this run |
| `OPENBLOOD_ONLY_MODS=1` | Turns every mod off for this run before `OPENBLOOD_ENABLE_MOD` and `OPENBLOOD_GAMEMODE` apply |
| `OPENBLOOD_GAMEMODE=<gamemode id>` | Enables the gamemode's mod and selects it for this run |
| `OPENBLOOD_CUSTOM_LEVEL=<level id>` | Makes that custom level the active one, until a selection in **Quick Play** replaces it |
| `--hidden-window` | Renders without showing a window, for tests |
| `OPENBLOOD_WORLD_ROOMS=1` | Logs every room of a standalone level with its batches and openings |
| `OPENBLOOD_ALLOW_NET=1` | Allows mod networking without the launcher toggle |
| `OPENBLOOD_LAUNCHER_SCREEN=<screen>` | Opens the launcher on `quick_start`, `contracts`, `mods`, `settings` or `bindings` |
| `OPENBLOOD_LAUNCHER_TAB=<tab>` | With `settings`, the settings tab to open |
| `OPENBLOOD_LAUNCHER_ROW=<n>` | With `settings` or `bindings`, the row of the tab to choose first (0 is the top), so a capture shows the rows further down, such as the mods' bindings |
| `OPENBLOOD_LAUNCHER_CAPTURE=<png>` | Draws the launcher into a PNG and quits |

## Hotkey map

Keys the port uses:

| Key | Use |
| --- | --- |
| F10 or Shift+F1 | Debug overlay. Bare F1 toggles the PC camera. |
| *(unbound)* | Quick save, quick load (bind under **Settings → Buttons**) |
| F6 | Reload mods |
| F8 | Photo mode (when enabled in settings; a binding of the built-in mod) |
| Tab | Randomiser dossier toggle (while Randomiser is active; a binding of the Randomiser mod) |
| Left Alt | Instinct (when enabled in settings; a binding of the built-in mod) |
| F11 | Window or fullscreen |
| F12 | Mod console |

Keys the game uses in the default PC layout: W, A, S, D, the arrow keys, Space, Left Ctrl, Left Shift, Left Alt, E, Return, Escape, P, M, R, G, B, C, Q, T, V, X, Z, I, 1 to 8, and the mouse. The original debug bindings also take K (free camera), Shift+F (fail the level) and Pause. Players can rebind the game's keys in the launcher, so a mod's key may still collide on some setups.

Keys free in the default setup: F2, F3, F4, F7, H, J, L, N, O, U, Y, 9, 0, Insert, Delete, Home, End, Page Up, Page Down, `[`, `]` and the keypad.

The example mods use these keys, each once:

| Key | Example | Use |
| --- | --- | --- |
| F2 | `speedrun_hud` | Reset the timer |
| F3 | `roulette` | Spin again |
| F4 | `midnight_remix` | Next colour grade |
| F7 | `ghost_race` | Save the run as the ghost if it is the fastest |
| F10 | `level_editor` | Open and close the editor. Use Shift+F1 for the debug overlay while testing this binding. |
| H | `enforcer_hacker` | Hack the nearest camera or door |
| Y | `enforcer_hacker` | Recruit the nearest actor as an ally |
| J | `blackout_weather` | Power breaker action |
| L | `blackout_weather` | Flashlight |
| O | `cinematic_camera` | Next camera mode |
| N | `tactical_gadgets` | Drop a banana trap |
| U | `tactical_gadgets` | Throw an EMP orb |
| 9 | `gadget_arsenal` | Concussion blast |
| 0 | `gadget_arsenal` | Sonic lure |
| `[` | `superhot_chaos` | Bullet time |
| `]` | `superhot_chaos` | Ragdoll the nearest actor |
| Insert | `shader_visions` | Next shader |
| End | `tactical_cones_lasers` | Blink to the aimed point |
| Home | `freelancer` | Contract board (in the Hideout) |

## Community contracts

Contracts are JSON files in `contracts/` of the user directory. Three starter contracts are written when the folder is empty.

```json
{
  "id": "suburban_phantom",
  "title": "The Suburban Phantom",
  "author": "ICA Contracts",
  "scene": "M05/M05_Main",
  "briefing": "Eliminate the jogger and the clown during the party.",
  "kill_method": "Any Method",
  "disguise": "Suit Only",
  "suit_only": true,
  "targets": ["Jogger", "Clown"]
}
```

When an active mod declares `"contracts": true`, the launcher's **Contracts** screen lists them and starts one in its scene with the contract tracker shown: a panel listing the targets, each ticked when an actor whose name contains that text is dead. The tracker does not end the mission. Contracts can also be made in the [F12 console](#the-f12-console) or with [`obm.contracts.save`](api.md#obmcontracts).

## Starting from the command line

Run `openbloodmoney --help` for launch options. Use `--mission`, `--difficulty` and `--loadout` for Quick Play, `--scene` for a scene, and `--mods-dir`, `--enable-mod` or `--only-mods` to select test mods.

`--contract ID` starts a contract, and `--profile NAME` selects a profile. Use `--play` to launch immediately or `--launcher` to open the menu. `--list-missions`, `--list-mods` and `--list-config` print available choices. `--reset-config` uses defaults for a run. `--fps` and `--fov` override the frame limit and field of view. `--disable-mod ID` and `--gamemode ID` select the mods and game mode for testing. `--console` shows the log in the terminal the game was started from, or in a new console window (Windows; elsewhere the log always goes to stderr).
