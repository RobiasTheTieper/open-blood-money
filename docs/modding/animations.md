# Animations

A mod can bring animations of its own for 47 and everybody else. They are `.anm` files in the mod's `animations` folder, made in Blender on the game's own skeleton, and the calls that play the game's animations play them by path:

```lua
obm.player.play_anim("animations/straighten_tie.anm")
obm.ai.play_anim(guard, "animations/knock.anm", { upper_body = true })
```

## Make one in Blender

You need the [level editor add-on](levels/blender-addon.md#1-installation) and your own copy of the game: a Steam installation or a PS2 disc image, set in the add-on's preferences. The skeleton, 47's body and the game's animations are read from it. Nothing of them goes into your mod.

1. In the sidebar, open **Open Blood Money → Animations** and press **Add Person**. The mission you choose decides which of the game's animations you can look at.
2. Press **New Animation**, give it a name and choose what it plays on. The person stands on frame 1. The scene runs at 25 frames a second, as the game's animations do.
3. Select the rig, go to Pose Mode, pose it at later frames and press **I** to key the bones.
4. Press **Export Animations** and choose your mod's `animations` folder. Exporting a level from the same file writes them into the level's mod.

**Import Game Animation** copies one of the game's animations to the rig as an Action, to look at or to change. The copy is not part of your mod until you tick **Part of the mod**. Do not publish files that are only copies of the game's animations: those belong to its owners.

### The rig

The person faces −Y, their left is +X, their feet stand at the origin.

- `LEFT_HAND_CONTROL`, `RIGHT_HAND_CONTROL`, `LEFT_FOOT_CONTROL` and `RIGHT_FOOT_CONTROL` say where a hand or foot is and how it is turned. The arm or leg follows.
- `LEFT_ELBOW_CONTROL`, `LEFT_KNEE_CONTROL` and their right-hand twins say where the elbow or knee points.
- **Hand and Foot Controls** switches the controls off, to turn the bones of the limbs themselves. The switch belongs to the rig, not to one animation.
- `PELVIS`, `SPINE`, `SPINE_1`, `SPINE_2`, `NECK`, `HEAD` and the clavicles turn as usual. The pelvis and the spine can also move.
- The finger bones are in the bone collection **Fingers**. The first joint turns in every direction; the other two curl about their Z axis.
- `GROUND` is the person's place in the world. Move or turn it, and the person walks away or turns in the game. **Stay in place** leaves that out.
- `LEFT_HAND_ATTACHER` and `RIGHT_HAND_ATTACHER`, in the hidden collection **Other**, are where a held item sits. An item in the hand follows the hand without them. Key one only to move the item within the hand.

The game does not store bones. It stores where the pelvis, chest, hands and feet are and works out the rest for each person's own proportions, so one animation fits men, women and 47. Some things a pose cannot say, and the export leaves them out:

- Bones do not stretch, the spine bends evenly, and forearms twist by the game's own rule.
- The two outer joints of a finger curl by the same amount.
- A hand or foot on a completely straight arm or leg may end up a few millimetres off.

### Settings of an animation

| Setting | Meaning |
| --- | --- |
| Part of the mod | Written by every export |
| Plays on | **Whole body**, or only the **Upper body**, **Both arms**, the **Left arm**, the **Right arm** or the **Head**. What it does not play on goes on with what it did. |
| Stay in place | Leaves out the movement of `GROUND` (whole body only) |
| Blend in | Seconds from what the person did before to this animation |
| File | The file's name, if it is not the Action's |

### From a script

`level.py animations` runs a script, or opens a `.blend` file, in a Blender without a window and writes the animations:

```
python tools/port/level.py animations tools/port/scene/examples/animations/gestures.py my-mod/animations
```

[gestures.py](../../tools/port/scene/examples/animations/gestures.py) makes the two animations above, a knock on a door and 47 straightening his tie, from a few key poses. `--save scene.blend` keeps the scene. The functions it uses are in `tools/port/blender_addon/openblood_blender/animation.py`: `add_person`, `new_animation`, `import_animation` and `write_animations`.

`python -I tools/port/scene/anim_file.py list animations/*.anm` shows what is in a file.

## Play one

| Call | Use |
| --- | --- |
| `obm.player.play_anim(name [, seconds])` | 47 plays it and stands still until it ends. |
| `obm.ai.play_anim(ref, name, opts)` | Anybody else. `lock = true` keeps their own script from starting something else meanwhile; end it with `obm.ai.release`. `loop`, `speed`, `mirror`, `from` and `to` work as with the game's animations. |
| `obm.ai.anim_info(ref, name)` | Its length in seconds, and whether it leaves the legs alone |
| `obm.ai.anims(ref, "animations/")` | The names of all animations of the active mods |
| `obm.ai.clip(ref, name)` | The frame it is at, for anybody but 47 |

Pass `upper_body = true` for an animation that plays on less than the whole body. It then runs over whatever the legs do: standing, walking or sitting.

The name is the path in the mod, in any case. Every active mod's files are found this way, and of two mods with the same path the one lower in the load order wins, as with [other assets](assets.md#asset-overrides). So put your files in a folder of your own when other mods should not replace them: `animations/my_mod/knock.anm`. A file made by other tools can hold several animations: `animations/office.anm#knock` names one of them, and without a name the first plays.

The files are loaded with every scene. The log says how many, and why one was refused:

```
mods: 2 animation(s) of mods in this scene
```

- **Reloading.** `obm.debug.watch_files(true)` loads a file again when it changes, and so does reloading the mods. A person who is playing it goes on with the new version.
- **Saved games.** An animation that plays while the game is saved goes on after loading. If the mod is gone by then, the person returns to what they do otherwise.
- **Limits.** 1,024 animations in 512 files for all active mods together, 64 MB a file, 32,767 frames an animation. Events within an animation, such as footstep sounds, and mouth and eye movements cannot be made in Blender yet; start sounds from the script.

The file format is the game's own, described in [Scene animations](../internals/formats/anm.md#animations-of-mods).
