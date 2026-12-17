# Lua mod framework

Every in-game mod has the same API. The F12 console has its own identity (`@console`) so owner-relative calls there apply to the console. Use `obm.build_info()` to report the game build, Lua runtime and operating system.

## Subscriptions

`obm.on`, `obm.once`, `obm.intercept` and `obm.events.on` accept a final options table. The default scope is `"mod"` and the default priority is 0. Higher values run first, then registration order. A one-shot subscription disconnects before its callback runs, even if it throws or triggers the same event again.

```lua
obm.on("scene_loaded", function(scene)
    local subscription
    subscription = obm.on("frame", function(dt)
        if obm.world.player() then
            obm.log.info("Player available in", scene)
            subscription:disconnect()
        end
    end, {scope = "scene", priority = 10})
end)
```

`:disconnect()` returns true on the first successful removal. Additions take effect on the next dispatch. Removals apply immediately. The engine reclaims slots when it can safely compact the list. `obm.scripts.on_message`, `hook_api`, `disable`, `replace` and `obm.debug.add_tab` also return handles. Disconnecting a replacement changes future script loads. Instances already running retain their original definition until teardown.

## Communicating between mods

Use `obm.mods.current()` for the caller ID and `obm.mods.list()` for activation and errors. The loader executes entry and `init` together, in dependency order. Declare required providers in `dependencies`. A failed provider blocks dependent entries. Use `optional_dependencies` for integrations that can be absent, and `load_before` or `load_after` for ordering preferences. A soft cycle falls back to user order among packages whose required dependencies are satisfied.

Publish a function with `obm.exports.register("get_best_time", fn)`. Call it from a consumer as follows.

```lua
local timer = obm.imports.get("openblood.speedrun_hud")
if timer then obm.log.info(timer.get_best_time(obm.scene.name())) end
```

Imports resolve the current provider on each call. Function bodies run under the provider's identity. Arguments and results are copied as plain data. Refresh the proxy to discover new names. Calls to missing functions raise errors. Use a topic for notifications and an export for a synchronous result.

```lua
-- In the provider, with manifest ID "example.timer"
obm.mods.provide("split")
obm.on("mission_ready", function(scene)
    obm.events.emit("example.timer.split", {scene = scene, time = 0})
end)
```

```lua
-- In the consumer
obm.once("init", function()
    if not obm.mods.has_feature("example.timer", "split") then return end
    obm.events.on("example.timer.split", function(split, sender)
        obm.log.info(sender, split.scene, split.time)
    end)
end)
```

Delivery is synchronous. `emit` returns the number of listeners called. Each receives a copy of the payload and the sender’s ID. Topics must contain a dot between name components. Send nil, booleans, numbers, strings and acyclic tables with integer or string keys. Metatables do not travel. The engine wildcard `"*"` never receives custom topics. For code reuse, `entry.library` can name any installed package. A required module runs in the caller’s environment.

## Scheduling

`obm.task.after(seconds, fn, ...)` and `obm.task.every(seconds, fn, ...)` use game time. Both wait before the first call and return a task ID for `obm.task.cancel(id)`. Return `false` to stop a repeating task. A zero interval runs at most once per frame. Gameplay tasks end on scene unload.

```lua
obm.on("scene_loaded", function()
    if not obm.scene.is_gameplay() then return end
    obm.task.run(function()
        local scene, people = obm.task.wait_event("mission_ready")
        local player, reason = obm.task.wait_until(obm.world.player, 5)
        if not player then return obm.log.warn(reason) end
        obm.log.info(scene, people, player.room)
    end)
end)
```

`wait_event` returns the next matching engine event’s arguments at the next eligible task update. With `"*"` the first result is the event name. `wait_until` checks immediately and then once per frame. Its optional timeout uses real seconds and returns `nil, "timeout"`. Developer tasks use `obm.dev.wait` and their own frame clock. They retain the creating mod's identity across waits.

## Finding and observing objects

```lua
local door = obm.world.nearest{type = "door", radius = 500}
if door then
    obm.world.tag(door.ref, "entrance")
    obm.log.info("Distance in cm", door.distance)
end
```

