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

### Mission & Playtest

* Use **Create & Place → Game Library** to place models from the installed game. The mod only saves references for these assets.
* **Edit Mission Graph** opens a node editor for the current scene. Use **Shift+A** to add events and actions, and connect **Next** to **After**. Each event starts a single ordered chain. Events include start, elapsed time, entering a room, a body being found, a target going down and all targets going down. **Flag** sets a named value and **Require** stops the chain until that flag has been set. Flags reset on a mission reload.
* For example, connect **Enter Room** to **Patrol**, pick the room and NPC, and choose a curve with 2 to 64 control points. The game pathfinder handles travel between them. **Move**, **Stop Patrol** and **Animation** give other ways to direct a character. Move, Stop Patrol and Patrol take over from the actor's current routine. Use the editor type selector to return to the 3D viewport.
* **Point lights** affect vertex colours. Subdivide large surfaces to give lighting more detail. Use embedded PNG images for textures.
### Live editing

1. Save your project. Enable **Mission & Playtest → Live playtest**, then launch **Playtest Mod**. Use **Connect Live** after the level loads. The [debug server](../../development/port/debug-server.md) accepts Lua from local processes. Keep it off outside playtests. Opening a Blender file does not start a connection.
2. Move an NPC, furniture mesh, library prop or interactive fixture in Blender. Live playtests give the objects independent transforms. The viewport shows NPC positions, behaviour and state. **Use Live Position** copies the selected object's current position back into the scene. The simulation continues, so an NPC with a route can leave its new position.
3. For an NPC, choose **Search Actor Animations** and **Play in Game**. This uses the selected character’s loaded clips and the game camera. **Release Camera & Actor** restores gameplay. The Blender patrol timeline remains an approximation.
4. **Auto-reload Lua** watches linked Actor Lua and On Use text blocks, the scene Lua snippet and the exported playtest `mission.lua`. A reload resets Lua state. Use **Reload Logic** after editing node graphs. Keep permanent edits in the Blender source. Regeneration replaces the playtest script, with a copy in `live/<level>/previous-mission.lua` under the configured build directory.
5. For rotation, scale, cutouts, new or renamed objects, and modified meshes, use **Reload Geometry & Navigation**. If the walkable area changed, run **Auto-Generate Walkable Navmesh** first. The game restarts the scene at the current player position. Mission progress and NPC states reset. Move to a safe floor before removing the one beneath the player.

Use **Disconnect** when finished. **Export Mod** always omits editor markers and live-only moving meshes, even with Live playtest checked. A playtest export is separate from the distributable mod.

### Architecture and materials

* In Object Mode, press **N → Open Blood Money → Interior View** for textured solid shading. This hides generated ceiling slabs, outlines room volumes and simplifies the navigation grid. **Show Ceilings** brings the slabs and grid back. New custom levels and newly created level workspaces start in Interior View. Shared upper floors stay visible. The view uses a temporary viewport mask on generated shells. Leave the modifier unapplied so navigation and export can use the complete building.

* In top view, position the 3D cursor at the desired floor elevation. A Blender reference image can serve as the floor plan. Set **Grid** and **Height**, click **Draw Room**, then click two opposite corners. The rectangle measures the outside walls. Each side needs at least 2.5 m. Press Esc to cancel.
* Place the cursor within 80 cm of a generated wall, away from corners. **Door** and **Window** cut editable Boolean openings. A door can stand alone if no wall is nearby. A window is an open frame with a 90 cm sill. Move the frame or panel to slide the opening along the wall. Use **Snap Selection** to fit it to another wall. Adjacent rooms share the same cutter when their walls meet.
* Select stairs, a room or a group of architectural pieces and use **Snap Selection** to align nearby faces, falling back to the grid. Regenerate navigation after joining rooms or changing floor elevations.
* To reuse a building, select its room volumes and any contents you want to keep. Position the cursor at the desired origin and choose **Save Selection as Prefab**. This stores a Blender collection asset. **Place Editable Copy** creates independent geometry at the cursor with local links. For another project, append the collection from the source Blender file and choose it in the prefab picker. Include referenced objects when saving a prefab.
* In **Game Materials**, choose an installed mission and optionally filter by texture name or number. Click **Browse Game Materials**, select a mesh and use the button under a thumbnail to replace its active material slot. Use UV-mapped meshes. The local Blender preview may contain textures. The exported mod references the mission and texture ID and loads them from the player's game.

