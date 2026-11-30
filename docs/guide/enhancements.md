# Enhancements

Open **Settings** in the launcher. The [Version table](launcher.md#version) lists the options set automatically by your game version.

## Display

Use these controls to change how far you can see and how the frame is drawn.

| Setting | Key | Effect |
| --- | --- | --- |
| Draw distance | `graphics.draw_distance` | 1–8×. Extends scenery detail and also increases character detail up to 4×. |

## Graphics

Mipmaps and FXAA start enabled. Brightness applies to the HUD as well as the scene.

| Setting | Key | Effect |
| --- | --- | --- |
| Brightness | `display.brightness` | 50–150%, with 100% neutral. |
| Field of view | `display.field_of_view` | 60–120 degrees, default 83. Use `--fov` on the command line. |
| Anti-aliasing | `graphics.anti_aliasing` | FXAA smooths edges before the HUD is drawn. |
| Ambient occlusion | `graphics.ambient_occlusion` | 0–100. Darkens creases and nearby surfaces. Set to 0 to turn it off. |
| Generate mipmaps | `graphics.mipmaps` | Reduces shimmer on distant textures. |
| High-precision bloom | `graphics.hdr_bloom` | Reduces banding in bloom and blur. |
| Per-pixel character lighting | `graphics.pixel_lighting` | Smooths light across faces and clothing. |

## Gameplay

Quick save and load are always enabled, use the active profile, and bypass the difficulty’s save limit. Bind keys for them under **Settings → Buttons**.

| Setting | Key | Effect |
| --- | --- | --- |
| Fast loads | `game.fast_loads` | Enabled by default. Starts play as soon as the mission is ready. |
| Skip intro movies | `game.skip_intros` | Skips startup logos and the trailer. Mission briefings still play. |
| Photo mode | `mods.configs.openblood.photo_mode.enabled` | F8 pauses the game and releases the camera. Move with WASD or the left stick, look with the mouse or right stick, rise with Space and descend with left Ctrl. Press F8 again to resume. |

## Reprisal features and HUD styles

These settings start disabled (with **HUD style** set to `Original`). **Instinct** and **HUD style** live under **Settings → Gameplay**, and **Slow aim over targets** lives under **Settings → Controls**.

| Setting | Tab | What changes during play |
| --- | --- | --- |
| Instinct | Gameplay | Hold Left Alt or the controller touchpad to slow time and highlight nearby people and exits. Rebind the control under **Buttons**. |
| Slow aim over targets | Controls | Mouse and right-stick movement slow while aiming at a person. |
| HUD style: Original | Gameplay | Keeps the stock *Blood Money* HUD untouched. |
| HUD style: Reprisal | Gameplay | Adds Reprisal's ringed minimap (replacing the stock compass, health display and top rating band) and trespassing/suspicion warnings. |
| HUD style: World of Assassination | Gameplay | Minimalist circular blueprint radar with enforcer halos, stacked status pills and dynamic awareness/health bars, 3-state crossed-pistols Silent Assassin indicator (green, pulsing amber for camera footage, red), and a clean bottom-right weapon/ammo & disguise panel. |

The [built-in mod reference](../modding/builtin.md) lists the packages and configuration keys.

## Version and configuration options

The port runs the PC version's feature set by default: mouse-driven menus, weapon hotkeys, finer physics, PC lighting and material effects. Shadow detail, soft and blob shadows, HUD edge alignment and room reverb can be changed in the configuration. See [Version defaults](launcher.md#version), [graphics and gameplay implementation](../development/port/enhancements.md), and [sound and movies](../development/port/sound-and-movies.md).