`obm.world.query(opts)` returns an array. `nearest(opts)` returns the closest row or nil. Both accept the following fields.

| Field | Meaning |
| --- | --- |
| `type` | `"actor"` (default), `"door"`, `"camera"` or `"item"` |
| `origin`, `radius` | Origin as an object ref or `{x, y, z}` with named fields. Radius is inclusive. A distance query defaults to the player. |
| `name`, `tag`, `filter` | Exact name, a scene tag, and a predicate that receives a copy of each candidate |
| `sort`, `limit` | `"ref"` or `"distance"` with ties by ref. Limit results after sorting. |
| `out` | Clear and reuse a result array. |
| `fresh` | Force a new snapshot after a change in the same frame. Native lists are shared lazily across environments for a frame. Rows returned to Lua are copies. Radius searches use a spatial grid for larger lists. |

Use `obm.world.actors{role="target", alive=true, limit=2}` to filter directly in the engine before allocating any actor rows. Use `world.exists(ref)` before reusing a ref. `world.distance(a, b)` accepts the same positions as `origin` and returns `nil, reason` for a missing object. `world.find_by_tag(tag)` returns sorted live refs. `world.tag(ref, tag, false)` removes a tag. Tags belong to the current mod and scene. `world.watch(ref, property, fn)` calls `fn(new, old, ref)` on change. In game, Lua writes notify observers immediately. The engine checks each distinct watched field once per frame for other changes, sharing the property lookup across mods. It returns a subscription or `nil, reason` and stops when the property disappears or the scene ends. All these calls live under `obm.world`.

`obm.vec3(x, y, z)` supports addition, subtraction, negation, equality, scalar multiplication and division. Methods include `:length()`, `:normalized()`, `:dot(v)`, `:cross(v)`, `:distance(v)`, `:distance_squared(v)`, `:lerp(v, t)`, `:rotate_y(degrees)`, `:to_world(origin, yaw)`, `:to_local(origin, yaw)` and `:unpack()`. A zero vector normalizes to zero. `obm.math` adds `lerp(a, b, t)`, `smoothstep(t)` and `angle_delta(a, b)` in degrees.

## Building a mission

```lua
obm.on("mission_ready", function()
    local goal = obm.objectives.create{id="arrival", title="Visit the museum"}
    local tour = obm.state_machine{
        initial="outside",
        states={
            outside={arrive="inside"},
            inside={enter=function() goal:advance() end}
        }
    }
    obm.trigger.sphere{
        id="museum", position=obm.vec3(0,0,0), radius=250, once=true,
        on_enter=function(actor)
            tour:dispatch("arrive")
            obm.timeline():call(obm.log.info, "Arrived", actor)
                :wait(2):call(obm.log.info, "Explore"):play()
        end
    }
end)
```

Triggers track the player unless `actors` supplies refs, a function returning refs, or `"all"` for NPCs. Boxes use `half_extents`. `on_exit` receives the departing ref. Define prerequisites before goals that list them in `depends`. `advance(n)` caps progress at `required`. Optional goals do not block `obm.objectives.complete()`. Set `briefing=true` to use one of the game's six briefing slots. Check for a nil result when the briefing is full. Goals are scene-local. Use a save document to keep progress.

State transitions call the destination guard, the old exit and the new enter. A rejected guard leaves the state unchanged. A timeline runs its first call immediately and returns a cancellable object. `obm.random(seed)` supplies independent `next`, `integer` and `shuffle` streams.

## Scene objects and movement

Use `obm.entity.get(refOrPath)` for a scene-bound handle. Check `:valid()`, read `:info()`, `:components()` or `:position()`, traverse `:parent()` and `:children()`, or `:move(vector, yaw)`. Subscribe with `:on_removed(fn)`. A stale handle cannot operate in a later scene.

```lua
obm.on("mission_ready", function()
    local player = assert(obm.world.player())
    local scene = obm.scope()
    local marker = scene:add(assert(obm.entity.create("RouteOrigin", { position = player })))
    local copy = scene:add(assert(marker:clone("RoutePreview")))
    assert(copy:set_parent(marker.ref))
    scene:add(assert(obm.world.watch(marker.ref, "Position", function(now, old)
        obm.log.info("Origin X", old[1], now[1])
    end)))
    assert(marker:move(obm.vec3(player.x + 50, player.y, player.z)))
end)
```

