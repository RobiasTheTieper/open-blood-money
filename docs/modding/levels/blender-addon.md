# Open Blood Money Blender Level Editor

Use Blender 4.2 or newer to export [standalone levels](packages.md) and playtest them in an isolated user directory. The extension also supports campaign edits.

## 1. Installation

### Live developer install (recommended)

Links `tools/port/blender_addon/openblood_blender` directly into Blender 4.2's user extensions directory (`~/.config/blender/4.2/extensions/user_default/openblood_blender` on Linux) so edits take effect immediately on reload:

```bash
python3 tools/port/blender_addon/install_dev.py
```

Or build a distributable Blender 4.2+ `.zip` package (installable via *Edit → Preferences → Get Extensions → Install from Disk*):

```bash
python3 tools/port/blender_addon/install_dev.py --zip build/openblood_blender.zip
```

Then enable **Open Blood Money Level Editor** in *Edit → Preferences → Add-ons*, open the **3D Viewport Sidebar (`N`)**, and select the **Open Blood Money** tab.

Set **Open Blood Money Repo** to the source checkout. Standalone export uses the repository’s Python tools inside Blender. For **Playtest Mod**, also set **Steam installation** and **Open Blood Money Executable**. Players only need the mod and their installed game.

A level can also be built by a Python script and exported, photographed and tested without opening Blender. See [Build and test a level from the command line](command-line.md).

### Mission & Playtest

* Use **Create & Place → Game Library** to place models from the installed game. The mod only saves references for these assets.
* **Edit Mission Graph** opens a node editor for the current scene. Use **Shift+A** to add events and actions, and connect **Next** to **After**. Each event starts a single ordered chain. Events include start, elapsed time, entering a room, a body being found, a target going down and all targets going down. **Flag** sets a named value and **Require** stops the chain until that flag has been set. Flags reset on a mission reload.
* For example, connect **Enter Room** to **Patrol**, pick the room and NPC, and choose a curve with 2 to 64 control points. The game pathfinder handles travel between them. **Move**, **Stop Patrol** and **Animation** give other ways to direct a character. Move, Stop Patrol and Patrol take over from the actor's current routine. Use the editor type selector to return to the 3D viewport.
* **Point lights** illuminate static scenery in Cycles. Use GI lightmaps on broad floors and walls to capture shadows between vertices.

### Bake lighting in a custom level

1. In Object Mode, place Blender lights and set their colour and power. Use **Open Blood Money → Bake Lighting**. Cycles uses the scene world and visible static lights. Keep switchable lights marked **Dynamic**.
2. Enable **High-detail surfaces** and choose **GI Lightmap**. Start with a 2048 atlas, 64 samples, **Indirect Light**, four diffuse bounces and **Denoise**. Denoising runs the Blender compositor and replaces Render Result. **Shadow Fill** lifts dark areas. **Light Scale** controls exposure. **Contact Shadows** adds an ambient occlusion pass with the reach set by **Contact Distance**. Set it to zero for Cycles lighting alone.
3. Select a room's floors and walls and click **Bake Selected**. Other visible scenery casts shadows and contributes bounced light. **Bake Visible** processes all eligible scenery. The add-on separates non-shadow-casting receivers and splits oversized groups across atlases. Bake separate selections for more detail in large levels. Ceilings hidden by Interior View still participate. Moving doors, navigation, room boxes and character previews stay out of the bake.
4. Save the Blender file and use **Playtest Mod** to check the full-resolution lighting with the original materials, normal maps and emission. **View Lighting** shows a fast corner-sampled preview. The Image Editor can display the packed `OBM GI` images. **Export Mod** embeds each atlas once in the GLB. A 2048 atlas uses 16 MiB of the decoded texture budget and a 4096 atlas uses 64 MiB. Players need no baking tools.

The add-on unwraps a temporary copy of the editable mesh and stores the result in `OBM Baked UV`. For topology-changing modifiers, apply them to a static copy first. **Clear** removes the selected objects' lightmap bindings, generated UVs and `OBM Baked Light` colours. Other users of the same atlas keep their lighting. It also removes the reflections of selected room volumes, or all of them with **Selected Only** off.

#### Bake again after a change

A bake keeps its results in a folder named `bake_cache` beside the Blender file, so save the file first. The next bake compares the scene with the one it kept and renews only the light that a change can have reached: surfaces that see something that came, went or moved, surfaces whose way to a lamp it crossed, what a changed lamp lights, and what those surfaces light in turn. The rest keeps its light. The message at the end tells how much was baked, such as `38% of it anew` or `Nothing had changed`.

