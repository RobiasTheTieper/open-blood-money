# Standalone level mods

## Play Night Audit

Copy the [example mod folder](../../../tools/port/scene/examples/night_audit/mod) to `mods/night_audit/` or put a ZIP of its contents in `mods/`. Use one copy. Enable **Night Audit** under **Mods**, open **Quick Start**, select **Night Audit**, choose your loadout and play. The game starts in the Hotel Oriole lobby. Disable the mod to remove its levels from the mission list.

The same files work as a folder, a ZIP or an `.obmod` ZIP. The [mod guide](../README.md) lists the platform folders. Players need the port and their own game installation. There is no separate level installer, compiler, conversion step or level cache.

## Add levels to a mod

Declare up to eight levels in the mod's `mod.json`. File paths use forward slashes and are relative to the directory containing the manifest.

```json
{
  "schema_version": 1,
  "id": "example.hotel",
  "name": "Hotel stories",
  "version": "1.0.0",
  "category": "level",
  "levels": [
    {
      "id": "arrival",
      "title": "Arrival",
      "briefing": "Meet your contact at reception.",
      "world": "hotel.glb",
      "mission": "arrival.lua"
    },
    {
      "id": "checkout",
      "title": "Checkout",
      "world": "hotel.glb",
      "mission": "checkout.lua"
    }
  ]
}
```

Each entry needs a unique `id` within the mod, a `title`, a `world` and a `mission`. The two levels above share a model. Only the selected script runs. Use `obm.level.info()` to read the active level's metadata and `obm.level.load_json(path)` to read additional JSON from its mod. Read [mission scripts](mission-script.md) for events, objectives and callbacks.