Creation produces a group by default. Use `node:clone(name,parent,true)` to copy a supported geometry hierarchy, or omit the last argument to copy just the node. Cloning geometry does not create another independent AI or inventory. Parenting rejects cycles. `:destroy()` is for dynamically created nodes. Pass a parent ref or omit it to return to the root. `obm.entity.spawner{name="Marker", limit=3}` groups repeated `:spawn(position)` calls. Use `:reset()` to clear the group and `:disconnect()` to close it.

- `obm.physics.velocity(ref)` returns velocity and mass for an active rigid body. `set_velocity` uses the native solver when available. Other objects use scripted motion with a swept segment. `impulse(ref, vector)` requires an active body. `apply_force(ref, vector, seconds)` uses the body's mass if available.
- `obm.physics.raycast(from,to)` tests a line. `cast(from,to,radius)` sweeps a sphere. Pass a vector of positive extents to sweep an ellipsoid. `overlap(center,radius,kind)` checks object origins. `on_collision(ref,fn)` delivers a contact and the watched ref after the simulation update.
- `obm.navigation.path(a,b,opts)` returns waypoints and cost. `obstacle(center,radius)` and `link(from,to,{both=true,cost=20,tag="bridge"})` return handles. A center or endpoint can be a moving ref. Ordinary legs use the engine pathfinder. The helper chooses between legs and custom links using `clearance`, `max_cost`, `accept(point)` and `allow_link(link)`. Custom jumps between arbitrary points belong to this mod's routes. Obstacles also register with the native pathfinder when their centers map to valid components. `navigation.gate(lower,upper,open,mask)` changes access to existing native links whose destinations lie inside the box. Gates apply to subsequent searches, including AI searches. Disconnect a gate to reveal the previous mask. Pass `keymask`, `respect_reservations` and `stopping_distance` in route options to control native legs. Draw routes with `obm.navigation.draw(points)`.
- `obm.animation.play(ref,name,{layer="body",fade=0.25})` returns a clip. Choose `"upper"` for upper-body clips. Body clips lock by default. `:blend(seconds)` sets the transition duration and `:stop()` interrupts playback. Use `on_complete(clip)` for natural completion and `on_interrupt(clip, reason)` for replacement, failure, removal or interruption. `animation.bone(child,parent,index,offset)` attaches to a bone. `animation.attach(child,parent,offset)` follows a world-space offset.
- `clip:mix(weight,mask,pose)` changes a playing sequence. Weights range from 0 to 1. Combine mask bits for torso (1), spine (2), head (4), left and right legs (8, 16), arms (32, 64) and hands (128, 256). Pose overrides use numeric indices 1 through 64 in the human animation state. The mixer applies to ordinary state clips. Aim and dual-frame clips have separate engine paths.
- `physics.body(ref)` attaches a rigid body to a dynamic prop with geometry. `physics.material(ref,{friction=0.4,restitution=0.2})` changes the solver's face response. Inspect `contact_material` on the entity's components for the last contact ID. `physics.constraint(ref,target,{length=100,stiffness=10,damping=1})` connects a body to a fixed point or another body with a spring. The spring applies impulses each game frame. Supply `break_force` and `on_break(force)` to detach it under load. Disconnect constraints and material overrides before removing the body.

### Reusable scenes and encounters

`entity.prefab(def,origin,parent)` accepts a Lua definition or the path to a JSON file in the mod. Each node has a unique `id`. Use `offset` relative to its parent, `clone` for an existing ref or scene path, `recursive` for a hierarchy, `rigid_body` for a simulated prop, `properties` for named engine fields and `children` for nested nodes. Lua definitions can also specify `components`. Use `entity.component(ref,name,def)` to attach a component separately. Its `init(part)`, `events` and `remove(part)` hooks share `part.data` and `part.entity`. Disposing the prefab also disposes its components and nodes.