- Bake the whole level again after an edit. There is no need to select the rooms it affects.
- Changes that make less than about 1% of the light in a place are left out, and new and old light have different noise. Turn **Only What Changed** off for the last bake of a level.
- Other settings, such as the samples or the sky, start over. So does a change of a quarter of the level's surface.
- **Bake Cache** names another folder. It never holds more than 4 GB, and it can be deleted at any time.

A script that bakes a scene in several steps can compare it once for all of them, and use the same test for light that it bakes itself:

```python
from bl_ext.user_default.openblood_blender import lighting, rebake

with rebake.hold(bpy.context, list(lighting.surfaces(bpy.context))) as session:
    for room in rooms:
        select(room)
        bpy.ops.obm.bake_lighting(selected_only=True)
    # Loose faces: the corners of all, how many each face has, a normal for each corner and for each face.
    known = session.loose("small things", corners, counts, normals, face_normals, "what else decides the light")
    known.light[...] = my_bake(known.todo)   # only the faces in todo need it
    known.save()
```

Nothing in the scene may change inside `hold`.

#### Faces that come out black

The game draws the faces of a level from both sides, but light falls on their front alone. A face that is the wrong way round is black in a bake, although it looks right in Blender. A warning at the end of a bake names such objects, and **Diagnostics → Inspect Scene** lists them. **Turn Wrong Faces** turns those of the selected objects. With a navmesh in the scene only faces that can be seen from it count.

#### Reflections

With **High-detail surfaces** and **GI Lightmap**, a bake also renders what each room looks like from its middle, so that polished floors, metal, varnish and glass reflect the room and its lamps. **Reflections** turns this off and **Reflection Size** sets the pixels along one side of the picture. The default of 256 uses 384 KiB of the decoded texture budget for each room, and 512 uses 1.5 MiB. **Bake Reflections Only** renders the pictures again and keeps the baked light. Scripts can call `bpy.ops.obm.bake_reflections()`.

* Every room volume near the baked scenery gets one picture, and scenery outside all the volumes shares one more. Walls reflect the room they face. The picture is fitted to the room volume, so make the volume match the walls and split a floor at doorways. Reflections of furniture and hanging lamps shift slightly as the player moves, and characters and moving doors do not appear in them.
* The viewpoint is 1.6 m above the middle of the floor, or the closest free place. To choose another, add an empty named `probe_` and anything else inside the volume, for example `probe_Hall`. Outside the volumes, the player start or such an empty sets the viewpoint.
* A wet street or a courtyard needs a picture of its own to mirror the houses in the right place. Add an empty named `probe_`, set its **Display As** to **Cube** and scale it until the cube touches the fronts and the ground. Cut long floors where two such cubes meet.
* Glowing materials and visible lamps show up at their real size. For a lamp that only stands in for a modelled one, turn off **Object Properties → Visibility → Ray Visibility → Glossy** to keep it out of the reflections. This also works for scenery.
* Reflections fade out between a roughness of 0.55 and 0.75, and rougher surfaces use the baked light alone. Baked shadows also darken reflections. Metal baked with an older version of the add-on has black light, so bake it again.
* **Bake Reflections Only** also works for scenery with **Vertex** lighting.

**Vertex** mode stores lighting at face corners and works with the legacy renderer. It suits small props and distant scenery. Each baked mesh needs local, single-user data because two instances can receive different light. Use **Object → Relations → Make Single User → Object & Data** for linked duplicates.

The game draws moving character shadows separately. Leave shadow detail enabled in the game. The strongest downward-facing Blender Sun sets the direction for the whole level. Levels with only local lights use a fixed overhead direction. Point lights can cast baked shadows on scenery but do not each project a moving shadow.

### Detailed surfaces and rooms

Select one static mesh and choose **Bake Lighting → Bake Active to Texture** for shadows smaller than a face. Start with 512 or 1024 pixels. The operator unwraps a private mesh, runs Cycles and packs one image containing the material and light. Save the Blender project to retain it. Large images count towards the level texture budget. Other vertex bakes skip this mesh.

**Restore Pre-bake Mesh** switches back to the original geometry, materials and UVs. Restore before making further mesh edits. The bake flattens the material into an opaque image. Use vertex lighting for game surface references or surfaces that need transparency. Apply modifiers to a static copy before baking.

