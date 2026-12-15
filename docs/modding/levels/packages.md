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

The standard exporter targets a 192 MiB GLB. [High-detail surfaces](blender-addon.md#high-detail-surfaces) allow a 512 MiB GLB, 512 MiB of decoded surface textures and 4,000,000 triangles including collision and navigation. Three room vertices count as one triangle. Shared images are decoded once for indexed surfaces. Mipmaps, staging data and GPU buffers require additional memory. Collision and legacy geometry still use the standard triangle budget and primitive handles.

For a high-detail GLB set root `extras.obm_surfaces` to `1` and set `extras.obm_surface` to `true` on each participating mesh node. Provide float `NORMAL` and `POSITION` streams. Use `TEXCOORD_0` for base colour, tangent normals and metallic-roughness textures. The renderer uses glTF roughness (green), metallic (blue), clear-coat factors and vertex lighting. Optional material `extras.obm_height` gives the relief depth in metres derived from the base colour. Use opaque materials and the same image for base colour and emission. Disable collision with `extras.collide = false` on decorative meshes. A separate `col_` node can carry the matching `obm_mover` ID for a moving collider.

**Standard surfaces**

Standalone worlds have a combined budget of 1,800,000 triangle corners and room vertices. This allows up to 600,000 triangles across scenery, collision and navigation, with each three room vertices taking the space of one triangle. Decoded world textures can use up to 192 MiB at four bytes per pixel. Each material counts separately, even if it shares an image. Blender’s Map Budget shows final counts after export. Large worlds require additional memory while loading, so test on the lowest-memory device you support. Reuse shared materials and pack small surfaces into atlases. For glowing surfaces, use a solid emissive colour or connect the same image to Base Color and Emission Color on the first UV set. The loader bakes emission into the vertex lighting and supports `KHR_materials_emissive_strength`. Emission brightens the surface itself. Place a point light to illuminate nearby objects.

| Node | Purpose |
| --- | --- |
| `start` | Required player spawn. Place it on a walkable surface. |
| Ordinary mesh | Visible geometry with collision. |
| `nocol_*` or `col_*` | Visible decoration without collision, or invisible collision geometry. |
| `nav_*` | Walkable triangles. Weld matching edges for NPC paths. Omission gives a rectangular fallback. |
| `room_Lobby` | Bounding volume for Lua room events and player and actor room names. |
| `actor_Director` | NPC spawn. Set `extras.type` to `worker`, `guard_hallway`, `guard_patrol`, `target_don`, `target_son` or `target_agent`. |
| `object_Door_<id>` | Fixed handle at the foot of the opening. Use the same 32 hexadecimal digits as the mesh's `extras.obm_mover`. In `extras.door`, give `width` and `height` in centimetres and `angle` in degrees. For swinging doors, set `hinge` to `LEFT`, `RIGHT` or `DOUBLE` and use `obm.world.bind_hinged_door`. Omit `hinge` for `obm.world.bind_sliding_door`. |
| `object_Exit` | The exit marker appears on the minimap even while Escape is locked. Using Escape sends `WorldExit`. |
| `object_AlarmSpeaker` | A named position for Lua. Other `object_*` names work too. |

Character markers select a model and a spawn transform. Set `extras.role` to `civilian`, `guard`, `police`, `vip`, `target` or `optional_target` to start the shared character handlers with the chosen role. Guards and police use the shared armed response script and can interrupt their patrols when they witness a crime. Omitting the role keeps older, entirely Lua-controlled actors. The level's Lua supplies routines. `obm.ai.state(ref).routine_ready` is false while the game handles a reaction. See [Night Audit's mission](../../../tools/port/scene/examples/night_audit/mod/mission.lua) for three examples. To update an older standalone level that used numbered `route_*` markers, export the original Blender project again or move its waypoints into Lua. The runtime no longer assigns a native path follower from those markers.

The loader uses one physical room. Room volumes supply logical zones. Walkable triangles retain their elevations. Match full edges in all three dimensions to connect ramps and landings. At load time the engine creates Pathfinder4 graphs and paired exits between overlapping floors. A world supports up to 10,000 navigation triangles, 100 exits per graph and 65,535 exit routing words in total. Simplify the navigation grid if a complex layout exceeds these limits. Portal occlusion, custom pause maps and campaign briefing and newspaper screens are outside this format. See [runtime architecture](architecture.md) for the engine dependencies.

Ship original or licensed assets. Keep retail archives, extracted meshes, local preview objects and platform binaries out of the mod. Treat Lua mods as code and install them only from authors you trust.

The [Blender Game Library](blender-addon.md#place-assets-from-the-installed-pc-game) exports references to installed assets. The GLB stores props, pickups and outfits in `extras.obm_assets` and character selections in the actor node's `extras.appearance`. Each reference names the mission, object kind, geometry number and original name. Props add a row-major Blender world matrix in metres and a collision flag. Repeated placements can share a model. Inventory and disguise scripts look up templates by name, so same-named templates are shared. The engine's texture and mesh limits still apply.