```lua
local route = assert(obm.mission.director({
    start = "arrival",
    encounters = {
        arrival = {transitions = {arrived = "tour"}},
        tour = {
            objects = {{id = "MeetingPoint", position = obm.world.player()}},
            enter = function(data, scope)
                scope:add(obm.hud.notify("Meet your guide", 3))
            end,
        },
    },
}))
assert(route:dispatch("arrived"))
```

An encounter can include a `scenario`, a `when(data)` guard and a `leave(data)` hook. Failed setup closes the partial encounter and keeps the previous one active. `route:disconnect()` closes the active encounter. The [Return Route example](../../port/mods/examples/return_route/scripts/main.lua) runs a complete practice route.

Use `mission.campaign("trip",{start="station",stages={station={board="train"},train={arrive=true}}})` for persistent progression. Call `:advance("board",function(data) data.visits=1 end)`, then `:read()`. A destination of `true` finishes the campaign. The default scope is the current profile. Keep entity refs out of persistent data.

`ai.relations()` stores directed reputation scores from −100 to 100. Use `:join(person,faction)`, `:change(a,b,delta,mutual)` and `:score(a,b)`. An individual score takes precedence over a faction score. Save `:snapshot()` and supply it to the constructor to restore the graph. Use a score in `actions.context(id,{label="Talk",when=canTalk,event="mission_ready"},callback)`. The handle supports `:refresh()` and rechecks the guard before the callback runs.

`cutscene.sequence(cues,{duration=seconds})` shares a clock across sorted cues. Each cue has `at` in seconds and can include `audio` with a path, `clip` with a ref and name, `camera` with path points, `line` with dialogue or `run(scope,lateness)`. Equal timestamps preserve author order. Set the duration long enough to finish the last track. Ending the sequence releases the active tracks.

## Gameplay systems

[Return Route](../../port/mods/examples/return_route/scripts/main.lua) combines a declarative scenario, an ordered pair of goals, two zones, a state machine, a HUD and a stored personal best. Define prerequisites before the goals that depend on them.

```lua
local route = obm.quest({
    start = "arrival",
    nodes = {
        arrival = { choices = {
            { event = "meet", to = "tour" },
            { event = "skip", to = "exit" },
        } },
        tour = { choices = { { event = "finish", to = "exit" } } },
        exit = { choices = { { event = "leave" } } },
    },
})
assert(route:advance("meet"))
assert(route.id == "tour")
```

`obm.dialogue.tree(def,data)` uses the same nodes. Render `:choices()` and call `:choose(index)` with the selected visible choice. Edges can supply `when`, `action` and a computed `to`. An omitted destination ends the conversation. `obm.mission.scenario` accepts `goals`, `zones`, named `quests`, event handlers and an optional native `mission` definition. `:disconnect()` releases the Lua goals, zones and handlers. Briefing entries added to the engine last for the scene.

- `obm.inventory.find(templateOrRef)` looks up a carried item. `loadout` accepts template names or rows with `template`, `remaining` and `equip`. It reuses existing items and removes newly granted ones if a grant or selection fails.
- `obm.ai.behaviour(tree,context)` runs sequences and selectors. Leaves return `true`, `false` or `"running"`. Call `:tick()` to resume and `:reset()` to restart. `obm.ai.schedule(ref,entries,clock)` switches between ordered entries with `at`, `run` and optional `leave`. The clock defaults to mission time.
- `obm.checkpoint(refs,opts)` captures positions. Use `capture(ref)` and `restore(ref,value)` for extra state and `reset()` for shared encounter state. The handle's `:reset()` checks every ref before moving anything. A checkpoint expires on scene change.
- `obm.sync.channel(name,initial)` provides state snapshots. Change `channel.state`, then call `:snapshot()` or `:send(host,port)`. Pass decoded packets to `:receive(peer,packet)`. Older and duplicate sequence numbers are rejected per peer. For local prediction use `local id = channel:predict(input,reduce)`. The reducer mutates a state copy and must be safe to repeat. `channel:reconcile(peer,packet,lastProcessedId)` installs the authoritative snapshot and replays newer inputs. If replay raises an error, the previous state and sequence are restored. Use one prediction queue per authority. Use `:forget(peer)` when starting a new session. The UDP helper requires networking to be enabled and a JSON payload within the 1,400-byte datagram limit. The mod controls peer identity, authority, delivery and update frequency.

