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

The launcher exposes each Reprisal-inspired feature separately. New installations use the original HUD and controls. Enable the features you want in **Settings**.

| Setting | Tab | What changes during play |
| --- | --- | --- |
| Instinct | Gameplay | Hold Left Alt or the controller touchpad. Time slows a little and the picture turns grey. Targets in sight turn red inside a red outline, their shading showing through, and guards and police nearby get a white outline. Objects 47 can use are tinted gold, and climbable windows and drainpipes in sight are marked with a gold diamond. Nothing shows through walls. Rebind Instinct under **Buttons**. |
| Highlight interactables / Interaction reticle | Gameplay | Outline the objects in the action and pickup lists, or put a small ring on the preferred object. Either hint can be enabled independently of Instinct. |
| Modern controller layout | Controls | Feral's Modern (Enhanced Camera) layout, over your bindings: LT, held, aims over the shoulder, the camera easing there and back (and raises a scoped rifle's scope), and letting go lowers the gun at once; RT fires, LB sprints (the stick alone walks), RS toggles crouch, RB reloads or, held, Instinct. A interacts or picks up, never dragging (hold for the list), B backs out or, held, drags a body, X performs the melee action (strangle, push, human shield) or, held, places or retrieves an item, and holding Y takes a disguise. View opens the map (hold for the objectives); D-pad up holsters, down drops, left and right open the inventory with a tap, and up and down zoom a scope. Prompts show these buttons. |
| Over-the-shoulder aim | Controls | Bring the camera closer to 47 while he aims with the original controls. |
| Gyro aim | Controls | Angle a motion-capable controller to fine-tune aim while a firearm is aimed. |
| Custom aim assist | Controls | Choose crosshair slowdown over people, the game's auto-aim, or unassisted aiming. |
| Manual reload only / Out-of-ammo hot-swap | Gameplay | Wait for reload input when the magazine runs dry. Independently, open the inventory when the equipped firearm runs out of ammunition. |
| Simplified strangle | Gameplay | Tap fire with the fibre wire to strangle a target you are behind at once, with the game's auto-crouch on. The usual positioning and target requirements apply. |
| Scaled last stand | Gameplay | The last stand revives 47 after one head shot on Rookie, two on Normal and three on Expert and Pro, as in Reprisal; off, three on every difficulty. |
| Show blood / Colour correction / PIP cam | Graphics | Reprisal's switches: no blood decals, pools or drag trails; the scenes without each level's colour grading (scripted looks such as the dying look stay); no picture-in-picture event views (only the exclamation mark). All on by default. |
| HUD style — Original | Gameplay | Use the stock *Blood Money* HUD. |
| HUD style — Reprisal | Gameplay | The ringed minimap shows walkable areas, people, bodies, stairs, lifts and the map's other symbols, with 47 a little below its centre so more of the way ahead shows. Its left arc shows tension, from green through yellow to red, and its right arc health. Its rim glows white while 47 trespasses, yellow under suspicion and red once guards are alerted. The notch below it shows the no-entry sign, lit while trespassing, or a camera while security footage exists. The minimap sits at lower left with a controller or mouse, and upper right with touch controls; the mirrored touch layout moves it to upper left. With **Minimap** off, health and tension bars sit at the lower left, the no-entry and camera symbols show above them while they apply and greyed for a few seconds after, and a compass strip runs along the top right. **Warnings** shows GUARDS SUSPICIOUS, GUARDS ALERTED, TRESPASSING or CAUGHT ON CAMERA at the top centre with a coloured edge highlight as each begins. With the weapon holstered the weapon panel stays up, greyed out. A yellow RELOAD tag shows under the crosshair while the magazine is empty or nearly so and rounds are left to load. The panel pictures whatever 47 holds, from guns to the fibre wire, syringes and knives, as a white side view of its own 3D model with the parts it has now, such as a custom weapon's upgrades; a sedative syringe is marked with Zs and a poison one with a skull; a yellow search symbol marks a weapon a frisk would find, and a red ! one the current outfit doesn't carry openly. The minimap names the rooms of 47's floor from the pause map. The game's action list becomes prompts beside the person or object they concern ("Ⓐ OPEN DOOR", or "TAP OPEN DOOR" on touch), or low and right of centre when there is none, and a held-open list shows its choices with the selected one between two rules, CONFIRM and CANCEL below. The HUD's lettering is Reprisal's narrow bold face. |
| HUD style: World of Assassination | Gameplay | Minimalist circular blueprint radar with enforcer halos, stacked status pills and dynamic awareness/health bars, 3-state crossed-pistols Silent Assassin indicator (green, pulsing amber for camera footage, red), and a clean bottom-right weapon/ammo & disguise panel. |

The [built-in mod reference](../modding/builtin.md) lists the packages and configuration keys.

## Version and configuration options

The port runs the PC version's feature set by default: mouse-driven menus, weapon hotkeys, finer physics, PC lighting and material effects. Shadow detail, soft and blob shadows, HUD edge alignment and room reverb can be changed in the configuration. See [Version defaults](launcher.md#version), [graphics and gameplay implementation](../development/port/enhancements.md), and [sound and movies](../development/port/sound-and-movies.md).