### NPC routines and room permissions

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
3. Edit the briefing on the mission card and connect mission events in the node editor. Set patrol curves for moving actors.
4. Choose **Playtest Mod** or **Play From Cursor**. **Export Mod** saves an editable folder with `mod.json`, GLB, Lua and authored sounds. It optionally writes a ZIP for distribution.
5. For a live session, edit the mission and use **Reload Logic**. Geometry changes take effect on the next launch.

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
- The visible `nav_Auto` mesh takes precedence over hand-authored navigation. Hide it to use manual navigation again. Generating replaces the previous automatic mesh, including edits to it. Use at most 10,000 navigation triangles. Increase **Nav Simplify Grid** to reduce triangle count.
- **Check Routes & Access** refreshes **Diagnostics**. With overlays enabled, **Reachability** marks connected surfaces green, isolated surfaces red and broken stops with a red cross. **Collision** draws solid mesh edges in blue. Recheck after moving actors or editing curves.

#### Draw and preview a patrol

Select an NPC and click **Draw Patrol on Floor**. Click the walkable surface for each stop. Shift-click picks the next floor below the first hit. Backspace removes the last point, Enter finishes and Esc cancels. Drawing a new route replaces the actor’s curve assignment and clears old stop actions. Use **Edit Spline** to adjust the existing route instead.

In **Selected Object → Waypoint actions**, click a numbered stop to set a wait, a look around or a precise arrival. Enable **Animate Patrols** and scrub the timeline or press Space. The spawn marker stays put. An animated copy previews the route, waits, pace and turns. The preview approximates gait and travel time and does not execute custom Lua. Use **Playtest Mod** for the game’s animation and AI.

#### Add interactive objects

Under **Create & Place → Interactions**, select a type, then edit it under **Selected Object**.

- Place an **Outfit** from the library to create a clothing bundle. The game supplies its pickup name and change animation. Use `obm.world.place_disguise(outfit, x, y, z)` to place another bundle from Lua. The older `obm.player.set_disguise` applies an immediate costume change.
- Put a **Sliding Door** in an opening. Set its starting state, local X travel and automatic closing delay. A negative distance reverses travel. The game handles the door action. The generated Lua moves the mesh and collision together, opens the panel for approaching actors and waits for the opening to clear before auto-closing. A door with **On Use Lua** uses a generic action so the hook can cancel it.
- Add a **Switch** and use the target eyedropper to connect a door, dynamic light or elevator. **Links** shows the connection in the viewport. For a locked door, select **Unlock and Open**. **One Use** disables the switch after success.
- Place an **Elevator** at its lowest landing and set the floor count, spacing and travel speed. Leave the shaft clear and provide a walkable landing at each stop. Use the nearest prompt to call or ride the cab.
- Choose a **Container** style and capacity. A closet also supports player hiding. Use the interaction again to leave.
- **Create On Use Lua** adds an editable Blender text block. It receives `item`, `player`, `action` and per-object `state`. Return `false` to cancel the default interaction. A **Lua Only** switch runs the script by itself.
- **Save Preset to Current File** creates a Blender asset with the settings and shared Lua text. Select **Current File** in the Asset Browser to place another copy. Reconnect its target after placement.

#### Script an actor

New standalone NPCs start idle. **AI Role** controls game classification and the map icon. The starter room includes one guard with a curve to illustrate how to author movement.

1. Select the actor and use **Edit Spline** to create a route. Choose **Loop** or **Back & Forth**, and **Walk** or **Run**. Use **Stop Action** for a wait, a look around or a closer approach. Stop 0 is the first point, including when it sits at the spawn.
2. The game initializes health and reactions through its shared `Alllevels_Civilian` script with the selected **AI Role**. Guards use the same base because the campaign guard script requires guard quarters. Give guards their own duties in Lua. Lua routines pause during native reactions. Custom updates can check `obm.ai.state(actor).routine_ready`.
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