### Reusable gameplay logic

Use `obm.ai.action` for a leaf that needs its own lifecycle. A tree calls `start` once, then `tick` until it returns a boolean. Return `"running"` to continue on the next tick. `finish` receives the final result. `tree:interrupt(reason)` and a failed `when` guard call `cancel` for the active action. The tree keeps the running state, so several actors can share one action definition.

```lua
local waitForCue = obm.ai.action({
    tick = function(actor)
        if actor.ready then return true end
        return "running"
    end,
    cancel = function(actor, reason) actor.reason = reason end,
})
local actor = { ready = false }
local tree = obm.ai.behaviour({ sequence = { waitForCue } }, actor)
assert(tree:tick() == "running")
tree:interrupt("schedule changed")
```

`obm.ai.group(members, entries, clock)` takes members like `{ref = ref, role = "host"}`. Each scheduled `run(ref, role, group)` or `leave(ref, role, group)` can coordinate through `group.data`. Entries use increasing mission times. A custom clock is sampled each frame. Disconnecting the group stops its schedules.

`obm.dialogue.conversation(key, def, data)` uses the same nodes, guards and choices as `dialogue.tree`. The first call saves the opening state. Successful choices persist the destination and consequences in `graph.data`. Opening the key again resumes the saved node without repeating its entry action. A finished conversation stays finished. Keep saved data serializable and use a separate key per storyline.

`obm.mission.generate(seed, {goals=goals, points=points, count=3, radius=100})` builds a scenario with independent objectives and one-shot arrival triggers. Use distinct goal IDs and supply enough points. A fixed integer seed and the same input order produce the same selection. Pass the result to `obm.mission.scenario`.

`obm.scene.journey("tour")` retains plain data and a scene path in mod storage. Edit `journey.data`, then call `journey:save()` or `journey:visit("M04/M04_Main")`. The latter saves before requesting a load. Use `journey:resume()` to request the last destination. Rebuild live handles after `mission_ready`. A saved reference number cannot identify an object in a different scene.

### Timing and cancellation

Start a timeline at an offset with `track:play(seconds)`. While playing, use `:pause()`, `:pause(false)`, `:seek(seconds)` or `:skip()`. Seeking moves to the first cue at or after the requested game time. Skipping discards the remaining cues. Cutscene sequences offer the same transport controls. Seeking a sequence releases its active camera, audio and clip tracks. Pausing stops cue dispatch while already started engine tracks keep playing. Skipping invokes the completion callback once. Rewinding can run a cue again.

```lua
local scene = obm.scope("tour")
local job = scene:run(function()
    return obm.task.operation(function()
        obm.task.wait(2)
        return obm.scene.name()
    end)
end)
job:on_complete(function(status, value)
    obm.log.info(status, value)
end)
-- Closing the scope cancels unfinished work.
scene:disconnect()
```

`job:await()` yields within a task until it can return the status and the original results, including nils. A failure returns `"failed"` and its message. `:cancel(reason)` settles the job as `"cancelled"`. Late listeners receive the settled result immediately.

### Synchronization

Send a full `channel:snapshot()` first. After acknowledgement, call `channel:delta(base)` with the receiver's last full snapshot. This omits unchanged top-level fields, copies changed subtrees and lists deletions. Keep string keys for object fields sent over JSON. A receiver rejects missing or stale bases. Request a full snapshot on a gap and use `:reconnect(peer, packet)` to replace the baseline and drop stale predictions. `:forget(peer)` clears the peer history. `:interpolate(a, b, fraction)` blends numeric fields in two state tables, holding categorical values until the endpoint. Keep a separate channel for each authority.

## Camera, effects and audio

`obm.camera.path(points,opts)` takes keyframes with `position`, `target`, optional `fov` and segment `duration`. Set `spline=true` for curved movement and `collision=true` to pull the camera forward when a ray to the subject is obstructed. Choose `linear`, `smooth`, `ease_in`, `ease_out` or a function for `ease`. `camera.sequence` runs shots with their own `points` and options. `camera.track` follows a moving subject. Disconnecting the active handle releases its pose, including a held final frame.

