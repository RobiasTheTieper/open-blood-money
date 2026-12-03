# Enhancements

Open **Settings** in the launcher. The [Version table](launcher.md#version) lists the options set automatically by your game version.

## Display

Use these controls to change how far you can see and how the frame is drawn.

| Setting | Key | Effect |
| --- | --- | --- |
| Draw distance | `graphics.draw_distance` | 1–8×. Extends scenery detail and also increases character detail up to 4×. |
| Ragdoll limit | `graphics.ragdoll_limit` | 4–32, default 4 as in the game. How many bodies fall as ragdolls at once. The game has 4; in a big shootout the rest fall in one of its canned death poses (forward or backward) and lie stiffly in it. Each ragdoll costs about 2 ms of processor time a second while it moves. |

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
| Instinct | Gameplay | Hold Left Alt or the controller touchpad, or tap the touch button to switch it on and off. As in Reprisal, time runs at 70 % at once, the picture fades to grey over half a second (and back over half a second), and the level's music drops to half (music played in the level, such as a club's, to 40 %). Everything within 1000 units (10 m) of 47 is highlighted the moment Instinct starts: targets and VIPs covered in dark red inside a red outline, guards and police in dark grey inside a light grey one, and the objects 47 can use (doors, switches, elevator panels, bomb and item spots, items to pick up) in pale khaki inside a lighter outline. Climbable drainpipes and windows get the same khaki cover and outline: the pipe's own model, and the window's frame, glass or curtains where the level has them as models; where a window is part of the wall, its opening is covered instead, when in sight. Nothing shows through walls. Rebind Instinct under **Buttons**. |
| Highlight interactables / Interaction reticle | Gameplay | Highlight the object the action or pickup prompt is for with a faint white cover inside a white outline, as Reprisal does, or put a small ring on it. Either hint can be enabled independently of Instinct. |
| Modern controller layout | Controls | Feral's Modern (Enhanced Camera) layout, over your bindings: LT, held, moves the camera to Reprisal's shoulder view, armed or not, easing in over 0.3 s and out over 0.4 s with the look slowed to two thirds; with a gun it aims (and raises a scoped rifle's scope), and letting go lowers the gun at once. With aim assist on Lock-on (the default), LT locks on to the person nearest the aim and turns the camera to them until the right stick moves; on Auto aim or Lock-on the look slows over people while aiming. With a coin or other throwable in hand, LT winds up a throw and RT throws (letting go of LT first calls it off); RT alone winds up and throws on release. The normal camera sits where Reprisal's does, further to the side. RT fires, LB sprints (the stick alone walks), RS toggles crouch, RB reloads or, held, Instinct. A interacts or picks up, never dragging (hold for the list), B backs out or, held, drags a body, X performs the melee action (strangle, push, human shield) or, held, places or retrieves an item, and holding Y takes a disguise. View opens the map (hold for the objectives); D-pad up holsters, down drops, left and right open the inventory with a tap, and up and down zoom a scope. Prompts show these buttons. |
| Over-the-shoulder aim | Controls | Move the camera to Reprisal's shoulder view while 47 aims with the original controls. |
| Gyro aim | Controls | Angle a motion-capable controller to fine-tune aim while a firearm is aimed. As in Reprisal, aim assist is off while gyro aim is on. |
| Custom aim assist | Controls | Choose crosshair slowdown over people, the game's auto-aim, or unassisted aiming. |
| Manual reload only / Out-of-ammo hot-swap | Gameplay | Wait for reload input when the magazine runs dry. Independently, open the inventory 0.8 s after the equipped firearm fires its last round, as Reprisal does. |
| Simplified strangle | Gameplay | Reprisal's easier fibre wire: it takes the target you are behind from a wider area (140 to each side, up to 180 along), and from any angle within 90° of the way the camera looks rather than 45° of 47's facing, choosing the target nearest the camera's heading; the game's auto-crouch is on. Hold fire to tighten and let go to strangle, as usual. |
| Reprisal handling | Gameplay | What Reprisal changes for good: 47 walks forward 1.5 times as fast crouched or sneaking, picks up loose items from 140 away rather than 80, and the person he can push, knock out or take as a human shield is found 110 to each side and behind him rather than only in a narrow strip ahead. |
| Scaled last stand | Gameplay | As in Reprisal, the last stand revives 47 after one head shot on Rookie and Normal, two on Expert and three on Pro, lasts half as long again on Rookie, and leaves 47 unhurt for 5 s after the revival; off, three head shots on every difficulty and 2 s unhurt. |
| Show blood / Colour correction / PIP cam | Graphics | Reprisal's switches: no blood decals, pools or drag trails; the scenes without each level's colour grading (scripted looks such as the dying look stay); no picture-in-picture event views (only the exclamation mark). All on by default. |
| HUD style — Original | Gameplay | Use the stock *Blood Money* HUD. Choosing it also sets the other Reprisal options as the original game has them: the original controls and aiming, no Instinct or prompt highlight, and the original weapon handling. Change any of them afterwards. |
| HUD style — Reprisal | Gameplay | Choosing it also sets the other options as Reprisal has them: the modern layout with shoulder aim and Lock-on aim assist, Instinct, the white prompt highlight, out-of-ammo hot-swap, simplified strangle, the scaled last stand and Reprisal handling, with automatic reloading. Change any of them afterwards. The ringed minimap shows walkable areas, people, bodies, stairs, lifts and the map's other symbols, with 47 a little below its centre so more of the way ahead shows. Its left arc fills with the game's suspicion bar, green up to half, yellow past half and red past three quarters, and its right arc shows health. With **Warnings** on, its rim glows red or yellow with the suspicion bar, else white while 47 trespasses or is on camera. The notch below it shows the no-entry sign while trespassing, else a camera while security footage exists, both side by side, smaller, when both apply, and the no-entry sign greyed when neither does. The minimap sits at lower left with a controller or mouse, and upper right with touch controls; the mirrored touch layout moves it to upper left. With **Minimap** off, health and suspicion bars sit at the lower left, in the same colours, with the no-entry and camera symbols always above them, lit while they apply and greyed otherwise, and a compass strip runs along the top right. As in Reprisal, the hideout has neither the minimap nor the bars. **Warnings** shows GUARDS ALERTED as the suspicion bar passes three quarters and GUARDS SUSPICIOUS as it passes half; below half, TRESPASSING as trespassing begins and CAUGHT ON CAMERA when the camera footage starts or ends. Each shows for 5 s at the top centre, with an edge highlight in red, yellow or white that fades in over 0.05 s, holds until 1.85 s and fades over 0.8 s; both go at once when nothing is left to warn of. With the weapon holstered the weapon panel stays up, greyed out. While the crosshair shows, a tag under it warns of the ammunition: NO AMMO, flashing, with the magazine and the spare rounds spent; RELOAD with the magazine empty (flashing when **Manual reload only** keeps it from reloading by itself) or a quarter full or less; LOW AMMO at a quarter or less with nothing to reload with; RELOADING while 47 reloads. Magazines of fewer than four rounds only warn of NO AMMO. The panel pictures whatever 47 holds, from guns to the fibre wire, syringes and knives, as a white side view of its own 3D model with the parts it has now, such as a custom weapon's upgrades; a sedative syringe is marked with Zs and a poison one with a skull; a yellow search symbol marks a weapon a frisk would find, and a red ! one the current outfit doesn't carry openly. The minimap names the rooms of 47's floor from the pause map. The game's action list becomes prompts beside the person or object they concern ("Ⓐ OPEN DOOR", or "TAP OPEN DOOR" on touch), or low and right of centre when there is none, and a held-open list shows its choices with the selected one between two rules, CONFIRM and CANCEL below. The HUD's lettering is Reprisal's narrow bold face. |
| HUD style: World of Assassination | Gameplay | Minimalist circular blueprint radar with enforcer halos, stacked status pills and dynamic awareness/health bars, 3-state crossed-pistols Silent Assassin indicator (green, pulsing amber for camera footage, red), and a clean bottom-right weapon/ammo & disguise panel. |

The [built-in mod reference](../modding/builtin.md) lists the packages and configuration keys.

## Version and configuration options

The port runs the PC version's feature set by default: mouse-driven menus, weapon hotkeys, finer physics, PC lighting and material effects. Shadow detail, soft and blob shadows, HUD edge alignment and room reverb can be changed in the configuration. See [Version defaults](launcher.md#version), [graphics and gameplay implementation](../development/port/enhancements.md), and [sound and movies](../development/port/sound-and-movies.md).
