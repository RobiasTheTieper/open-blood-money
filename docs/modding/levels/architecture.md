# Runtime worlds

A standalone level belongs to an enabled mod. Its [manifest](packages.md) selects two files, the GLB world and its Lua mission. The mod manager resolves both in the owning package, including when two enabled mods use the same local level ID. The launcher lists levels in the ordinary Quick Start carousel and uses the optional briefing on the card.

## Loading

1. The launcher selects the mod and level. The port reads the world before entering the engine's scene allocation sequence. A broken model is logged and the game opens its title screen.
2. The engine's trusted Lua reader in `port/engine/mods/_sdl/world/` runs in a private state. It reads data through `modworld.cpp`. The mod's Lua never runs in this state.
3. The reader creates a new object tree with a generic level controller, geometry, collision, lighting, navigation, actors and exit actions. It supplies temporary in-memory members for the existing scene loader. The virtual scene is `OBM/OBM_Main`. The resulting buffers are released after loading.
4. The normal mod runtime starts the selected mission Lua in the owning mod's environment. Mission registrations are scoped to that scene. Lua receives room events from named GLB volumes. The world reader instantiates actors without their source controllers. The mission assigns roles and starts authored routines. The pathfinder handles individual movement requests, and Lua decides where and when to move.
5. The standard exit signals `WorldExit`. On completion or failure, Lua receives the outcome and has three seconds to display a message before the launcher returns. The campaign progression and movie sequence are bypassed.

## Installation dependencies

The PC game stores its common objects across mission archives. The current reader uses the installed M01 archive as a resource library for player and actor templates, inventory, animation, audio, HUD and shared native scripts. It imports selected object groups, strips references to omitted objects and uses the generic level controller. The profile code still expects a valid loadout and statistics index, so the port uses slot 1 internally. The launcher leaves the campaign scene table intact.

No campaign location, briefing, establishing movie, campaign level controller or escape sequence is attached to the custom world. Only authored assets and scripts travel with the mod. The same runtime code runs in the port's shared SDL target.

## Older levels

Existing campaign remixes can still use `base_scene`. Earlier precompiled scenes can use `scene_code` and `mission_slot`. These fields cannot be combined with `world`. The older [recipe](recipe-format.md) and [front-end](front-end-scenes.md) documents describe those tools. To migrate a level, keep its original GLB, sounds and scripts, declare `world` and `mission`, update the exit message and remove any campaign cutsequence from the Lua.

The Blender library indexes geometry numbers and names from each installed PC main archive. When a level opens, the reader groups references by archive, checks the requested name and type, and remaps the selected meshes, skeletons, variants and textures into the world's resource tables. It rebuilds static prop collision from the transformed geometry. It retains the custom world's actor roles, scripts, objectives and routes. Source mission logic, AI schedules and special interactions stay in the campaign.