`obm.effects.particles(origin,velocities,opts)` animates a native batch. `effects.emitter(origin,velocities,opts)` repeats a staggered batch with a particle `lifetime` and optional emitter `duration`. `effects.decal(image,hit,size,seconds)` draws a depth-tested world quad when the hit includes a normal. Without a normal it projects a screen sprite. `shader.chain(passes)` accepts one to eight ordered custom passes with `spv`, `msl` and up to four numeric `params`. Provide the compiled shader for the active graphics backend. `lights.transition` interpolates RGB vectors and `effects.grade` interpolates numeric atmosphere settings. Both take start, end and duration in seconds.

```lua
local voice, reason = obm.audio.start("audio/intro.wav", {
    stream = true,
    group = "ambient",
    on_complete = function() obm.log.info("Intro finished") end,
})
if voice then
    local offset, duration = voice:time()
    obm.log.info(offset, duration)
else
    obm.log.warn(reason)
end
```

Streaming reads mono or stereo PCM16 WAV in pages from folders and ZIP packages. A backward seek in a compressed entry replays decompression from the start. Pass `position` or `attach` for spatial audio. The gain for `group="music.ambient"` multiplies the voice volume by the `master`, `music` and `music.ambient` gains. `voice:time(seconds)` seeks. `:fade(volume,seconds)` and `:stop(seconds)` control one voice. `obm.audio.group` fades a group. Playlist rows accept `path` and optional `seconds`, voice options and fade duration. Stopping a voice suppresses its completion callback.

## Widgets and assets

- `obm.ui.widget(id,initial,draw)` loads persistent state. Return true from `draw(state)` to save a change. `ui.menu(items,selected,columns)` supports controller focus and returns the selection and activation flag. Use `ui.row`, `ui.table` or `ui.layout(columns,items,render)` to arrange controls. `ui.panel(id,opts,draw)` combines a persistent widget with a window. Supply `initial`, `title`, `x`, `y`, `width`, `height` and `style` as needed. `ui.styled(style,draw)` scopes RGB values for `text`, `button`, `hover`, `active` and `background`, plus numeric `rounding`. Styles unwind even if the callback fails.
- Call `ui.drag(kind,data)` after a source item and `ui.drop(kind)` after a target. Both use string payloads. Load a font with `ui.load_font(path,pixels)` and render with `ui.label(font,text,size)`.
- `obm.hud.notify(text,seconds,color)` shows a timed message. `hud.meter(x,y,width,height,fraction,color)` draws progress. `hud.batch` accepts rows like `{"rect", 10, 10, 100, 8, 0xffffff, 1}` in `hud_draw`.
- `obm.files.list(dir)`, `read(path)` and `json(path)` work with package folders and ZIPs. Pass a package ID as the last argument to read another active package. `obm.assets.preload` caches PNGs, JSON or raw bytes. Release images with `assets.unload(path)` outside drawing callbacks.
- `obm.locale.register("en", {welcome="Hello {name}"})` supplies translations for `locale.format("welcome", {name="Ada"})`. `locale.select(code)` chooses a language within this mod and emits `locale.changed`. Omit the code to use the game language.

## Storage

```lua
local records = assert(obm.storage.open("scores", {
    scope="profile", default={}, compress=true,
    normalize=function(data)
        data.runs = data.runs or 0
        return data
    end
}))
local ok, value = records:update(function(data)
    data.runs = data.runs + 1
    return data
end)
if not ok then obm.log.warn(value) end
```

Scopes are `mod` (default), `profile`, `campaign` and `save`. Profile and campaign keys include a scope prefix and hash, so use short names. `save` uses the current slot's `obm.save` payload with reserved `save:` keys. It requires object-shaped data and follows game saves and loads. Other scopes use synchronous atomic files. Compression is optional and applied only when it reduces size.

`normalize` runs on every open, so make it idempotent. Return nil from a transform to cancel. A failed transform, invalid data or an intervening write returns `false, reason`. On `"conflict"`, reread and decide whether to retry. Do not retry side effects automatically. Transactions cover one document. Use a single object for fields that must change together.

