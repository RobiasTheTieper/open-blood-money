# Runtime worlds

A standalone level belongs to an enabled mod. Its [manifest](packages.md) selects two files, the GLB world and its Lua mission. The mod manager resolves both in the owning package, including when two enabled mods use the same local level ID. The launcher lists levels in the ordinary Quick Start carousel and uses the optional briefing on the card.

## Loading

1. The launcher selects the mod and level. The port reads the world before entering the engine's scene allocation sequence. A broken model opens the title screen, where the level's card gives the reason that is also in the log.
2. The engine's trusted Lua reader in `port/engine/mods/_sdl/world/` runs in a private state. It reads data through `modworld.cpp`. The mod's Lua never runs in this state.
3. The reader creates a new object tree with a generic level controller, geometry, rooms and the openings between them, collision, lighting, navigation, a floor plan for the map, actors and exit actions. It supplies temporary in-memory members for the existing scene loader. The virtual scene is `OBM/OBM_Main`. The resulting buffers are released after loading.
4. The normal mod runtime starts the selected mission Lua in the owning mod's environment. Mission registrations are scoped to that scene. Lua receives room events from named GLB volumes. The world reader instantiates actors without their source controllers. The mission assigns roles and starts authored routines. The pathfinder handles individual movement requests, and Lua decides where and when to move.
5. The standard exit signals `WorldExit`. On completion the game goes on to its own [results and newspaper](mission-script.md#briefing-and-results), and on failure to its own menu. Without them the launcher returns after three seconds, or later if the script asks with `obm.mission.stay`. The campaign progression and movie sequence are bypassed.

## Installation dependencies

The PC game stores its common objects across mission archives. The current reader uses the installed M01 archive as a resource library for player and actor templates, inventory, animation, audio, HUD and shared native scripts. It imports selected object groups, strips references to omitted objects and uses the generic level controller. The profile code still expects a valid loadout and statistics index, so the port uses slot 1 internally. The launcher leaves the campaign scene table intact.

No campaign location, establishing movie, campaign level controller or escape sequence is attached to the custom world. The [briefing, results and newspaper](front-end-scenes.md#standalone-levels) are the game's scenes with the level's content in them. Only authored assets and scripts travel with the mod. The same runtime code runs in the port's shared SDL target.

## Rooms

`world/rooms.cpp` makes an engine `ZROOM` of each room volume. For each face of a volume it tests, at a spacing of 12.5 cm, what the scenery leaves uncovered, and turns the open parts into the engine's exits. The renderer's portal walk, collision queries, the sound graph and hearing all work from these. Scenery that touches several rooms belongs to each of them. Door scripts mark their exit closed, which hides the room behind. The scene ends without running the destructors of its events, so code that lists them, such as the doors of one opening, must start its list anew with every scene (`ModWorldForgetDoors`).

## Saves

The engine writes its scene to a save, and events that the port adds to it, such as the doors, are made again by name: each needs a producer registered under its `EventName()`. Lua keeps its own part. The mission library stores its progress, the exported mission its doors, lifts, routines, chains and interactions, and a script what it passes to `obm.save.keep`.

## Older levels

Existing campaign remixes can still use `base_scene`. Earlier precompiled scenes can use `scene_code` and `mission_slot`. These fields cannot be combined with `world`. The older [recipe](recipe-format.md) and [front-end](front-end-scenes.md) documents describe those tools. To migrate a level, keep its original GLB, sounds and scripts, declare `world` and `mission`, update the exit message and remove any campaign cutsequence from the Lua.

The Blender library indexes geometry numbers and names from each installed PC main archive. When a level opens, the reader groups references by archive, checks the requested name and type, and remaps the selected meshes, skeletons, variants and textures into the world's resource tables. It rebuilds static prop collision from the transformed geometry. It retains the custom world's actor roles, scripts, objectives and routes. Source mission logic, AI schedules and special interactions stay in the campaign.
