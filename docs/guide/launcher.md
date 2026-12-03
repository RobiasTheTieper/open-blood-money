# Launcher and settings

Started without a game path argument, `openbloodmoney` opens a launcher. Started with one (`openbloodmoney "Hitman Blood Money" [Option=Value ...]`), it skips the launcher and goes straight into the game, as the test scripts expect; the saved display and control settings still apply.

Use the arrow keys, D-pad or left stick to move between rows. Left and Right change a value, Enter or the bottom face button selects it, and Escape or the right face button goes back. You can also click a row or tap it on a touch screen.

## Main menu
- **Play** starts the game from the configured PC installation and keeps the launcher window and GPU device. When no usable installation is configured yet, the row reads **Select PC ZIP** and opens the ZIP picker. Desktop users can also select an extracted installation folder in **Settings → Files**.
- **Quick Play** is one page: **Mission** and **Difficulty** (change them with Left and Right), **Start mission**, then the loadout: **Gamemode** when available (including the built-in **Randomiser**), **Silverballer**, **Second weapon**, the upgrades of each weapon taken (listed once the weapon is chosen) and the **Extra weapon** and the expandable **Equipment** list. Required parts are fitted automatically, incompatible choices replace one another, and upgrades are free and default to off. Quick Play starts with A Vintage Year. Choose **Play** to start the campaign tutorial, Death of a Showman. Requiem has a fixed loadout. **Loadout** picks one of three saved slots: every change is kept in the chosen slot (`launcher.loadouts` in `obm.config.json`), and choosing another slot swaps the whole loadout; the page also opens on the mission and difficulty chosen last. P (Start on a pad) starts the mission from any row; the mission card shows the mission, difficulty and loadout. Help for the selected row appears below the controls.
- **Contracts** appears when a mod declares `"contracts": true`. It lists the community contracts in `contracts/` of the user directory and starts one in its scene with the contract tracker shown ([Console, Testing and Hotkeys](../modding/tools.md#community-contracts)).
- **Mods** enables and disables installed mods. Reorder them with Q/E or the shoulder buttons. **Active gamemode** appears when several are available. With `--no-mods` the row reads **Mods (Safe)**.
- **Settings** is one page with six tabs, changed with Q and E, Page Up and Page Down, the shoulder buttons or a click:
  - **Display**: window mode, window size or fullscreen resolution, render resolution (Native draws at the window's own resolution; 2× to 4× draw larger and scale down for smoother edges), frame rate, vertical sync, scaling, draw distance (1× to 8×, scenery detail, fog and grass within rooms the mission already makes visible), texture filtering (R resets settings). The launcher and game use the selected window size or fullscreen resolution. Changes to the window mode and size take effect in the launcher. F11 switches between windowed and borderless fullscreen in game. See [Resolution and widescreen](resolution-and-widescreen.md) and [Frame rate](frame-rate.md).
  - **Graphics** sets brightness, field of view, anti-aliasing, ambient occlusion, mipmaps, bloom precision and per-pixel lighting. **Gameplay** includes Fast loads, Skip intros, High-resolution cutscenes, Photo mode, Instinct, and **HUD style** (Original, Reprisal, or World of Assassination) with its style-specific options. Put replacement PC movies in `Movies/4K` inside the user directory, with the original movie’s basename and a `.bik` or `.mpg` extension. The game falls back to the stock movie when the replacement cannot be opened.
  - **Controls**: mouse sensitivity, stick dead zone, independent vertical look inversion for each, slow aim over targets, the controller button icons and a reset.
  - **Buttons**: one row per control, named by what it does in play, with its key, alternate key and controller button (named for the pad family Button icons gives) under pinned column heads. Left and Right choose the cell, Enter (or a click on it) waits for the new input for five seconds, and Delete or the top face button (Triangle or Y) clears it. Assigning an input to a new action clears its previous assignment. Under the game's controls come the bindings of the built-in mods and of every active mod (`"bindings"` in its manifest), each mod under its name; **Reset controls** restores theirs too.
  - **Files** selects the PC installation (ZIP archive or desktop folder), a desktop texture pack folder, and the save and settings directories. See [Game files and storage](#game-files-and-storage).
  - On Android and iOS, **Display** shows the native fullscreen resolution. The VSync toggle appears when the graphics driver offers another presentation mode. **Controls** and **Buttons** show mouse and keyboard options when those peripherals are connected.
- **Quit** closes the launcher.

In the game’s pause and mission-failed menus, **QUIT GAME** returns to the title screen. **QUIT TO LAUNCHER** returns to Open Blood Money’s launcher, where you can choose **Play** again. The title and profile menus also offer **QUIT TO LAUNCHER** alongside **EXIT GAME**, which closes the app.

The launcher uses Inter, a pale background and a crimson selection bar. The in-game HUD uses Barlow.

## Game files and storage

In **Settings → Files**, choose a ZIP of your Steam or retail Hitman: Blood Money PC installation (**Browse PC ZIP**). The ZIP can contain the install files directly or inside one top-level folder, and must include `Scenes/HitmanBloodMoney.zip`. On desktop, **Browse PC folder** also accepts an installed directory directly. Open Blood Money indexes the ZIP and caches the files it reads under `pc-zip-cache/` in the user directory (or in the app's cache directory on Android so backups skip it). You can delete that cache while Open Blood Money is closed.

**Save directory** changes where Open Blood Money looks for profiles and saved games. Existing saves stay in their current directory. **Settings directory** copies the current `obm.config.json` to the selected location and remembers it for the next launch. Both fields accept absolute paths or paths relative to the default user directory. Clear either field to restore its default. The `--config` startup option and `OPENBLOOD_CONFIG` environment variable override the Settings directory field.

The Android APK is signed with the project's release key and the iOS IPA is unsigned; neither contains game data. iOS imports the selected game ZIP into its Documents folder (visible in Files), stores its path relative to Documents so it survives app updates, and deletes the previous import when you pick a new file. Android opens the selected file through the system picker. On Android and iOS, on-screen touch controls can be set to Auto, On or Off. Auto hides them after keyboard or mouse input or when a controller connects; opacity, button size, camera look sensitivity, look inversion, floating stick, left-side fire button and haptics can be adjusted under **Settings → Controls**.

**Touch layout.** In **Settings → Controls**, **Left-handed layout** moves the movement stick to the right. **Virtual look stick** keeps the camera turning while you hold your thumb off-centre. Open **Edit touch layout**, drag a button into position, and select **Done**. The **Position button** selector and its horizontal and vertical offsets also let you fine-tune controls.

With the Reprisal HUD selected, the touch controls follow Reprisal: the buttons beside the stick appear only when they apply (the current action, with an icon for it, and Drop), Holster sits at the lower right, and the fire button shows a fist, a cartridge or a syringe for what 47 holds. Tap the right half of the screen to perform the current action or pick-up, tap the weapon panel to holster or unholster (hold it for the inventory), and swipe or tap with three fingers to pause. Scopes show 5X and 2X. In the editor, **◀ ▶** switch between layout presets, **+** adds one, **≡** shows or hides the control tray and the bin deletes the current preset (it resets **Default**). Tap a control to give it its own scale (50–200%), opacity (10–100%) and position nudges, and double-tap it in the tray to hide or restore it. The presets are saved in `obm.config.json` as `controls.touch_presets` and `controls.touch_preset`.

**Shared saves on iOS.** Under **Settings → Files → Shared save folder**, pick a folder in iCloud Drive. Select that same folder on each device. OBM reads and writes profiles there, including campaign progress, numbered saves and quicksaves. To start with an existing profile, copy its `*.obmprofile.json` file from OBM’s Documents into the shared folder using Files. Copy `mod_saves/` too if you use separate gamemode profiles. Allow Files to finish syncing before resuming on another device. **Use local saves** switches back to the profiles in Documents.

Android Back returns to the previous menu or pauses play. Touch controls default to 72% opacity, normal size and look sensitivity, a floating stick, left fire off and haptics on. Use `OPENBLOOD_TOUCH_CONTROLS=1` to try the overlay on desktop.

## Version

Open Blood Money plays a Steam or retail PC installation of Hitman: Blood Money ([PC data](../development/port/pc-data.md)), enabling the PC feature set by default (`SettingsApplyVersion`, `port/engine/system/_sdl/settingssdl.cpp`):

| Setting | Key | Default |
| --- | --- | --- |
| PC physics | `pc_physics` | on |
| PC version fixes | `pc_fixes` | on |
| PC version tuning | `pc_tuning` | on |
| PC HUD and menu layout | `pc_layout` | on |
| PC HUD size | `pc_hud_size` | on |
| PC level script changes | `pc_scripts` | on |
| PC lighting | `pc_lighting` | on |
| PC material shading | `pc_shading` | on |
| Mouse in menus | `menu_mouse` | on |
| PC mouse controls | `pc_mouse` | on |
| Weapon quick keys | `weapon_hotkeys` | on |
| Self-shadowing | `self_shadows` | off |
| PC speech and music, sound effects, loading screens, character models, text, animations | `pc_audio`, `pc_sound_effects`, `pc_loading_screens`, `pc_models`, `pc_text`, `pc_animations` | on |

On desktop, if no PC installation is configured yet, startup checks first for `Hitman Blood Money.zip` or a `Hitman Blood Money` folder beside the executable (or in the current working directory), and then checks Steam installation records and library folders, including secondary drives on Windows and Steam’s Linux and macOS locations. To choose a different ZIP or folder, use **Settings → Files**.

For testing, these keys can still be overridden per run through `OPENBLOOD_SETTINGS` or `--set`.

## Playing with both inputs

Use WASD or the left stick to move, and the mouse or right stick to look. The game uses the original mouse and stick turning calculations, including in first person. You can move with the controller while aiming or firing with the mouse.

The keyboard and mouse use the PC version's layout, which the game reads from its own PC control maps (`zhitman3inputcontrol.cpp`, `zguiinputcontrol.cpp`) alongside the disc's controller bindings: WASD moves, the mouse looks, left click fires, left Ctrl sneaks, left Shift runs, R reloads, E uses or acts, Space picks up, G drops (hold to throw), Z and C lean, Q swaps, right click holsters (hold for the inventory), I cycles the inventory, M opens the map, B the objectives, F1 changes the camera, V and the wheel zoom, 1 to 7 pick a weapon and Esc opens the in-game menu. With **PC mouse controls** the mouse also drags and zooms the pause map and turns the weapons in the weapon details ([Enhancements: PC mouse controls](../development/port/enhancements.md#pc-mouse-controls)). The **Buttons** tab binds the same keys to the PS2 buttons they match (Map M, Reload R, Sneak left Ctrl, Drop G, Pick up Space, Action E, Objectives B, Camera F1), so the PS2 menus take them too, with Enter also confirming and P as Start; the mouse actions and the G hold have no key there.

The SDL port registers the controller, mouse and keyboard together. It combines digital gameplay bindings when the disc defines a controller equivalent for a PC action. Default keys with a native gameplay meaning use that meaning, so E interacts through the PC's own binding rather than as the PS2's Cross. Explicit keyboard remaps take priority. Relative mouse motion and wheel steps are sampled once per game frame. The debug overlay releases the captured mouse.

By default, settings live in `obm.config.json` in the user directory alongside the saves ([Where your files are](README.md#where-your-files-are)). On desktop that is the system application data folder unless portable mode (`obm.config.json` or `portable.txt` beside the executable in a writable folder, outside a macOS `.app` bundle), `--user-dir`, or `OPENBLOOD_USER_DIR` selects another folder. iOS uses Documents, and Android uses the app's internal files directory (with `mods/` and `contracts/` in external storage). Settings are saved when you leave the settings screen or press Play. `port/engine/system/_sdl/settingssdl.cpp` reads and writes them; `sysinputsdl.cpp` reads the bindings every frame and `gpusdl.cpp` applies the display settings.

`obm.config.json` and `*.obmprofile.json` are written to a temporary file in the same directory, flushed and renamed over the target, keeping the previous file as `<name>.bak`. If a profile cannot be read, the port tries `<name>.bak`; if that also fails, it renames the unreadable file to `<name>.damaged` (adding a number if one exists) before starting a new profile. An unreadable `obm.config.json` is renamed to `obm.config.json.damaged` and the port starts from defaults. If a config or profile has a `schema_version` newer than this build supports, known fields are loaded read-only and the port refuses to overwrite the file. One-off overrides from `--set` or `OPENBLOOD_SETTINGS` apply only to that run and are not written to `obm.config.json` unless `--save-config` is passed.

`obm.config.json` is a JSON object with `schema_version`, `game`, `display`, `graphics`, `launcher`, `controls`, `mods` and optional `overrides` sections. Keys are stored by SDL scancode name under `controls.keys` (for example `"cross": ["Return", "Space"]`, or via `--set` / `OPENBLOOD_SETTINGS` as `controls.keys.cross=Return,Space` or `controls.keys.cross.0=Return`), gamepad bindings by SDL gamepad string under `controls.pad` (`"cross": "a"`, `"l2": "lefttrigger"`), and `"none"` for an empty binding. Mouse settings use `controls.mouse_sensitivity` (0.1 to 5) and `controls.invert_mouse_y`; at 1 one mouse count turns as far as one DirectInput count on the PC version ([Enhancements: Mouse turn](../development/port/enhancements.md#mouse-turn)). The right stick's look speed is `controls.stick_look_sensitivity` (0.25 to 4, default 2: twice the game's own rate, as **Stick look sensitivity** under Controls), and applies to a controller's stick, not to the touch look stick. Display and graphics settings include `display.frame_rate` (30 to 240, or `"display"`), `graphics.resolution_scale` (1 to 4, a multiple of the window's resolution), and `graphics.anisotropy` (1, 2, 4, 8 or 16); the folders are `game.pc_install` and `game.texture_pack`.

## Keyboard prompts and the boot menu

The port uses keyboard and mouse handling and prompts while no gamepad is connected or the keyboard or mouse was used last; gamepad input switches back. This is the game's own `m_bUseGameController` switch from the PC version. While 47 moves, the device moving him decides: the left stick keeps the gamepad's handling and the movement keys keep the keyboard's, whatever the other hand does. The other device's look still turns the camera, so the mouse can look while the left stick walks and the right stick can look while the keys do (`port/engine/system/_sdl/sysinputsdl.cpp`, `port/hitman3/characters/_sdl/movementoverridesdl.cpp`). While 47 stands still, looking with one device switches to it only once the other device's look has rested for 0.3 seconds, so a mouse that reports a stray count while the right stick turns does not switch the handling back and forth. In keyboard mode:

- Text tokens (`{ZW_SELECT}`, `{FireWeapon}`, `{start}`) name the key in brackets (`[ENTER] SELECT`, `PRESS [E]`) instead of a pad glyph (`ZGameData::GetIcon`, `port/engine/system/_sdl/inputpromptsdl.cpp`). Gameplay actions name their PC key or mouse button; menu actions and pad button names name the key bound to that pad button on the **Buttons** tab.
- The HUD's action, pickup and drop symbols show their key ([E], [SPACE], [G]) in place of the cross, circle and triangle pictures; with the PC version and the PC installation's scenes, the PC's key caps with the key's first three letters (E, SPC, G; [Enhancements: PC HUD and menu layout](../development/port/enhancements.md#pc-hud-and-menu-layout)).
- The title screen shows the localized `{ZW_SELECT} CONTINUE` and takes Enter.
- M00's tutorial hints use the disc's `_PC` texts.

The boot menu's PAL/NTSC/480p window is skipped: after the memory card check the port loads the title scene, as choosing PAL does.