The `briefing` here is the text on the launcher's card. `"picture": "images/cover.png"` puts a PNG from the mod on the card instead, and behind the bar while the level loads. Both crop it to fit, so use a wide picture (1920 × 1080) with its subject in the middle. The game's [briefing, results and newspaper](mission-script.md#briefing-and-results) take their content from the mission script. The picture is also behind the results, and a mission without a briefing of its own has the card's text there.

Here is a minimal mission for a world with `actor_Director` and `object_Exit`.

```lua
obm.mission.define {
  targets = { "Director" },
  exit = { objects = { "Exit" }, message = "WorldExit" },
  on = {
    start = { text = "Find the director." },
    all_targets_killed = { text = "Return to reception." },
    complete = { subtitle = "Mission complete." }
  }
}
```

## Author the GLB

The [Blender lighting tools](blender-addon.md#bake-lighting-in-a-custom-level) store static lighting in `COLOR_0` and set `extras.obm_baked_light` to `true` on each baked node. The runtime multiplies these linear RGB values by the base colour and adds emission. It skips the default sky and point lighting on those vertices. Ordinary vertex colours on other nodes still receive the default lighting.

Use [Export Mod in Blender](blender-addon.md) or another glTF 2.0 editor. Use metres, Y up, one embedded binary buffer and triangle meshes. The runtime reads node transforms, float positions and UVs, optional unsigned indices, base colours, embedded PNG base colour textures and point lights. Use short, unique marker names with letters, digits and underscores.

The standard exporter targets a 192 MiB GLB. [High-detail surfaces](blender-addon.md#high-detail-surfaces) allow a 512 MiB GLB, 1,024 MiB of decoded surface textures (four bytes per pixel, each image once) and 4,000,000 triangles including collision and navigation. Older ports stop at 512 MiB of textures. Three room vertices count as one triangle. On a PC the game compresses these textures the first time it loads the level, to about a third of their decoded size with mipmaps. GI lightmaps and images whose width or height is not a multiple of four stay uncompressed, so use sizes such as 2048 or 1536. Phones keep every image uncompressed, and draw the largest at half size when a level has more than 512 MiB. Staging data and GPU buffers require additional memory. Collision and legacy geometry still use the standard triangle budget and primitive handles.

For a high-detail GLB set root `extras.obm_surfaces` to `1` and set `extras.obm_surface` to `true` on each participating mesh node. Provide float `NORMAL` and `POSITION` streams. Use `TEXCOORD_0` for base colour, tangent normals and metallic-roughness textures. The renderer uses glTF roughness (green), metallic (blue), clear-coat factors and vertex lighting. Optional material `extras.obm_height` gives the relief depth in metres derived from the base colour. Use opaque materials and the same image for base colour and emission. Disable collision with `extras.collide = false` on decorative meshes. A separate `col_` node can carry the matching `obm_mover` ID for a moving collider.

A surface node can take its light from a lightmap instead of `COLOR_0`. Set `extras.obm_lightmap` to `{"index": texture, "texCoord": 1}`. The PNG stores the light as `sqrt(light / 4)`, for linear values from 0 to 4.

Root `extras.obm_probes` holds up to 512 pictures of what rooms reflect, in metres and world space:

```json
"obm_probes": [
  {"index": 7, "centre": [5, 1.6, -4], "box": [[0, 0, -8], [10, 4.5, 0]]},
  {"index": 8, "centre": [-2, 1.6, -9.7]}
]
```

`index` is a glTF texture, `centre` the viewpoint and `box` the lowest and highest corner of the `room_` volume that it belongs to. One without a `box` serves everything outside the rooms. Surfaces that face a room without a picture, and ports from before this feature, use the plain model of sky and ground.

A picture for a size of N, a power of two from 64 to 1024, is an RGBA PNG of 1.5 N × N pixels. The left N × N pixels show the surroundings for a roughness of 0.12. The right column holds copies of N/2, N/4 and so on down to 16 pixels below each other, blurred for evenly spaced roughness up to 0.75. Each of them is an octahedral map: scale a direction so that `|x| + |y| + |z| = 1`, replace `(x, z)` by `((1 - |z|) sign x, (1 - |x|) sign z)` where `y` is negative, and look at `0.5 + 15/32 (x, z)` of the width and height from the top left. The border repeats the texels across the nearest edge. A pixel stands for the light `(64 - 60 alpha) colour²`, which is the lightmap's encoding at full alpha.

**Standard surfaces**

Standalone worlds have a combined budget of 1,800,000 triangle corners and room vertices. This allows up to 600,000 triangles across scenery, collision and navigation, with each three room vertices taking the space of one triangle. Decoded world textures can use up to 192 MiB at four bytes per pixel. Each material counts separately, even if it shares an image. Blender’s Map Budget shows final counts after export. Large worlds require additional memory while loading, so test on the lowest-memory device you support. Reuse shared materials and pack small surfaces into atlases. For glowing surfaces, use a solid emissive colour or connect the same image to Base Color and Emission Color on the first UV set. The loader bakes emission into the vertex lighting and supports `KHR_materials_emissive_strength`. Emission brightens the surface itself. Place a point light to illuminate nearby objects.

| Node | Purpose |
| --- | --- |
| `start` | Required player spawn. Place it on a walkable surface. |
| Ordinary mesh | Visible geometry with collision. |
| `nocol_*` or `col_*` | Visible decoration without collision, or invisible collision geometry. |
| `nav_*` | Walkable triangles. Weld matching edges for NPC paths. Omission gives a rectangular fallback. |
| `room_Lobby` | A mesh whose bounding box is the room. See [Rooms](#rooms). |
| `portal_*` | A mesh across an opening between two rooms that the loader cannot find by itself. |
| `map_Ground Floor` | An empty node at the height of a floor. See [Pause map](#sky-and-pause-map). |
| `actor_Director` | NPC spawn. Set `extras.type` to `worker`, `guard_hallway`, `guard_patrol`, `target_don`, `target_son` or `target_agent`. |
| `object_Door_<id>` | Fixed handle at the foot of the opening. Use the same 32 hexadecimal digits as the mesh's `extras.obm_mover`. In `extras.door`, give `width` and `height` in centimetres and `angle` in degrees. For swinging doors, set `hinge` to `LEFT`, `RIGHT` or `DOUBLE` and use `obm.world.bind_hinged_door`, whose last argument can keep the door to one side. Omit `hinge` for `obm.world.bind_sliding_door`. |
| `object_Exit`, `object_Exit_<name>` | An exit. 47 can use it from just under 2 m away once the mission shows it. Its marker is on the map from the start. Using Escape sends `WorldExit`. A level can have several: name them all in the mission's `exit.objects`. |
| `object_AlarmSpeaker` | A named position for Lua. Other `object_*` names work too. |

Character markers select a model and a spawn transform. Set `extras.role` to `civilian`, `guard`, `police`, `vip`, `target` or `optional_target` to start the shared character handlers with the chosen role. Guards and police use the shared armed response script and can interrupt their patrols when they witness a crime. Omitting the role keeps older, entirely Lua-controlled actors. The level's Lua supplies routines. `obm.ai.state(ref).routine_ready` is false while the game handles a reaction. See [Night Audit's mission](../../../tools/port/scene/examples/night_audit/mod/mission.lua) for three examples. To update an older standalone level that used numbered `route_*` markers, export the original Blender project again or move its waypoints into Lua. The runtime no longer assigns a native path follower from those markers.

Walkable triangles retain their elevations. Match full edges in all three dimensions to connect ramps and landings. At load time the engine creates Pathfinder4 graphs and paired exits between overlapping floors. A world supports up to 10,000 navigation triangles, 100 exits per graph and 65,535 exit routing words in total. Simplify the navigation mesh if a complex layout exceeds these limits. See [runtime architecture](architecture.md) for the engine dependencies.

## Rooms

Room volumes become rooms of the engine. It draws a room only while an opening leads to it from where the camera is, so a large building costs what is in view. Sound and hearing go through the openings too. In the port's test building of 67 rooms, a corridor takes 92 draw calls with rooms and 1,124 without.

- Draw a box round each room, up to the inside of its walls or into them. What no volume holds belongs to the outer room, `World`, which is the street and the sky.
- The loader finds doorways, windows and stairwells by testing where the scenery leaves the faces of a volume open. Walls between two rooms can be up to 60 cm thick. Glass and cut-out materials count as open.
- A door that stands in an opening closes it. While it is shut, the room behind it is not drawn and sounds are muffled. Glass doors stay clear.
- Set `extras.room` to another room's name to make one room of several volumes, such as an L-shaped hall.
- Set `extras.zone` to `true` for an area that only has a name for permissions and scripts, such as the space behind a counter. Areas can lie inside rooms, and the smallest volume round a point gives its name.
- Set root `extras.obm_rooms` to `false` to keep everything in one room.

A point light lights the room it stands in and the rooms that one opens into. Characters take their light from the lamps of their room. Set `OPENBLOOD_WORLD_ROOMS=1` to log each room with its batches and openings, or look at them with [`--show`](command-line.md#shots).

## Surfaces, glass and barriers

Material `extras.surface` says what something is made of: `default`, `fabric`, `stone`, `snow`, `wood`, `flesh`, `water`, `car`, `concrete`, `asphalt`, `soil`, `glass`, `grass`, `metal`, `plastic`, `plaster`, `cardboard`, `gravel` or `ceramic`. It decides footsteps, bullet holes, debris and the sound of an impact. See-through materials are glass by default, and installed game textures keep their own type. `obm.world.raycast` returns it as `surface`.

Materials with alpha mode `BLEND` are see-through and `MASK` cuts holes. People see through both. Sound goes through an open window but not through glass, also after the pane has broken.

| Node `extras` | Meaning |
| --- | --- |
| `collide = false` | No collision, as with `nocol_`. |
| `sight` | `true` blocks sight and `false` does not, against what the material suggests: frosted glass, railings modelled as a solid sheet. |
| `shots = false` | Shots and thrown things pass. For an invisible barrier that only keeps people in. |
| `railing = true` | 47 can push people over it and throw a body over it. For a solid railing of 0.7 to 1.05 m that has at least 2 m of air behind it. |
| `breakable = true` | A flat object, such as a window or a skylight, that shots, blasts and falling bodies break into pieces. Give each pane a node of its own. `obm.scripts.send(ref, "Activate")` breaks it from Lua. |
| `obm_mover` | 32 hexadecimal digits that a script uses to move the mesh, and its collision with it. Doors and lift cabs use this. |
| `obm_travel` | How far a mover goes up from where it is modelled, in metres. A lift cab needs it for the floors it reaches. |

## Sky and pause map

The level gets a sky dome in the colours of root `extras.obm_sky`: `zenith`, `horizon` and `ground`, each `[r, g, b]` from 0 to 1 as on the screen. `false` leaves it out, for a level with a sky of its own.

The pause map and the minimap are drawn from the scenery: walls cut 1.6 m above each floor, the floors and the furniture on them. Floors are found from the rooms and called Ground Floor, First Floor, Basement and so on. An empty node named `map_` and a title, at a floor's height, names a page. The map opens fitted to the building, and shows the names of the rooms on that floor. With one such node you name them all, up to 8. Root `extras.obm_map = false` leaves the map empty.

## Limits

| | |
| --- | --- |
| Triangles, standard surfaces with collision and navigation | 600,000 |
| Triangles of high-detail surfaces | 4,000,000 |
| Mesh batches in a room (one for each material and 16 m block, 64 m for collision) | 4,000 |
| Room and area volumes | 256 |
| Rooms that one room opens into | 63 |
| Point lights | 4,096 in the GLB, 16 lit from Lua at a time |
| Placed props, pickups and outfits | 4,096 |
| Textures | 2,047, and 192 MiB uncompressed without high-detail surfaces |
| Navigation triangles | 10,000 |
| Pause map floors | 8 |
| Objectives | 6 |

When a level breaks a rule or a limit, the game goes back to the title screen, and the level's card there and the log say what is wrong and with which node or material: `world: example.hotel/arrival: node "Bar_Counter", material "Oak": unknown surface type. Use default, fabric, …`.

Ship original or licensed assets. Keep retail archives, extracted meshes, local preview objects and platform binaries out of the mod. Treat Lua mods as code and install them only from authors you trust.

The [Blender Game Library](blender-addon.md#place-assets-from-the-installed-pc-game) exports references to installed assets. The GLB stores props, pickups and outfits in `extras.obm_assets` and character selections in the actor node's `extras.appearance`. Each reference names the mission, object kind, geometry number and original name. Props add a row-major Blender world matrix in metres and a collision flag. Repeated placements can share a model. Inventory and disguise scripts look up templates by name, so same-named templates are shared. The engine's texture and mesh limits still apply.
