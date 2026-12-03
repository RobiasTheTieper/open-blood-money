# Built-in mods

The port ships mods of its own in a `builtin_mods/` folder: beside the executable on Linux and Windows, in `OpenBloodMoney.app/Contents/Resources/` on macOS, and in `port/builtin_mods/` for a build run from the source tree. `OPENBLOOD_BUILTIN_MODS_DIR` names another folder.

| Folder | Id | What it does | Setting / activation |
| --- | --- | --- | --- |
| `rating` | `openblood.rating` | The live rating band at the top centre, with its reasons | Configuration keys `show` and `details` under `mods.configs.openblood.rating` |
| `cheats` | `openblood.cheats` | The PC version's cheat menu as a **Cheats** tab of the F10 or Shift+F1 overlay, opened by the game's own cheat-menu key (C) | Press C during play |
| `photo_mode` | `openblood.photo_mode` | Pauses, hides the OSD and flies the camera | PHOTO MODE (Gameplay); binding PHOTO MODE (F8) |
| `instinct` | `openblood.instinct` | Reprisal's Instinct: time slows to 0.7, the picture fades grey over half a second, the music and the highs of the sound drop, and within 10 m targets (and VIPs) show red, guards dark grey with a light outline, and usable objects and climbable windows and drainpipes pale gold | INSTINCT (Gameplay); binding INSTINCT (HOLD) (Left Alt, touchpad) |
| `aim_slowdown` | `openblood.aim_slowdown` | Select slowdown, auto aim or unassisted aim | Controls, `enabled` and `mode` |
| `interaction` | `openblood.interaction` | Highlights the object the prompt is for in white, as Reprisal does, and marks the preferred interaction | Gameplay, `outline` and `reticle` |
| `reprisal_aim` | `openblood.reprisal_aim` | Modern controller layout, shoulder camera, aim assist (Off, Auto aim, Lock-on) and controller gyro input | Controls, `modern`, `shoulder`, `aim_assist` and `gyro` |
| `reprisal_weapons` | `openblood.reprisal_weapons` | Manual reload, inventory on empty, simplified strangle, the scaled last stand and Reprisal handling | Gameplay, `manual_reload`, `hot_swap`, `simple_wire`, `last_stand` and `handling` |
| `reprisal_graphics` | `openblood.reprisal_graphics` | Reprisal's Show Blood, Colour Correction and PIP Cam switches | Graphics, `show_blood`, `colour_correction` and `pip_cam` (all on by default) |
| `hud_style` | `openblood.hud_style` | Alternative in-game HUD styles: **Reprisal** (minimap ring with tension and health arcs, alert banners, the compass and bars without the minimap, and rating beside the map) and **World of Assassination** (minimalist circular blueprint radar, enforcer halos, 3-state crossed-pistols Silent Assassin indicator, stacked status pills, dynamic injured-only health bar and weapon/ammo panel) | HUD STYLE (`Original`, `Reprisal`, `World of Assassination`), which applies the chosen game's defaults to the other Reprisal settings, and style-specific toggles (Gameplay, HUD) |
| `randomiser` | `openblood.randomiser` | [The Randomiser](randomiser.md) gamemode: randomised targets, kill conditions, complications, starts, exits, loadouts, items and guard weapons from shareable seed codes | Gamemode selector (`RANDOMISER` on Quick Play or MODS); bindings `RANDOMISER DOSSIER` (Tab) and `RANDOMISER BRIEFING` (F7) |

They differ from user mods in these ways:

- They are not listed on the MODS screen and cannot be enabled, disabled or reordered there. They load before every user mod.
- Their settings (`tab` in the manifest) appear on the launcher's Settings tabs like the port's own, and their bindings on the Buttons tab.
- A built-in feature mod is active while its `toggle` setting is on (a bool that is true, or a choice whose index is greater than `0`, such as `HUD STYLE` set to `Reprisal` or `World of Assassination`), also in safe mode. With the toggle off the mod is not loaded at all, and its other settings are shown greyed out (or hidden if gated with `"requires": "key=Value"`).
- A built-in mod's choice setting may give `"presets"`: for each choice, the values it sets in other built-in mods (`{ "Reprisal": { "openblood.instinct": { "enabled": true } } }`). Picking that choice in the launcher applies them once; the player can change each afterwards. `HUD STYLE` uses this: `Original` turns the Reprisal controls, aiming, Instinct, interaction highlight and weapon handling off, and `Reprisal` sets them as Reprisal has them (modern layout, shoulder aim, Lock-on, Instinct, white prompt highlight, hot-swap, simplified strangle, scaled last stand and Reprisal handling on, manual reload off). User mods' presets are ignored.
- A built-in gamemode mod (one with a `gamemode` block, such as `randomiser`) is always available in the Gamemode selector beside Campaign on Quick Play and MODS, and loads only while selected as the active gamemode (never in Campaign or safe mode). Its settings appear on Quick Play and on the MODS screen while it is selected.
- Their settings and bindings are stored under `mods.configs.<mod id>` in `obm.config.json` and can be overridden with `--set` or `OPENBLOOD_SETTINGS` (for example `OPENBLOOD_SETTINGS="mods.configs.openblood.photo_mode.enabled=true;mods.configs.openblood.instinct._bindings.instinct.key=K"`).