Arrays must be dense and objects must have string keys. Sparse or mixed tables, cycles, unsupported values, embedded NULs and nonfinite numbers fail before replacing data. A read falls back through three earlier copies and reports `"recovered"`. `doc:read(1)` reads the most recent backup explicitly, `doc:restore(2)` restores the second backup, and `doc:delete()` removes the key and its history.

## Reload and cleanup

Use F12 **Lua Mods** to reload one package or enable file watching. Unpacked entry files, required modules and active mission scripts are polled every half second. Use F6 for manifest, archive or discovery changes. `obm.mods.reload(id)` queues the selected provider and its consumers. The loader stages a new entry and its initialization before shutting down the old environment. If staging fails, the previous bindings stay live. The loader emits `mod_loaded`, `mod_failed` and `mod_reloaded`. Scene and readiness replay reaches the affected owners, including tasks awaiting events.

Tracked listeners, tasks, actions, images, sockets, lights, ghosts, props, projectiles, models, map entries, animation locks and added objectives are released with their owner. Pause and UI requests combine. Time and input scales multiply. Set `obm.resources.priority(n)` before requesting a layered effect. Higher values win and newer requests break ties. Inspect `obm.resources.list(true)` for conflicts. `obm.resources.clear("camera.pose")` releases your layer and restores the previous one. Pass an owner ID or `"*"` for explicit cross-mod removal.

Layers include camera, HUD and OSD, weather, lighting, grading, shaders, audio controls, difficulty, AI flags, patrols, mission rules and holds. The vanilla HUD, difficulty and mission holds can outlast the scene. While staging a reload, the loader records supported changes to properties, transforms, actor roles and health, suspicion, outfits, door and camera state, time and input settings, reparenting, rigid motion and mod save data and restores them in reverse order on failure. File writes, native script calls, outbound messages and arbitrary gameplay mutations take effect immediately. Use `shutdown` or `scene_unload` for any extra cleanup.

`obm.scope()` collects subscriptions, tasks, voices, entities and cleanup functions. `scope:add(value)` returns the value. Numeric values are task IDs unless you pass a second argument with a custom disposer. `scope:disconnect()` releases entries in reverse order and can be called early. Open scopes close automatically at scene reset or unload. `obm.resources.handle(key)` releases just the captured request, even if a newer request later uses the same key.

Use `world.override(ref,name,value)` when several mods edit the same property. Disconnecting the winning layer restores the next request or the original value. `scope:own(value,dispose,parent)` returns an individually disposable handle. Children close before their parent, newest first. `scope:add(value,dispose)` returns the original value. Supply an explicit disposer for numeric resources other than task IDs.

`scope:run(fn, ...)` tracks disposable resources created by the callback, including subscriptions, tasks, clips, scene objects and named lights. Use `scope:add` to adopt an existing resource. Update a named light from a second scope and closing it restores the first scope's request. `obm.debug.dependencies("*")` reports parent rows and nested scopes. Inspect each scope's `owner`, `label` and `source` to locate retained requests. Independently scheduled callbacks can use `scope:run` when their new resources should join that scope.

Encounter transitions draft a private copy of director data. Only a successful entry replaces the previous encounter. A failed guard, thrown error or cancelled entry releases the staged resources and restores the previous objectives and triggers. Successive encounters may reuse their IDs. Keep entry callbacks synchronous and defer irreversible effects such as external messages until entry succeeds.

`obm.validate(name,...)` checks arity, finite numbers, enum choices, array indices, nested fields and callback parameter counts against the generated SDK contract without running the function. `obm.call("scene.is_gameplay")` returns `true,false` in a menu. Checked calls preserve all successful results and return `false,reason` for invalid inputs, exceptions and explicit error pairs. Lua callbacks can ignore arguments. The native host checks declared parameter counts when the SDK specifies a fixed maximum. Callback return values can only be checked when invoked. Engine bindings still check live refs, option fields and state. A successful call can return a negative answer.

`obm.try(fn,...)` wraps commands for a common `ok, ...` result. A thrown error or a first result of `nil` or `false` becomes `false, reason`. Successful calls preserve multiple returns. Call getters directly when `false` or `nil` is a meaningful result.