* For a wet pavement or window, place the 3D cursor where the reflection will be viewed. Choose **Add Light Probe at Cursor → Reflection viewpoint**, select the surface and assign that probe under **Reflection viewpoint**. Cycles uses a temporary camera at the probe when baking. The reflection stays fixed as the player moves.
* **Character fill** samples nearby baked vertex colours into an editable dynamic point light. These lights share the level's 16 dynamic light slots.
* Set the time, weather intensity, haze and fog distance for the level. **Custom Sky Colours** replaces the sky that comes with the time of day by three colours: zenith, horizon and below the horizon. Haze adjusts contrast and saturation. Distance fog uses the port's camera fog and ramps from 10% of the chosen distance to full fog. A zero distance restores the scene default.
* On a room, enable **Local atmosphere** for a tint, weather shelter, local haze and fog. The smallest enclosing volume at the player's feet wins. **Add Room Ambience** creates an editable looping emitter at the room centre.

### Playtest diagnostics

Use **Diagnostics → Inspect Scene** for checks in Blender. Select a door and enable **Preview swing and clearance** to scrub both directions. The overlay leaves the original mesh in place. The obstruction check samples the swing against scenery and can flag intentional intersections. Use **Show Collision** to see solid geometry. [`level.py check`](testing.md#check) finds more in the exported level: doorways that are too narrow for 47, places he cannot get to and how close the level is to the engine's limits.

**Test Level** exports a disposable copy and launches the configured port with a separate profile and a local debug server. Choose how many seconds to observe NPC patrols. Longer periods help with long routes and can also serve as a stability test. The runner takes inventory and map readings, observes actors, teleports to interaction points, records the available actions and exercises door controllers. Its optional escape check simulates target events inside the test mission only, then tries the real exit. Required extra objectives can prevent escape. These checks do not establish that a normal playthrough can reach each point or complete every objective.

Use the filter or page controls to find a result. The selection icon jumps to its Blender object. **Open Test Report** opens the test folder. `progress.json` indexes screenshots by object and stage. The folder also contains the plan, engine log, runner log and isolated profile with any crash report. Test directories remain available until removed.

### Live editing

1. Save your project. Enable **Mission & Playtest → Live playtest**, then launch **Playtest Mod**. Use **Connect Live** after the level loads. The [debug server](../../development/port/debug-server.md) accepts Lua from local processes. Keep it off outside playtests. Opening a Blender file does not start a connection.
2. Move an NPC, furniture mesh, library prop or interactive fixture in Blender. Live playtests give the objects independent transforms. The viewport shows NPC positions, behaviour and state. **Use Live Position** copies the selected object's current position back into the scene. The simulation continues, so an NPC with a route can leave its new position.
3. For an NPC, choose **Search Actor Animations** and **Play in Game**. This uses the selected character’s loaded clips and the game camera. **Release Camera & Actor** restores gameplay. The Blender patrol timeline remains an approximation.
4. **Auto-reload Lua** watches linked Actor Lua and On Use text blocks, the scene Lua snippet and the exported playtest `mission.lua`. A reload resets Lua state. Use **Reload Logic** after editing node graphs. Keep permanent edits in the Blender source. Regeneration replaces the playtest script, with a copy in `live/<level>/previous-mission.lua` under the configured build directory.
5. For rotation, scale, cutouts, new or renamed objects, and modified meshes, use **Reload Geometry & Navigation**. If the walkable area changed, run **Auto-Generate Walkable Navmesh** first. The game restarts the scene at the current player position. Mission progress and NPC states reset. Move to a safe floor before removing the one beneath the player.

Use **Disconnect** when finished. **Export Mod** always omits editor markers and live-only moving meshes, even with Live playtest checked. A playtest export is separate from the distributable mod.

**Walk from Cursor** starts Blender's walk tool at eye height. **Play from Active** launches the game at the active object's origin. Place a marker on the floor when testing a specific approach.

For large maps choose **Movable scenery → Selected at launch** before starting. Select only the props you intend to move so the other meshes can stay batched. After connecting, the following controls are available.

* **View in Game** sends the current viewport pose. **Show Game Frame** loads an actual game capture into an Image Editor. **Update Frame Every Second** refreshes it while connected. **Release Camera** hands the view back to the player. **Select in Crosshair** picks the actor or object at the camera ray. Combined world meshes use the nearest Blender surface at the hit point.
* **Push Light** updates a selected dynamic lamp. **Preview Sky** samples the new environment at the current player location. Reload logic to update room transitions permanently for this session.
* **Push Mesh & Material** replaces one movable decorative object with a temporary GLB. The fast path supports a single material and no collision. Use **Revert Preview** to return to the exported version or reload geometry for edits to solids, multiple materials and navigation.
* **Mark Position** and **Return to Mark** move just the player. **Save Poses & Doors** captures player position and facing, living NPC positions and door states. These remain session-local. AI can continue moving after restore. Objective state, inventory, elapsed time and arbitrary Lua state continue uninterrupted.
* **Record Route** samples the player's position until stopped. **Replay Route** moves the player along those samples. It reproduces a path for inspection and skips input and pathfinding. The latest recording is kept in `live/<level>/route.json`.

### Architecture and materials

* In Object Mode, press **N → Open Blood Money → Interior View** for textured solid shading. This hides generated ceiling slabs, outlines room volumes and simplifies the navigation grid. **Show Ceilings** brings the slabs and grid back. New custom levels and newly created level workspaces start in Interior View. Shared upper floors stay visible. The view uses a temporary viewport mask on generated shells. Leave the modifier unapplied so navigation and export can use the complete building.

* In top view, position the 3D cursor at the desired floor elevation. A Blender reference image can serve as the floor plan. Set **Grid** and **Height**, click **Draw Room**, then click two opposite corners. The rectangle measures the outside walls. Each side needs at least 2.5 m. Press Esc to cancel.
* Place the cursor within 80 cm of a generated wall, away from corners. **Door** and **Window** cut editable Boolean openings. A door can stand alone if no wall is nearby. A window is an open frame with a 90 cm sill. For glass, put a thin pane with a see-through material in it and tick **Breakable** if shots should shatter it. Move the frame or panel to slide the opening along the wall. Use **Snap Selection** to fit it to another wall. Adjacent rooms share the same cutter when their walls meet.
* Select stairs, a room or a group of architectural pieces and use **Snap Selection** to align nearby faces, falling back to the grid. Regenerate navigation after joining rooms or changing floor elevations.
* To reuse a building, select its room volumes and any contents you want to keep. Position the cursor at the desired origin and choose **Save Selection as Prefab**. This stores a Blender collection asset. **Place Editable Copy** creates independent geometry at the cursor with local links. For another project, append the collection from the source Blender file and choose it in the prefab picker. Include referenced objects when saving a prefab.
* In **Game Materials**, choose an installed mission and optionally filter by texture name or number. Click **Browse Game Materials**, select a mesh and use the button under a thumbnail to replace its active material slot. Use UV-mapped meshes. The local Blender preview may contain textures. The exported mod references the mission and texture ID and loads them from the player's game.
* A material's **Surface** decides footsteps, bullet holes, debris and impact sounds. **By Name** works it out from the material's name and shows what it found. Installed game textures keep their own type.
* On a solid mesh, **Sight** says whether people see through it: by its material, never (frosted glass, a dense hedge) or always (railings modelled as a solid sheet). Untick **Stops Shots** on an invisible barrier that only keeps people in. **Breakable** is for flat objects such as windows and skylights. Make each pane an object of its own. Tick **Railing** on a solid railing of 0.7 to 1.05 m, and 47 can push people and throw bodies over it.
* The game draws a room only while an opening leads to it from the camera, so give every room of a large building a room volume. Doorways and windows between them are found by themselves. For an L-shaped room, set **Part of Room** on the second volume to the name of the first. **Area Only** names a part of a room, such as the space behind a counter, for permissions and scripts. [Rooms](packages.md#rooms) has the details.
* The pause map and minimap are drawn from the level while **Pause Map** is on (**Mission Studio & Overlays**). Floors are found from the rooms. To name them yourself, put the 3D cursor at each floor's height and use **Create & Place → Map Floor**.

### NPC routines and room permissions

The **Gameplay Prefabs** buttons place editable fixtures at the cursor. The reception counter includes staff and queue stations, the street lamp includes a switch and the telephone includes an editable Lua response. Select one actor and stations for a job template. For a conversation, choose two actors and optionally two stations close enough for dialogue. Gathering uses one station per participant when stations are selected.

Use **At Time** to wait for an elapsed mission second. **Meet** waits for the specified number of stationary participants on a shared channel, with a timeout. **On alert** on the start node specifies pause, restart, stop or continue when the game permits the routine to run. The timeline estimates walking and timed steps. Live gameplay determines reaction lengths and synchronisation.

Mission graphs can start with **Use** on a door, switch, container or lift. An existing Lua handler can veto the event by returning false. Connect a condition's true and false outputs to separate chains. Conditions read flags, inventory item names and counter thresholds. Actions can change counters, signal actors, operate doors, wait or display dialogue. During live editing the last executed node shows its value before the action ran.

Select the prop that an NPC should use and put the cursor on a reachable spot beside it. **Chair**, **Desk** and **Point** create interaction points. A point attached to a prop follows it. Orient the local +Y axis to set the actor’s facing. Assign an appropriate clip on the Visit step for sitting or working.

Select the NPC and click **Edit Routine Nodes**. Connect **Start Routine** to a chain of **Routine Step** nodes via **Next → After**. Add steps with Shift+A and use **Loop** on Start to repeat. **Visit** moves to a station, **Wait** pauses and **Animation** plays a named clip. **Say** turns towards another NPC and displays a subtitle. **Signal** and **Await** synchronise actors by matching channel names. Every listener consumes its own count of signals. Use matching signals on both sides of a conversation so neither speaker leaves early.

For example, one actor can Visit the desk, Signal `ready`, Await `report`, Say a reply and Signal `done`. The other can Visit, Await `ready`, Say the report, Signal `report` and Await `done`. An unmatched Await keeps waiting. Linked Actor Lua takes precedence over nodes, which take precedence over a patrol curve. **Create Actor Lua** copies the active routine into editable Lua.

Select a room volume to set its **Security Zone**. Enable **Show security zones** for colour overlays. For a non-public room, enable **Choose allowed disguises** and check the suit or placed outfits that grant access. An empty custom list excludes everyone. Without a custom list the normal zone rules apply.

---

## 2. Three Supported Workflows

### Workflow A — Edit Any Existing PS2 Campaign Mission (`M00`–`M13` + `HIDEOUT`)

1. In the **Open Blood Money** sidebar, switch mode to **PS2 Campaign Mission**, pick any mission (`M00`–`M13` or `HIDEOUT`), and click **Import PS2 Mission from ISO**.
2. The importer decodes the PS2 archive directly into Blender metres (1 Blender metre = 100 Glacier cm) with original `.TEX` textures and organized Outliner collections:
   - `PS2_Architecture` — room shells & static building meshes (**Phase 2A** editable)
   - `PS2_Doors` — stock `SingleDoor` / `MultiDoor` nodes (move, rotate, change lock/state/auto-close, or **Safe Delete**)
   - `PS2_Props` — stock movable props (move, rotate, or **Safe Delete**)
   - `PS2_Guards` & `PS2_Patrols` — all campaign guards/actors **plus** their original `PathFollower` → `ZLIST.GeomList` patrol splines as editable Blender Curves (**Phase 2B**)
   - `PS2_Navmesh` — hidden-by-default preview of the mission's `Pathfinder4` navigation surface
3. **Edit directly in Blender**:
   - Move/rotate doors, props, or guards with standard `G` / `R` transforms.
   - Click **Hide Shell** to hide a stock building mesh without shifting `GMS` REFs.
   - Edit a PS2 building mesh in Edit Mode and click **Mark Edited** to rebuild its `.PRM` strips and `.OCT` collision/bounds trees in place.
   - Edit any stock guard's `PS2_Patrols` curve vertices in Edit Mode (or switch Loop/Ping-Pong and Walk/Run) to patch their stock waypoints in both `PRP` and `GMS`.
   - Add brand-new Blender meshes (auto-exported as embedded GLB props), new patrolling guards, weapons/pickups, CCTV cameras, disguises, triggers, and sandbox devices.
4. Click **Build & Playtest** (or **Play From Cursor**).

### Workflow B — Create a Brand-New Custom Level from Scratch

1. Click **New Blood Money Level** to create a playable room, Agent 47 spawn, target, patrolling guard with a Blender Curve spline, exit, and point light.
2. Add geometry, room volumes, a navigation mesh and actors. Use **Generate from Geometry** after editing floors or moving solid props.
3. Edit the briefing on the mission card, choose a **Picture** for the launcher and the loading screen under **Rules & Briefing**, and connect mission events in the node editor. Set patrol curves for moving actors.
4. Choose **Playtest Mod** or **Play From Cursor**. **Export Mod** saves an editable folder with `mod.json`, GLB, Lua and authored sounds. It optionally writes a ZIP for distribution.
5. For a live session, edit the mission and use **Reload Logic**. Geometry changes take effect on the next launch.

Use **Refresh Map Budget** for a scene estimate. After **Export Mod**, **Last export** shows the final triangle allowance after room bounds, decoded texture usage and GLB file size. The exporter checks the [standalone world limits](packages.md).

### High-detail surfaces

In **Export & Playtest**, enable **High-detail surfaces** to render evaluated Blender meshes with their normals, baked lighting, metallic and roughness values, clear coat and texture detail. The setting is saved per scene and applies to playtests and exports. Leave it off for older ports. Bake the lighting: lamps light standard surfaces on their own, but an unbaked high-detail surface only gets the light of the sky.

Use Principled BSDF and the first UV set. Connect PNG textures directly, or use a Normal Map node for a tangent-space normal map. For a subtle relief effect you can also feed the base colour image into a Bump node. Bake procedural patterns to images before exporting. Surfaces reflect their room if [reflections](#reflections) are baked, and otherwise a plain model of sky and ground.

For solid objects the exporter creates a temporary collision copy without Bevel or Weighted Normal modifiers. It keeps the original door controller and pivot. For dense geometry with detail already applied, turn off collision and place simpler **COL** meshes. Check that the player can still walk through doorways and around props in **Test Level**.

For sharper baked shadows on a flat floor, keep a simple copy as collision geometry and disable collision on the detailed visible surface. Subdivide only where the light changes, then bake again. This keeps the collision mesh small.

#### Place assets from the installed PC game

Set **Steam installation** and **Open Blood Money Executable** in the extension preferences. In the 3D Viewport, press **N**, open **Open Blood Money** and choose **Open Level Workspace**. The first time, Blender copies your layout and adds an Asset Browser below a textured viewport. Save your Blender project to keep this workspace.

1. Open **Create & Place → Game Library**. On a fresh installation, click **Build Library** once. Blender indexes the installed missions and hideout in the background. Repeat after changing installations. This prepares a local browser cache and adds no build step to the level.
2. Select **Open Blood Money** in the Asset Browser and keep the import method on **Append**. Browse by category and mission, or search by name. Repeated models are grouped within each mission. Entries without visible geometry are omitted.
3. Choose **Drop characters as** to set the role for the next character, then drag a thumbnail into the viewport. A new character starts idle. Assign patrols and Lua in your level. The first drop from each mission can take a few seconds while the extension reads the game files.
4. Use **Preview NPCs** to refresh visible characters in an older project. Characters appear in their rest pose. Use **Playtest Mod** to see them move.

The sidebar search also works without indexing. Leave **Source** on **All missions** or choose a single mission or the hideout.

- Click **Find a Prop** and search by name or mission. The number distinguishes objects that share a name. Move, rotate or scale the preview and set **Collision** under **Selected Object**. Hide it to leave it out of the export.
- Click **Civilian**, **Guard**, **Target**, **Pickup** or **Outfit** in the library to search and add a marker at the 3D cursor. The character's role and patrol come from your level. The search chooses the appearance.
- To change a marker you already placed, select it and use **Choose Character**, **Choose Pickup** or **Choose Outfit** in **Selected Object**. Changing **Source** only filters the next search.

Props are static. Mesh edits to a preview stay in Blender. Choosing a different appearance preserves the marker's role, patrol and Lua. If a model is unavailable the marker can still appear as a placeholder. Replace older prop previews that lack a source ID. Campaign editing still uses the selected campaign's templates.

**Distribute only the exported mod.** It stores game asset references and placements. The editable `.blend` can contain packed preview textures. Keep it and the local thumbnail cache private. On Windows the cache is in `%LOCALAPPDATA%\Open Blood Money\Blender\Game Library`.

#### Connect floors and check access

Use **Create & Place → Walkable Areas → Generate from Geometry** after changes to the layout. The generator samples solid surfaces at multiple heights and checks slope, wall clearance and headroom. It reserves space around solid library props and containers. For furniture that you model yourself, tick **Furniture / Obstacle** under **Selected Object**. Untick **Solid Collision** on decorative meshes.

- **Stack Above** on a generated room adds a staircase when space permits. A Boolean modifier cuts the opening in the lower ceiling. Compact rooms and rooms without a generated shell get a ladder. NPCs use walkable stairs and ramps. Ladders and scripted lifts are player connections.
- **Stairs / Ramp** places a flight at the cursor. Adjust width, run and rise in **Adjust Last Operation**. Turn off **Visible treads** for a plain ramp. Provide an opening and a landing at each end. Regenerate navigation after placement.
- The visible `nav_Auto` mesh takes precedence over hand-authored navigation. Hide it to use manual navigation again. Generating replaces the previous automatic mesh, including edits to it. Level floor is merged into large pieces, so the 10,000 triangles a level can have cover a big building. **Navigation Grid** is the spacing of the floor samples. Use a smaller one for narrow doorways.
- **Check Routes & Access** refreshes **Diagnostics**. With overlays enabled, **Reachability** marks connected surfaces green, isolated surfaces red and broken stops with a red cross. **Collision** draws solid mesh edges in blue. Recheck after moving actors or editing curves.

#### Draw and preview a patrol

Select an NPC and click **Draw Patrol on Floor**. Click the walkable surface for each stop. Shift-click picks the next floor below the first hit. Backspace removes the last point, Enter finishes and Esc cancels. Drawing a new route replaces the actor’s curve assignment and clears old stop actions. Use **Edit Spline** to adjust the existing route instead.

In **Selected Object → Waypoint actions**, click a numbered stop to set a wait, a look around or a precise arrival. Enable **Animate Patrols** and scrub the timeline or press Space. The spawn marker stays put. An animated copy previews the route, waits, pace and turns. The preview approximates gait and travel time and does not execute custom Lua. Use **Playtest Mod** for the game’s animation and AI.

#### Add interactive objects

Under **Create & Place → Interactions**, select a type, then edit it under **Selected Object**.

- Place an **Outfit** from the library to create a clothing bundle. The game supplies its pickup name and change animation. A marker without a chosen outfit holds 47's own suit, which he can put on only after changing out of it. Use `obm.world.place_disguise(outfit, x, y, z)` to place another bundle from Lua. The older `obm.player.set_disguise` applies an immediate costume change.
- Place a **Door** in an opening. New doors swing away from whoever opens them; **Swings** keeps a door such as a vault or a cupboard to one side, which also helps where the open leaf would block a passage. Under **Opening**, choose **Left hinge** (local −X), **Right hinge** (+X) or **Double doors**. Centre the mesh on the opening. For a pair, model both leaves in one mesh with a seam at local X = 0. Keep each handle and panel on its own side. The engine rotates each leaf and its collision together.
- Existing sliding doors keep **Sliding** and their signed local X travel. All doors support a starting state and automatic closing delay. Approaching actors can open unlocked doors. Closing waits until the doorway clears. Set **On Use Lua** to intercept the action before it starts.
- Add a **Switch** and use the target eyedropper to connect a door, dynamic light or elevator. **Links** shows the connection in the viewport. For a locked door, select **Unlock and Open**. **One Use** disables the switch after success.
- Place an **Elevator** at its lowest landing and set the floor count, spacing and travel speed. Leave the shaft clear and provide a walkable landing at each stop. Use the nearest prompt to call or ride the cab. The add-on makes a plain cab. Parent meshes to the elevator to use your own: they are modelled at the lowest landing and replace it.
- Choose a **Container** style and capacity. 47 drags a body there and uses it to hide the body for good; at a crate, dumpster or freezer he heaves it in, so place the object in the middle of the model and leave a metre free in front. A closet also supports player hiding. Use the interaction again to leave.
- Containers, security cameras, climbables, devices and accidents come with a plain model. Tick **Own Model** when the level has a model of its own at that place, such as a wardrobe or a laundry basket.
- **Create On Use Lua** adds an editable Blender text block. It receives `item`, `player`, `action` and per-object `state`. Return `false` to cancel the default interaction. A **Lua Only** switch runs the script by itself.
- **Save Preset to Current File** creates a Blender asset with the settings and shared Lua text. Select **Current File** in the Asset Browser to place another copy. Reconnect its target after placement.

A level can have several **Exit** markers, which all open when the last target is down. With one its name in Lua is `Exit`, with more it is `Exit_` and the marker's name. `ctx.exit` tells an `exit` handler which one 47 used.

#### Let NPCs use furniture

1. In a custom level, place a **Chair** from **Gameplay Prefabs**. The child **Seat approach** marks where the actor begins the turn and sit animation.
2. Select the chair and one or more NPCs with no assigned Actor Lua or routine. Click **Use Object** under **Gameplay Prefabs**. The generated routine loops by default. Select an NPC and choose **Edit Routine Nodes** to change the timing or turn off **Loop**.
3. For an existing routine, add a **Routine Step**, choose **Use Object** and assign the station. **Use for** sets the idle duration. **Wait up to** includes queue and walking time. **Visit** still moves to the marker without claiming it.
4. **Playtest Mod** to watch the actors take turns. The timeline estimates walking and idle time. Queue time and animation transitions depend on the live scene.

To use your own mesh, select it, place the 3D cursor at the approach and add an interaction point. Choose its **NPC Smart Object** activity in the inspector. Place the point on walkable ground with local +Y facing the object. For the seated presets, put it 0.70 m in front of the centre of the seat. Moving the parent moves its marker.

Choose **Custom Animations** for separate **Enter**, **Idle** and **Exit** clips. In a live playtest, choose a **Sample NPC** and search its available clips. Leave unneeded phases blank. The marker's Blender name is its [Lua interaction ID](../api.md#obminteractions). The presets animate characters only. Supply any cups, boxes or other hand props separately.

#### Script an actor

New standalone NPCs start idle. **AI Role** controls game classification and the map icon. The starter room includes one guard with a curve to illustrate how to author movement.

1. Select the actor and use **Edit Spline** to create a route. Choose **Loop** or **Back & Forth**, and **Walk** or **Run**. Use **Stop Action** for a wait, a look around or a closer approach. Stop 0 is the first point, including when it sits at the spawn.
2. The **AI Role** selects a shared game script. Guards and police use `Alllevels_Armed` and respond to witnessed crimes. Other roles use `Alllevels_Civilian`. Room permissions set the game's trespassing state. Lua controls patrols and pauses them during native reactions. Custom updates can check `obm.ai.state(actor).routine_ready`.
3. **Export Mod** and **Playtest Mod** generate editable routines in `mission.lua`. An actor without a curve or script stays where placed until given an order. Use the mission graph to change a routine on an event.
4. For custom code, click **Create Actor Lua**. This copies the current routine into a Blender text block. Open the named block in the **Text Editor**. The linked text takes precedence over future curve edits. Unlink **Actor Lua** to use the curve again.
4. Save the Blender project to retain your text and use **Reload Logic** during a live playtest to restart mission logic. Keep lasting changes in Blender because exporting again replaces the generated file.

The text runs at mission start with `actor` (the runtime reference) and `mission` (the mission instance). It can return a function that runs every awake frame. For example, this routine walks to a position once, five seconds after the actor wakes.

```lua
local elapsed = 0
local sent = false
return function(actor, dt, state)
  elapsed = elapsed + dt
  if elapsed >= 5 and not sent then
    obm.ai.go_to(actor, 100, 0, 250, false)
    sent = true
  end
end
```

The example uses game coordinates in centimetres, with Y pointing up. See the [Lua API](../api.md) for movement and actor state.

#### Write larger scripts

For more than a snippet, keep your Lua modules in a folder and name it under **Mission Studio & Overlays → Mod Files**. It is copied into every export and playtest, with sounds and pictures. **Custom Lua Snippet** then only starts them, with `require("story").start(level)`. `level` reaches the doors, lights, switches, people and objectives that you placed in Blender by name. [Custom Lua in a Blender level](mission-script.md#custom-lua-in-a-blender-level) describes it, and the [scripted level](../../../tools/port/scene/examples/scripted_level/scene.py) uses it.

#### Animate people

**Animations** in the sidebar adds 47 with the game's skeleton, copies the game's animations onto him to look at, and makes new ones for him and everybody else. The level's export writes them into the mod's `animations` folder. See [Animations](../animations.md).

### Workflow C — Port an External Game Level (e.g. `de_dust2`, CS/Source, FBX, OBJ, glTF)

1. Import any 3D map via standard Blender *File → Import* (`.glb`/`.gltf`, `.fbx`, `.obj`, `.blend`, or community BSP importers).
2. Click **Toggle 180 cm Agent 47 Scale Guide** to visually verify proportions against Agent 47's exact height.
3. Adjust **Map Scale Multiplier** in the **External Map Porter** panel (for example, `2.8` if a model was authored small), then click **Prepare External Map for Blood Money**. The wizard automatically:
   - Scales and grounds the entire hierarchy near `Z = 0` and marks world meshes with collision.
   - Audits triangle/mesh/texture counts against Glacier's limits (`< 2048` texture IDs) and packs referenced textures.
   - Creates an enveloping outdoor `ROOM` volume and directional point light.
   - Builds a **Recast-style multi-layer heightfield navmesh** (`nav_Auto`) that respects slope limits, 1.75 m headroom, and multi-elevation overpasses (such as Dust2's Catwalk over CT Mid) while guaranteeing ≥ 1.65 m vertical layer separation for Glacier's `Pathfinder4`.
   - Places starter **Start**, **Target**, and **Exit** markers directly on valid walkable navmesh vertices.
4. Add guards with patrol curves, pickups, disguises, CCTV, or tweak `nav_Auto` in Edit Mode, then click **Playtest Mod**.

---

## 3. Coordinate & Unit Mapping

The add-on handles all coordinate conversions automatically (`coords.py`):

- **Units**: `1.0` Blender metre = `100.0` Glacier centimetres.
- **Axes**: Blender `(X, Y, Z)` (Z-up) ↔ Glacier `(X * 100, Z * 100, Y * 100)` (Y-up, with Y and Z exchanged).
- **Orientation**: Actor/marker objects face local `+Y` in Blender (matching `gltf_level` markers), while imported PS2 doors/props preserve exact Glacier yaw round-tripping.

## 4. Automated Verification

Run the coordinate tests with Python. For live integration checks, install the extension and point `OPENBLOOD_BLENDER` to Blender. The campaign tests also require the PAL ISO.

```bash
python3 tools/port/tests/blender_addon_test.py
```

For a local installation, `install_dev.py --version` selects the Blender version (default 4.2) and `--copy` installs a copy.