## Diagnostics

Use `obm.log.info`, `warn`, `error` and `debug` with multiple arguments. `obm.debug.inspect(value)` formats a bounded preview and marks cycles. `obm.debug.resources()` returns the caller's usage, pool capacities under `limits`, memory, errors and the global dropped-event count. Pass an ID to inspect a particular mod or `"*"` for totals. `obm.debug.profile(name, fn, ...)` reports the call in the Mods overlay and forwards its results or error.

In F12, press Tab to complete `obm.` paths or slash commands. Register one with `obm.commands.register("greet", function(args) return "Hi " .. args end)` and type `/greet Ada`. The Workbench runtime view shows owner conflicts, callback locations and task stacks. Watch expressions execute while the view is open, so keep them free of side effects. The profiler measures cumulative calls, exclusive time and heap growth and release in the active context. Collection can free another callback's allocations. Use `obm.debug.profile` for named regions inside callbacks.

## Maintaining the API

Edit the LuaLS annotations in [the SDK](../../port/modsdk/obm.lua). Run `python tools/port/lua_api.py` to regenerate function signatures, the event union, native registration tables, the shared argument checks, explorer examples and the [function index](functions.md). Run `python tools/port/lua_api.py --check` and `python tools/tests/test_lua_types.py` to verify registration and generated files. The desktop CTest target `openblood_mod_runtime_test` runs the production VM with private packages and save folders, then smoke-tests shipped entry files. It needs no game assets or renderer. Each public namespace function has a sample and an unexpected-input case in `tools/port/tests/mod_calls.lua`. These check the declared arguments and return shapes in the menu host. Keep each `-- @bind` directly above the annotation block for its native function. Give each namespace one `-- @example` expression. The runtime test also executes these expressions. A missing scene, renderer or debug server can be the expected outcome.

The runtime tests also check listener priority under randomized registration, debugger stepping, WAV playback, rollback and repeated reloads. Increase `OBM_RELOAD_CYCLES` and `OBM_STRESS_STEPS` for longer runs. The reload test fails above 250 ms on average or more than 64 KiB of retained Lua heap growth after collection. The ownership test uses eight mods and an independent winner calculation. Its limits are 50 microseconds per operation and 128 KiB of retained growth.

For a live check with the PC game installed, pass a built game executable and mission codes to the same test driver. It creates a temporary user folder, loads the example mods alongside the built-in ones, compares nearest-object and sorted queries and verifies both reload paths in each scene. M01 checks spatial streaming. M02 also exercises the animation mixer, rigid body lifecycle, UI and a save/load round trip with separate data for two mods. It checks rendered HUD colors and placement in overlay captures. Add `--transitions 12` to alternate M03 and M04 in one process before checking individual scenes.

```sh
python tools/port/tests/mod_runtime_test.py build/port/windows/openbloodmoney.exe --live M01 M02 M03 M04 M05 M06 M08 M09 M10 M11 M12 M00 M13
```

For a longer deterministic gameplay run, use `python tools/port/tests/mod_soak_test.py build/port/windows/openbloodmoney.exe`. It uses a temporary profile, switches between M03 and M04, performs full Lua reloads and checks the log for failures. The defaults cover two hours of simulated game time, with a reload or scene change every 120 game seconds. Use `--seconds` and `--interval` for shorter checks. The M02 live test checks captured pixels for HUD placement, styled UI, a full-screen effect and movement of a cursor driven by the current animation frame.

### Testing on a device

Run `python tools/port/tests/mod_runtime_test.py --device-package build/port/tests/lua-device.zip` to create a self-contained smoke test. Use a fresh output path. Install the ZIP as an ordinary mod on the target device and load a mission with audio enabled. The test reads the player, round-trips mod storage, creates and releases a prefab, seeks in a silent spatial WAV compressed inside the package, checks navigation, previews a Workbench branch, tests synchronization and persistent dialogue, runs a coordinated schedule and waits for the HUD to draw. It reports `DEVICE PASSED` or `DEVICE FAILED` with the platform and scene in the HUD and log. It leaves game save slots alone. Disable or remove the package after testing.
