# Lua function index

Generated from the [SDK annotations](../../port/modsdk/obm.lua). See the [API reference](api.md) for behaviour and the [runtime guide](lua.md) for event order.

A trailing `?` marks an optional argument or a nullable result. The index shows the primary signature. The SDK includes overloads.

## Clip

| Call | Results |
| --- | --- |
| `Clip:blend(seconds)` | `boolean` |
| `Clip:mix(weight, mask?, pose?)` | `boolean` |
| `Clip:stop()` | `boolean` |

## Document

| Call | Results |
| --- | --- |
| `Document:delete()` | `boolean`, `string?` |
| `Document:read(backup?)` | `any`, `string?` |
| `Document:restore(backup?)` | `boolean`, `string?` |
| `Document:update(transform)` | `boolean`, `any` |
| `Document:write(value)` | `boolean`, `string?` |

## Entity

| Call | Results |
| --- | --- |
| `Entity:children()` | `obm.Entity[]` |
| `Entity:clone(name, parent?, recursive?)` | `obm.Entity?`, `string?` |
| `Entity:components()` | `obm.Components?` |
| `Entity:destroy()` | `boolean`, `string?` |
| `Entity:info()` | `obm.WorldObject?` |
| `Entity:move(p, yaw?)` | `boolean`, `string?` |
| `Entity:on_removed(fn)` | `obm.Subscription` |
| `Entity:parent()` | `obm.Entity?` |
| `Entity:position()` | `obm.Vec3?` |
| `Entity:set_parent(parent?)` | `boolean`, `string?` |
| `Entity:valid()` | `boolean` |

## Goal

| Call | Results |
| --- | --- |
| `Goal:advance(amount?)` | `boolean` |
| `Goal:available()` | `boolean` |
| `Goal:remove()` | `boolean` |

## Graph

| Call | Results |
| --- | --- |
| `Graph:choices()` | `obm.Choice[]` |
| `Graph:choose(index?)` | `boolean`, `string?` |

## Machine

| Call | Results |
| --- | --- |
| `Machine:dispatch(event, ...)` | `any` |
| `Machine:transition(name, ...)` | `boolean` |

## Mission

| Call | Results |
| --- | --- |
| `Mission:active()` | `boolean` |
| `Mission:check_targets()` | `boolean` |
| `Mission:complete()` | — |
| `Mission:complete_objective(number)` | — |
| `Mission:exit_used(source?)` | — |
| `Mission:fail(reason?)` | — |
| `Mission:frame(dt)` | — |
| `Mission:killed(who)` | — |
| `Mission:remaining()` | `integer` |
| `Mission:send_exits(msg)` | — |
| `Mission:show_exits()` | — |
| `Mission:start()` | — |

## obm

```lua
obm.vec3(3,4,0):length()
```

| Call | Results |
| --- | --- |
| `obm.build_info()` | `obm.BuildInfo` |
| `obm.call(name, ...)` | `boolean`, `...any` |
| `obm.checkpoint(refs, opts?)` | `obm.Checkpoint` |
| `obm.has_feature(path)` | `boolean` |
| `obm.intercept(name, fn, opts?)` | `obm.Subscription` |
| `obm.log(...)` | — |
| `obm.off(event, fn)` | `boolean` |
| `obm.on(event, fn, opts?)` | `obm.Subscription` |
| `obm.once(event, fn, opts?)` | `obm.Subscription` |
| `obm.platform()` | `string` |
| `obm.quest(def, data?)` | `obm.Quest` |
| `obm.random(seed)` | `obm.Random` |
| `obm.reload()` | — |
| `obm.scope(label?)` | `obm.Scope` |
| `obm.state_machine(def)` | `obm.Machine` |
| `obm.timeline()` | `obm.Timeline` |
| `obm.try(fn, ...)` | `boolean`, `...any` |
| `obm.unintercept(name, fn)` | `boolean` |
| `obm.validate(name, ...)` | `boolean`, `string?` |
| `obm.vec3(x, y, z)` | `obm.Vec3` |
| `obm.version()` | `string` |
| `obm.warn(text)` | — |

## obm.actions

```lua
obm.actions.set_enabled("example",true)
```

| Call | Results |
| --- | --- |
| `obm.actions.clear()` | — |
| `obm.actions.context(id, opts, fn)` | `obm.Scope?`, `string?` |
| `obm.actions.register(id, opts, fn)` | `boolean` |
| `obm.actions.set_enabled(id, enabled)` | `boolean` |
| `obm.actions.unregister(id)` | — |

## obm.ai

```lua
obm.ai.relations({}):snapshot()
```

| Call | Results |
| --- | --- |
| `obm.ai.action(def)` | `obm.ActionNode` |
| `obm.ai.alert(ref, level)` | `boolean` |
| `obm.ai.anim_info(ref, name)` | `obm.AnimInfo?` |
| `obm.ai.anims(ref, filter?)` | `string[]?` |
| `obm.ai.behaviour(tree, context?)` | `obm.Behaviour` |
| `obm.ai.can_see(ref, target_ref)` | `boolean?` |
| `obm.ai.clear_patrol(ref)` | — |
| `obm.ai.clip(ref, name, seconds?, weight?, mask?, pose?)` | `number?`, `number?`, `integer?`, `integer?` |
| `obm.ai.drop_weapon(ref)` | `boolean` |
| `obm.ai.get_forward(ref)` | `number?`, `number`, `number` |
| `obm.ai.get_suspicion(ref)` | `number` |
| `obm.ai.go_to(ref, x, y, z, run?)` | `boolean` |
| `obm.ai.group(members, entries, clock?)` | `obm.Group` |
| `obm.ai.is_ally(ref)` | `boolean` |
| `obm.ai.is_enforcer(ref)` | `boolean` |
| `obm.ai.is_invulnerable(ref)` | `boolean` |
| `obm.ai.knock_out(ref)` | `boolean` |
| `obm.ai.make_ally(ref, on)` | — |
| `obm.ai.noticed(ref)` | `obm.Notice?` |
| `obm.ai.observe(ref)` | `obm.AiObservation?` |
| `obm.ai.play_anim(ref, name, opts?)` | `boolean`, `string?`, `integer?` |
| `obm.ai.relations(initial?)` | `obm.Relations` |
| `obm.ai.release(ref, name?, sequence?, unlock?)` | `boolean` |
| `obm.ai.schedule(ref, entries, clock?)` | `obm.Subscription` |
| `obm.ai.set_enforcer(ref, on)` | — |
| `obm.ai.set_invulnerable(ref, on)` | `boolean` |
| `obm.ai.set_patrol(ref, points, speed?, opts?)` | `boolean` |
| `obm.ai.set_suspicion(ref, value)` | — |
| `obm.ai.state(ref)` | `obm.AiState?` |
| `obm.ai.stop(ref)` | `boolean` |
| `obm.ai.teleport(ref, x, y, z)` | `boolean` |

## obm.animation

```lua
obm.animation.play(0,"idle")
```

| Call | Results |
| --- | --- |
| `obm.animation.attach(child, parent, offset?)` | `obm.Subscription?`, `string?` |
| `obm.animation.bone(child, parent, bone, offset?)` | `obm.Subscription?`, `string?` |
| `obm.animation.play(ref, name, opts?)` | `obm.Clip?`, `string?` |

## obm.assets

```lua
obm.assets.preload("mod.json")
```

| Call | Results |
| --- | --- |
| `obm.assets.preload(path, kind?)` | `any`, `string?` |
| `obm.assets.unload(path)` | `boolean`, `string?` |

## obm.atmosphere

```lua
obm.atmosphere.set({})
```

| Call | Results |
| --- | --- |
| `obm.atmosphere.fog(start?, end_distance?, color?)` | — |
| `obm.atmosphere.reset()` | — |
| `obm.atmosphere.set(opts)` | — |

## obm.audio

```lua
obm.audio.playing("ambient")
```

| Call | Results |
| --- | --- |
| `obm.audio.attach(emitter, ref)` | `boolean` |
| `obm.audio.detach(emitter)` | `boolean` |
| `obm.audio.duck_music(music?, emitters?)` | `boolean` |
| `obm.audio.emitter_gain(emitter, volume, fade_seconds?)` | `boolean` |
| `obm.audio.group(name, volume, seconds?)` | — |
| `obm.audio.play(wav_path, volume?, loop?, emitter?)` | `boolean`, `string?` |
| `obm.audio.play_3d(wav_path, x, y, z, range?, volume?, loop?, emitter?)` | `boolean`, `string?` |
| `obm.audio.playback(id, seek?)` | `number?`, `number?` |
| `obm.audio.playing(emitter)` | `boolean` |
| `obm.audio.playlist(tracks, loop?)` | `{stop:fun(self:table)}` |
| `obm.audio.set_high_gain(gain)` | — |
| `obm.audio.set_music_layer(name, wav_path?, volume?, fade?)` | `boolean` |
| `obm.audio.set_pitch(scale?)` | — |
| `obm.audio.start(path, opts?)` | `obm.Voice?`, `string?` |
| `obm.audio.stop_all()` | — |
| `obm.audio.stop_emitter(emitter, fade_seconds?)` | `boolean` |
| `obm.audio.stream(path, volume?, loop?, emitter?)` | `boolean`, `string?` |

## obm.camera

```lua
obm.camera.get_pose()
```

| Call | Results |
| --- | --- |
| `obm.camera.clear_override()` | — |
| `obm.camera.get_pose()` | `obm.CameraPose?` |
| `obm.camera.path(points, opts?)` | `obm.Subscription` |
| `obm.camera.sequence(shots, onComplete?)` | `obm.Subscription` |
| `obm.camera.set_fov(scale)` | — |
| `obm.camera.set_override(px, py, pz, tx, ty, tz, fov_scale?, opts?)` | — |
| `obm.camera.shake(intensity, duration?)` | — |
| `obm.camera.stop()` | — |
| `obm.camera.track(ref, offset, fov?, collision?)` | `obm.Subscription` |

## obm.cheats

```lua
obm.cheats.get()
```

| Call | Results |
| --- | --- |
| `obm.cheats.get()` | `obm.Cheats` |
| `obm.cheats.set(patch)` | — |

## obm.commands

```lua
obm.commands.complete("help")
```

| Call | Results |
| --- | --- |
| `obm.commands.complete(prefix)` | `string[]` |
| `obm.commands.register(name, fn)` | — |
| `obm.commands.run(line)` | `any`, `string?` |

## obm.config

```lua
obm.config.get("show_timer",true)
```

| Call | Results |
| --- | --- |
| `obm.config.get(key, default?)` | `any` |
| `obm.config.set(key, value)` | `boolean` |

## obm.contracts

```lua
obm.contracts.list()
```

| Call | Results |
| --- | --- |
| `obm.contracts.active()` | `obm.Contract?` |
| `obm.contracts.clear()` | — |
| `obm.contracts.delete(id)` | `boolean` |
| `obm.contracts.list()` | `obm.Contract[]` |
| `obm.contracts.save(contract)` | `boolean`, `string?` |
| `obm.contracts.start(id)` | `boolean` |

## obm.cutscene

```lua
obm.cutscene.playing()
```

| Call | Results |
| --- | --- |
| `obm.cutscene.playing()` | `boolean`, `boolean` |
| `obm.cutscene.sequence(cues, opts?)` | `obm.Cutscene` |
| `obm.cutscene.skip()` | `boolean`, `string?` |

## obm.debug

```lua
obm.debug.inspect({score=42})
```

| Call | Results |
| --- | --- |
| `obm.debug.add_tab(title, fn)` | `obm.Subscription` |
| `obm.debug.breakpoint(path, line, active?, variable?, equals?, watch?)` | `boolean` |
| `obm.debug.close()` | — |
| `obm.debug.dependencies(filter?)` | `obm.Dependency[]` |
| `obm.debug.evaluate(expression, owner?)` | `any`, `string?` |
| `obm.debug.inspect(value)` | `string` |
| `obm.debug.is_open()` | `boolean` |
| `obm.debug.listeners(owner?)` | `{owner:string,event:string,priority:integer,source:string}[]` |
| `obm.debug.open(title?)` | — |
| `obm.debug.profile(name, fn, ...)` | `any` |
| `obm.debug.profiler(sources?)` | `{owner:string,name:string,calls:integer,ms:number,allocated:integer,freed:integer}[]` |
| `obm.debug.resources(owner?)` | `obm.Resources` |
| `obm.debug.resume(step?)` | `boolean` |
| `obm.debug.retained(baseline?)` | `table<string,obm.Retained>`, `obm.Retained[]` |
| `obm.debug.scopes(filter?)` | `obm.ScopeInfo[]` |
| `obm.debug.snapshot()` | `boolean`, `string` |
| `obm.debug.watch_files(enabled?)` | `boolean` |

## obm.dev

```lua
obm.dev.frame()
```

| Call | Results |
| --- | --- |
| `obm.dev.cancel(id)` | `boolean` |
| `obm.dev.clear_input()` | — |
| `obm.dev.compare(png_a, png_b)` | `{ mean: number, max: integer, differing: integer, width: integer, height: integer }?`, `string?` |
| `obm.dev.delete_state(name)` | — |
| `obm.dev.dump(value)` | `string` |
| `obm.dev.env(mod)` | `table?` |
| `obm.dev.frame()` | `integer` |
| `obm.dev.freecam(on)` | `boolean` |
| `obm.dev.freeze_ai(on)` | — |
| `obm.dev.input(lines)` | `integer` |
| `obm.dev.input_tick()` | `integer` |
| `obm.dev.is_paused()` | `boolean` |
| `obm.dev.key(name)` | — |
| `obm.dev.load_state(name)` | — |
| `obm.dev.log(opts?)` | `{ lines: table[], next: integer }` |
| `obm.dev.memory()` | `{ lua: table?, heap: table, pools: table[] }` |
| `obm.dev.mod_save(mod_id, key?)` | `any`, `obm.StorageReadStatus?` |
| `obm.dev.noclip(on)` | `boolean` |
| `obm.dev.pause()` | — |
| `obm.dev.pixel(x, y)` | `integer\|nil`, `integer\|string\|nil`, `integer?` |
| `obm.dev.press(name, frames?, value?)` | `integer` |
| `obm.dev.quit()` | — |
| `obm.dev.restart_mission()` | `boolean` |
| `obm.dev.resume()` | — |
| `obm.dev.run(fn, ...)` | `integer` |
| `obm.dev.save_state(name)` | — |
| `obm.dev.screenshot(path?, window?)` | `string?`, `string?` |
| `obm.dev.seed(n?)` | — |
| `obm.dev.set_setting(path, value)` | `boolean` |
| `obm.dev.settings()` | `table<string,any>` |
| `obm.dev.states()` | `obm.DevState[]` |
| `obm.dev.stats(frames?)` | `obm.DevStats` |
| `obm.dev.status()` | `obm.DevStatus` |
| `obm.dev.step(n?)` | `integer?` |
| `obm.dev.tasks()` | `obm.DevTask[]` |
| `obm.dev.trace(name, value?)` | — |
| `obm.dev.traces()` | `{ name: string, env: string, value: string? }[]` |
| `obm.dev.view(what?)` | `obm.DevView` |
| `obm.dev.wait(n?)` | — |
| `obm.dev.wait_until(fn, max_frames?)` | `any` |

## obm.dialogue

```lua
obm.dialogue.tree({start="hi",nodes={hi={text="Hello"}}})
```

| Call | Results |
| --- | --- |
| `obm.dialogue.conversation(key, def, data?)` | `obm.Graph` |
| `obm.dialogue.say(speaker, text, wav_path?, duration?)` | — |
| `obm.dialogue.tree(def, data?)` | `obm.Graph` |

## obm.difficulty

```lua
obm.difficulty.get()
```

| Call | Results |
| --- | --- |
| `obm.difficulty.get()` | `obm.Difficulty?` |
| `obm.difficulty.reset()` | — |
| `obm.difficulty.set(patch)` | — |

## obm.draw3d

```lua
obm.draw3d.line(0,0,0,0,100,0)
```

| Call | Results |
| --- | --- |
| `obm.draw3d.avatar(x, y, z, yaw?, stride?, suit_rgb?, tie_rgb?, gun?)` | — |
| `obm.draw3d.box(cx, cy, cz, hx, hy, hz, rgb?, alpha?, xray?)` | — |
| `obm.draw3d.circle(cx, cy, cz, radius, rgb?, alpha?, xray?)` | — |
| `obm.draw3d.cone(x, y, z, dx, dy, dz, length, half_angle?, rgb?, alpha?, xray?)` | — |
| `obm.draw3d.line(x1, y1, z1, x2, y2, z2, rgb?, alpha?, xray?)` | — |
| `obm.draw3d.sphere(cx, cy, cz, radius, rgb?, alpha?, xray?)` | — |

## obm.effects

```lua
obm.effects.fade(0.1,0,0)
```

| Call | Results |
| --- | --- |
| `obm.effects.decal(image, p, size, seconds, normal?)` | `obm.Subscription` |
| `obm.effects.emitter(origin, velocities, opts?)` | `obm.Subscription` |
| `obm.effects.environment(opts)` | — |
| `obm.effects.fade(seconds, from, to, color?)` | `obm.Subscription` |
| `obm.effects.grade(from, to, seconds)` | `obm.Subscription` |
| `obm.effects.particles(origin, velocities, opts?)` | `obm.Subscription` |

## obm.entity

```lua
obm.entity.components(0)
```

| Call | Results |
| --- | --- |
| `obm.entity.component(ref, name, def)` | `obm.Scope?`, `string?` |
| `obm.entity.components(ref)` | `table<string,obm.Scope>` |
| `obm.entity.create(name, opts?)` | `obm.Entity?`, `string?` |
| `obm.entity.get(value)` | `obm.Entity?`, `string?` |
| `obm.entity.prefab(def, origin?, parent?)` | `obm.Prefab?`, `string?` |
| `obm.entity.spawner(def)` | `obm.Spawner` |

## obm.events

```lua
obm.events.emit("demo.ready",{ready=true})
```

| Call | Results |
| --- | --- |
| `obm.events.emit(topic, payload?)` | `integer` |
| `obm.events.on(topic, fn, opts?)` | `obm.Subscription` |

## obm.exports

```lua
obm.exports.register("example",function() return 42 end)
```

| Call | Results |
| --- | --- |
| `obm.exports.register(name, fn)` | — |

## obm.files

```lua
obm.files.list("")
```

| Call | Results |
| --- | --- |
| `obm.files.json(path, mod?)` | `any`, `string?` |
| `obm.files.list(dir?, mod?)` | `string[]` |
| `obm.files.read(path, mod?)` | `string?`, `string?` |

## obm.fx

```lua
obm.fx.highlight(0)
```

| Call | Results |
| --- | --- |
| `obm.fx.highlight(ref, rgb?, opts?)` | `boolean` |
| `obm.fx.highlight_overlay(ref, fill, outline, subobjects?)` | `boolean` |
| `obm.fx.set_highlight_style(opts)` | — |
| `obm.fx.set_weather(kind, intensity?)` | — |

## obm.gamemode

```lua
obm.gamemode.active()
```

| Call | Results |
| --- | --- |
| `obm.gamemode.active()` | `string?` |
| `obm.gamemode.quit_to_launcher()` | — |

## obm.gaze

```lua
obm.gaze.target()
```

| Call | Results |
| --- | --- |
| `obm.gaze.pickup()` | `integer?`, `boolean?` |
| `obm.gaze.target()` | `integer?`, `integer?`, `integer[]?` |

## obm.ghost

```lua
obm.ghost.remove("demo")
```

| Call | Results |
| --- | --- |
| `obm.ghost.clear(owner?)` | — |
| `obm.ghost.play(id, frames, opts?)` | `boolean` |
| `obm.ghost.remove(id)` | — |
| `obm.ghost.set_pose(id, x, y, z, label?, rgb?, armed?)` | `boolean` |
| `obm.ghost.start_record()` | — |
| `obm.ghost.stop_record()` | `obm.GhostFrame[]` |

## obm.hud

```lua
obm.hud.size()
```

| Call | Results |
| --- | --- |
| `obm.hud.actions(all_drops?)` | `obm.HudPrompt[]` |
| `obm.hud.arc(cx, cy, radius, from, to, rgb, alpha?, thickness?, segments?)` | — |
| `obm.hud.band(x, y, w, h, alpha?)` | — |
| `obm.hud.batch(commands)` | — |
| `obm.hud.burst(x, y, z, velocities, size?, gravity?, color?)` | `fun(age:number,alpha:number)` |
| `obm.hud.circle(cx, cy, radius, rgb, alpha?, filled?, thickness?, segments?)` | — |
| `obm.hud.crosshair_shown()` | `boolean` |
| `obm.hud.edge_shift()` | `number` |
| `obm.hud.floorplan(x, y, radius, range, color, alpha?, offset_x?, offset_y?, use_map?)` | — |
| `obm.hud.game_hud_shown()` | `boolean` |
| `obm.hud.gradient_rect(x, y, w, h, rgb, left_alpha, right_alpha, vertical?)` | — |
| `obm.hud.icon(name, x, y, size, options?)` | — |
| `obm.hud.icon_target(x, y, size, alpha?)` | — |
| `obm.hud.image(id, x, y, w, h, alpha?)` | — |
| `obm.hud.image_ready(id)` | `boolean` |
| `obm.hud.image_region(id, x, y, w, h, sx, sy, sw, sh, angle?, alpha?, rgb?)` | — |
| `obm.hud.item_silhouette(x, y, width, height, template?, alpha?)` | `boolean`, `number?`, `number?` |
| `obm.hud.line(x1, y1, x2, y2, rgb, alpha?, thickness?)` | — |
| `obm.hud.load_image(png_path)` | `obm.HudImage?` |
| `obm.hud.logical_to_screen(x, y)` | `number`, `number` |
| `obm.hud.meter(x, y, width, height, fraction, color?)` | — |
| `obm.hud.notify(text, seconds?, color?)` | `obm.Subscription` |
| `obm.hud.osd_sound(id)` | — |
| `obm.hud.osd_visible()` | `boolean` |
| `obm.hud.place(w, h, corner?)` | `number`, `number` |
| `obm.hud.polygon(points, rgb, alpha?, filled?, thickness?)` | — |
| `obm.hud.pop_clip()` | — |
| `obm.hud.preview()` | `boolean` |
| `obm.hud.progress_bar(x, y, w, h, frac, fg?, bg?, alpha?)` | — |
| `obm.hud.push_clip(x, y, w, h)` | — |
| `obm.hud.radial_gradient(x, y, inner, outer, rgb, inner_alpha, outer_alpha, segments?)` | — |
| `obm.hud.rect(x, y, w, h, rgb, alpha?)` | — |
| `obm.hud.rect_outline(x, y, w, h, rgb, alpha?, thickness?)` | — |
| `obm.hud.set_osd_visible(on)` | — |
| `obm.hud.set_vanilla_visible(element, visible)` | — |
| `obm.hud.size()` | `obm.HudSize` |
| `obm.hud.snapshot(name, x, y, w, h, opts?)` | `obm.HudImage?` |
| `obm.hud.surface(id, ax, ay, az, bx, by, bz, cx, cy, cz, dx, dy, dz, alpha?)` | — |
| `obm.hud.suspicion_meter()` | `number` |
| `obm.hud.text(x, y, size, rgb, alpha, text, font?, shadow?)` | — |
| `obm.hud.text_size(size, text, font?)` | `number`, `number` |
| `obm.hud.unload_image(id)` | `boolean` |
| `obm.hud.vanilla_visible(element)` | `boolean` |
| `obm.hud.view_reticle()` | `boolean` |
| `obm.hud.weapon_display()` | `boolean`, `boolean` |
| `obm.hud.weapon_icon(x, y, width, height, template?, alpha?)` | `boolean?` |
| `obm.hud.world_to_screen(x, y, z)` | `number`, `number`, `boolean` |

## obm.imports

```lua
obm.imports.names("openblood.speedrun_hud")
```

| Call | Results |
| --- | --- |
| `obm.imports.call(id, name, ...)` | `any` |
| `obm.imports.get(id)` | `table<string,function>?`, `string?` |
| `obm.imports.names(id)` | `string[]?` |

## obm.input

```lua
obm.input.is_down("space")
```

| Call | Results |
| --- | --- |
| `obm.input.binding_down(id, mod_id?)` | `boolean` |
| `obm.input.binding_info(id, mod_id?)` | `obm.BindingInfo?` |
| `obm.input.binding_pressed(id, mod_id?)` | `boolean` |
| `obm.input.binding_released(id, mod_id?)` | `boolean` |
| `obm.input.fast_descend_prompt()` | `string\|nil`, `boolean\|nil` |
| `obm.input.is_down(key)` | `boolean` |
| `obm.input.just_pressed(key)` | `boolean` |
| `obm.input.keyboard_prompts()` | `boolean` |
| `obm.input.mouse_delta()` | `number`, `number` |
| `obm.input.pad_axis(name)` | `number` |
| `obm.input.pad_connected()` | `boolean` |
| `obm.input.pad_down(button)` | `boolean` |
| `obm.input.pad_pressed(button)` | `boolean` |
| `obm.input.pointer()` | `number?`, `number?` |
| `obm.input.pointer_down()` | `boolean` |
| `obm.input.set_look_scale(scale)` | — |

## obm.instinct

```lua
obm.instinct.state()
```

| Call | Results |
| --- | --- |
| `obm.instinct.duck_emitters(entries, music?, emitters?)` | — |
| `obm.instinct.objects(range?)` | `obm.InstinctObject[]` |
| `obm.instinct.sound(on)` | — |
| `obm.instinct.state()` | `obm.InstinctState?` |

## obm.interactions

```lua
obm.interactions.status("demo")
```

| Call | Results |
| --- | --- |
| `obm.interactions.cancel(actor)` | `boolean` |
| `obm.interactions.current(actor)` | `obm.InteractionTicket?` |
| `obm.interactions.define(id, spec)` | — |
| `obm.interactions.set_enabled(id, enabled)` | `boolean` |
| `obm.interactions.status(id)` | `obm.InteractionStatus?` |
| `obm.interactions.use(actor, id, opts?)` | `obm.InteractionTicket?`, `string?` |

## obm.inventory

```lua
obm.inventory.find("key")
```

| Call | Results |
| --- | --- |
| `obm.inventory.find(template)` | `obm.InventoryItem?` |
| `obm.inventory.loadout(items)` | `obm.Ref[]?`, `string?` |

## obm.json

```lua
obm.json.encode({score=42})
```

| Call | Results |
| --- | --- |
| `obm.json.decode(text)` | `any`, `string?` |
| `obm.json.encode(value, pretty?)` | `string` |

## obm.level

```lua
obm.level.active()
```

| Call | Results |
| --- | --- |
| `obm.level.active()` | `string?` |
| `obm.level.info()` | `obm.LevelInfo?` |
| `obm.level.load_json(path)` | `any` |

## obm.lights

```lua
obm.lights.set_blackout(false)
```

| Call | Results |
| --- | --- |
| `obm.lights.add_point(id, x, y, z, r?, g?, b?, radius?, intensity?, surface?)` | `boolean` |
| `obm.lights.add_spot(id, x, y, z, dx, dy, dz, r?, g?, b?, radius?, angle?, intensity?, surface?)` | `boolean` |
| `obm.lights.clear(owner?)` | — |
| `obm.lights.remove(id)` | — |
| `obm.lights.reset()` | — |
| `obm.lights.set_blackout(on)` | — |
| `obm.lights.set_flashlight(on, intensity?)` | — |
| `obm.lights.set_global(r, g, b)` | — |
| `obm.lights.transition(from, to, seconds)` | `obm.Subscription` |

## obm.locale

```lua
obm.locale.language()
```

| Call | Results |
| --- | --- |
| `obm.locale.format(key, values?)` | `string` |
| `obm.locale.get(key)` | `string?` |
| `obm.locale.language()` | `string` |
| `obm.locale.register(code, messages)` | — |
| `obm.locale.select(code?)` | — |

## obm.log

```lua
obm.log.info("Hello from Lua")
```

| Call | Results |
| --- | --- |
| `obm.log.debug(...)` | — |
| `obm.log.error(...)` | — |
| `obm.log.info(...)` | — |
| `obm.log.warn(...)` | — |

## obm.map

```lua
obm.map.remove("demo")
```

| Call | Results |
| --- | --- |
| `obm.map.add_icon(id, ref, kind, override?)` | `boolean`, `string?` |
| `obm.map.add_label(id, ref_or_xyz, text, color?)` | `boolean`, `string?` |
| `obm.map.clear()` | — |
| `obm.map.remove(id)` | `boolean` |

## obm.math

```lua
obm.math.lerp(10,20,0.5)
```

| Call | Results |
| --- | --- |
| `obm.math.angle_delta(a, b)` | `number` |
| `obm.math.lerp(a, b, t)` | `number` |
| `obm.math.smoothstep(t)` | `number` |

## obm.menu

```lua
obm.menu.current()
```

| Call | Results |
| --- | --- |
| `obm.menu.back()` | `boolean`, `string?` |
| `obm.menu.current()` | `obm.Menu?` |
| `obm.menu.pause()` | `boolean`, `string?` |
| `obm.menu.resume()` | `boolean`, `string?` |
| `obm.menu.select(button)` | `boolean`, `string?` |

## obm.mission

```lua
obm.mission.level_time()
```

| Call | Results |
| --- | --- |
| `obm.mission.actor(name)` | `obm.Ref?` |
| `obm.mission.add_objective(text, target?)` | `integer?` |
| `obm.mission.briefing(def, done?, mission?, once?)` | — |
| `obm.mission.campaign(key, def)` | `obm.Campaign` |
| `obm.mission.close_screen()` | — |
| `obm.mission.complete()` | — |
| `obm.mission.complete_all()` | `boolean` |
| `obm.mission.complete_objective(index, tick?)` | — |
| `obm.mission.define(def)` | `obm.Mission` |
| `obm.mission.dir()` | `string` |
| `obm.mission.director(def)` | `obm.Director?`, `string?` |
| `obm.mission.fail(reason?)` | — |
| `obm.mission.game_time()` | `number` |
| `obm.mission.generate(seed, def)` | `obm.ScenarioDef` |
| `obm.mission.held()` | `boolean` |
| `obm.mission.hold(opts?)` | — |
| `obm.mission.level_time()` | `number` |
| `obm.mission.object(name)` | `obm.Ref?` |
| `obm.mission.objectives(mission)` | `obm.MissionObjective[]` |
| `obm.mission.outcome()` | `obm.MissionOutcome?` |
| `obm.mission.play(sound)` | `boolean\|integer\|nil` |
| `obm.mission.release(fade?)` | — |
| `obm.mission.restart()` | `boolean` |
| `obm.mission.results(opts?, mission?)` | — |
| `obm.mission.say(text, kind?, seconds?)` | — |
| `obm.mission.scenario(def)` | `obm.Scenario?`, `string?` |
| `obm.mission.screen_open()` | `boolean` |
| `obm.mission.set_custom_rules(on)` | — |
| `obm.mission.set_objective_text(index, text)` | — |
| `obm.mission.set_target(ref, slot)` | `boolean`, `string?` |
| `obm.mission.show_info(text, exclusive?)` | — |
| `obm.mission.show_objectives(mission)` | — |
| `obm.mission.show_warning(text, exclusive?)` | — |
| `obm.mission.stay(seconds?)` | — |
| `obm.mission.validate(def, resolve?)` | `boolean`, `string?` |

## obm.models

```lua
obm.models.stats()
```

| Call | Results |
| --- | --- |
| `obm.models.clear(owner?)` | — |
| `obm.models.replace(ref_or_pattern, glb_path)` | `integer` |
| `obm.models.stats()` | `obm.ModelStats` |

## obm.mods

```lua
obm.mods.list()
```

| Call | Results |
| --- | --- |
| `obm.mods.current()` | `string` |
| `obm.mods.has_feature(id, name)` | `boolean` |
| `obm.mods.is_active(id)` | `boolean` |
| `obm.mods.list()` | `obm.ModInfo[]` |
| `obm.mods.provide(name)` | — |
| `obm.mods.reload(id?)` | `boolean`, `string?` |

## obm.movies

```lua
obm.movies.playing()
```

| Call | Results |
| --- | --- |
| `obm.movies.playing()` | `boolean` |
| `obm.movies.skip()` | `boolean` |
| `obm.movies.skip_intros(on)` | — |

## obm.music

```lua
obm.music.state()
```

| Call | Results |
| --- | --- |
| `obm.music.available(track)` | `boolean`, `string?` |
| `obm.music.play(track)` | `boolean`, `string?` |
| `obm.music.prevent_action(on)` | `boolean` |
| `obm.music.state()` | `obm.MusicState?` |
| `obm.music.stop(fade?)` | `boolean` |

## obm.navigation

```lua
obm.navigation.draw({})
```

| Call | Results |
| --- | --- |
| `obm.navigation.draw(path, color?)` | — |
| `obm.navigation.gate(lower, upper, open, mask?)` | `obm.Subscription?`, `string?` |
| `obm.navigation.link(from, to, opts?)` | `obm.Subscription` |
| `obm.navigation.obstacle(center, radius)` | `obm.Subscription` |
| `obm.navigation.path(from, to, opts?)` | `obm.PathPoint[]?`, `number\|string` |
| `obm.navigation.reachable(from, to, maxCost?, opts?)` | `boolean`, `number\|string` |

## obm.net

```lua
obm.net.allowed()
```

| Call | Results |
| --- | --- |
| `obm.net.allowed()` | `boolean` |
| `obm.net.close()` | — |
| `obm.net.open(port?)` | `boolean` |
| `obm.net.poll()` | `string?`, `string`, `integer` |
| `obm.net.send(host, port, data)` | `boolean` |

## obm.objectives

```lua
obm.objectives.get("demo")
```

| Call | Results |
| --- | --- |
| `obm.objectives.complete()` | `boolean` |
| `obm.objectives.create(def)` | `obm.Goal?`, `string?` |
| `obm.objectives.get(id)` | `obm.Goal?` |

## obm.physics

```lua
obm.physics.overlap(obm.vec3(0,0,0),100)
```

| Call | Results |
| --- | --- |
| `obm.physics.apply_force(ref, force, seconds, mass?, opts?)` | `boolean`, `string\|obm.Subscription?` |
| `obm.physics.body(ref)` | `obm.Scope?`, `string?` |
| `obm.physics.cast(from, to, radius)` | `obm.CastHit?`, `string?` |
| `obm.physics.constraint(ref, target, opts?)` | `obm.Subscription?`, `string?` |
| `obm.physics.impulse(ref, force)` | `boolean`, `string?` |
| `obm.physics.material(ref, opts)` | `obm.Subscription?`, `string?` |
| `obm.physics.on_collision(ref, fn)` | `obm.Subscription` |
| `obm.physics.overlap(center, radius, kind?)` | `obm.QueryResult[]` |
| `obm.physics.ragdoll(ref, fx?, fy?, fz?, force?)` | `boolean` |
| `obm.physics.raycast(from, to)` | `obm.RaycastHit?`, `string?` |
| `obm.physics.set_velocity(ref, velocity, opts?)` | `boolean`, `string\|obm.Subscription?` |
| `obm.physics.velocity(ref)` | `obm.Vec3?`, `number?` |

## obm.player

```lua
obm.player.get()
```

| Call | Results |
| --- | --- |
| `obm.player.actions()` | `obm.PlayerAction[]` |
| `obm.player.aim_at(ref)` | `boolean`, `string?` |
| `obm.player.aim_target()` | `obm.Ref?` |
| `obm.player.ammo_warning()` | `string?`, `boolean?` |
| `obm.player.crouch(on)` | `boolean`, `string?` |
| `obm.player.do_action(index)` | `boolean`, `string?` |
| `obm.player.equip(ref)` | `boolean`, `string?` |
| `obm.player.face(ref)` | `boolean`, `string?` |
| `obm.player.fire()` | `boolean`, `string?` |
| `obm.player.front_actor()` | `obm.Ref?` |
| `obm.player.get()` | `obm.Player?` |
| `obm.player.get_forward()` | `number?`, `number`, `number` |
| `obm.player.get_health()` | `number` |
| `obm.player.give_default_weapons()` | `boolean` |
| `obm.player.give_item(template)` | `boolean` |
| `obm.player.give_money(delta)` | `integer` |
| `obm.player.grant_item(template, remaining?)` | `obm.Ref?`, `"no_inventory"\|"unavailable"\|"refused"\|"unsupported"\|nil` |
| `obm.player.heal(amount?)` | `boolean` |
| `obm.player.hide_in(ref, x, y, z, yaw?)` | `boolean`, `string?` |
| `obm.player.holster()` | `boolean`, `string?` |
| `obm.player.interaction_targets()` | `obm.Ref[]` |
| `obm.player.inventory()` | `obm.InventoryItem[]` |
| `obm.player.is_walking()` | `boolean` |
| `obm.player.last_stand()` | `obm.LastStand?` |
| `obm.player.outfit()` | `obm.Outfit?` |
| `obm.player.play_anim(name, seconds?)` | `boolean`, `number\|string` |
| `obm.player.push(ref)` | `boolean`, `string?` |
| `obm.player.remove_item(ref)` | `boolean` |
| `obm.player.set_ammo(magazine, reserve?)` | `boolean` |
| `obm.player.set_disguise(ref_or_name)` | `boolean` |
| `obm.player.set_health(hp)` | `boolean` |
| `obm.player.state()` | `obm.PlayerState?` |
| `obm.player.stop()` | — |
| `obm.player.throw_body()` | `obm.Ref\|false`, `string?` |
| `obm.player.use(ref)` | `boolean`, `string?` |
| `obm.player.walk_to(x, y, z, run?)` | `boolean`, `integer\|string` |
| `obm.player.weapon_state()` | `obm.WeaponState?` |

## obm.projectiles

```lua
obm.projectiles.clear("demo")
```

| Call | Results |
| --- | --- |
| `obm.projectiles.clear(owner?)` | — |
| `obm.projectiles.spawn(opts)` | `boolean` |

## obm.props

```lua
obm.props.list()
```

| Call | Results |
| --- | --- |
| `obm.props.clear(owner?)` | — |
| `obm.props.list()` | `obm.Prop[]` |
| `obm.props.remove(id)` | `boolean` |
| `obm.props.set_transform(id, x, y, z, rx?, ry?, rz?, scale?, solid?)` | `boolean` |
| `obm.props.spawn(id, glb_path, x, y, z, rx?, ry?, rz?, scale?, solid?)` | `boolean` |

## obm.rating

```lua
obm.rating.live()
```

| Call | Results |
| --- | --- |
| `obm.rating.display()` | `boolean`, `boolean` |
| `obm.rating.live()` | `obm.Rating?` |

## obm.resources

```lua
obm.resources.list(true)
```

| Call | Results |
| --- | --- |
| `obm.resources.clear(key, mod?)` | `boolean` |
| `obm.resources.handle(key)` | `obm.Subscription?`, `string?` |
| `obm.resources.list(conflicts?)` | `{key:string,owner:string,priority:number,active:boolean,conflict:boolean,order:integer,value:string,source?:string}[]` |
| `obm.resources.priority(value?)` | `number` |

## obm.save

```lua
obm.save.slots()
```

| Call | Results |
| --- | --- |
| `obm.save.can_quick_save()` | `boolean` |
| `obm.save.get_data()` | `any` |
| `obm.save.keep(key, save, load)` | — |
| `obm.save.last()` | `obm.SaveSlot?` |
| `obm.save.load(slot)` | `boolean` |
| `obm.save.loading()` | `boolean` |
| `obm.save.quick_load()` | `boolean` |
| `obm.save.quick_save()` | `boolean` |
| `obm.save.save(slot, name?)` | `boolean` |
| `obm.save.scope()` | `string?`, `string?` |
| `obm.save.set_data(value)` | — |
| `obm.save.slots()` | `obm.SaveSlot[]`, `integer` |

## obm.scene

```lua
obm.scene.name()
```

| Call | Results |
| --- | --- |
| `obm.scene.is_gameplay()` | `boolean` |
| `obm.scene.journey(key)` | `obm.Journey` |
| `obm.scene.load(path)` | — |
| `obm.scene.loading()` | `boolean`, `string?` |
| `obm.scene.menu_open()` | `boolean` |
| `obm.scene.name()` | `string` |

## obm.scripts

```lua
obm.scripts.list()
```

| Call | Results |
| --- | --- |
| `obm.scripts.disable(name_or_ref)` | `obm.Subscription` |
| `obm.scripts.hook_api(name, opts, fn)` | `obm.Subscription` |
| `obm.scripts.list()` | `obm.SceneScript[]` |
| `obm.scripts.on_message(msg, fn)` | `obm.Subscription` |
| `obm.scripts.replace(name, def)` | `obm.Subscription` |
| `obm.scripts.send(ref, msg, sender?)` | `boolean` |
| `obm.scripts.signature(name)` | `string?`, `boolean?` |

## obm.shader

```lua
obm.shader.set_preset("crt")
```

| Call | Results |
| --- | --- |
| `obm.shader.chain(passes)` | — |
| `obm.shader.clear()` | — |
| `obm.shader.load_custom(spv_path?, msl_path?, params?)` | — |
| `obm.shader.set_preset(name, params?)` | — |

## obm.storage

```lua
obm.storage.keys()
```

| Call | Results |
| --- | --- |
| `obm.storage.delete(key)` | `boolean` |
| `obm.storage.exists(key)` | `boolean` |
| `obm.storage.flush()` | `boolean` |
| `obm.storage.keys()` | `string[]` |
| `obm.storage.open(key, opts?)` | `obm.Document?`, `string?` |
| `obm.storage.read(key, backup?)` | `any`, `obm.StorageReadStatus?` |
| `obm.storage.size(key)` | `integer?`, `string?` |
| `obm.storage.update(key, transform, default?)` | `boolean`, `any` |
| `obm.storage.write(key, value, compress?)` | `boolean` |

## obm.sync

```lua
obm.sync.channel("demo",{score=0})
```

| Call | Results |
| --- | --- |
| `obm.sync.channel(name, initial?)` | `obm.Channel` |

## obm.task

```lua
obm.task.list()
```

| Call | Results |
| --- | --- |
| `obm.task.after(seconds, fn, ...)` | `integer` |
| `obm.task.cancel(id)` | `boolean` |
| `obm.task.every(seconds, fn, ...)` | `integer` |
| `obm.task.list(owner?)` | `obm.TaskInfo[]` |
| `obm.task.operation(fn, ...)` | `obm.Operation` |
| `obm.task.pause(id, paused, owner?)` | `boolean` |
| `obm.task.run(fn, ...)` | `integer` |
| `obm.task.wait(seconds?)` | — |
| `obm.task.wait_event(event)` | `any` |
| `obm.task.wait_frames(n?)` | — |
| `obm.task.wait_real(seconds?)` | — |
| `obm.task.wait_until(predicate, timeout?)` | `any`, `string?` |

## obm.time

```lua
obm.time.get_scale()
```

| Call | Results |
| --- | --- |
| `obm.time.frame_limit()` | `number` |
| `obm.time.get_scale()` | `number` |
| `obm.time.is_paused()` | `boolean` |
| `obm.time.local_settings()` | `obm.TimeSettings` |
| `obm.time.now()` | `number` |
| `obm.time.pause(on)` | — |
| `obm.time.real_dt()` | `number` |
| `obm.time.set_scale(scale, follow_pitch?)` | — |
| `obm.time.set_scale_cap(scale?)` | — |

## obm.trigger

```lua
obm.trigger.get("demo")
```

| Call | Results |
| --- | --- |
| `obm.trigger.box(def)` | `obm.Zone` |
| `obm.trigger.get(id)` | `obm.Zone?` |
| `obm.trigger.sphere(def)` | `obm.Zone` |

## obm.ui

```lua
obm.ui.is_visible()
```

| Call | Results |
| --- | --- |
| `obm.ui.begin_disabled(disabled?)` | — |
| `obm.ui.begin_popup(id)` | `boolean` |
| `obm.ui.begin_window(title, x?, y?, w?, h?)` | `boolean` |
| `obm.ui.button(label)` | `boolean` |
| `obm.ui.checkbox(label, value)` | `boolean`, `boolean` |
| `obm.ui.close_popup()` | — |
| `obm.ui.collapsing_header(label, open?)` | `boolean` |
| `obm.ui.colored(color, text)` | — |
| `obm.ui.combo(label, index, items)` | `integer`, `boolean` |
| `obm.ui.copy_to_clipboard(text)` | `boolean` |
| `obm.ui.drag(kind, data)` | — |
| `obm.ui.drop(kind)` | `string?` |
| `obm.ui.end_disabled()` | — |
| `obm.ui.end_popup()` | — |
| `obm.ui.end_window()` | — |
| `obm.ui.focus_next()` | — |
| `obm.ui.image(id, width?, height?)` | — |
| `obm.ui.input_text(label, text?, max_length?)` | `string`, `boolean` |
| `obm.ui.is_visible(owner?)` | `boolean` |
| `obm.ui.label(font, text, size?)` | — |
| `obm.ui.layout(columns, items, render)` | `boolean` |
| `obm.ui.load_font(path, pixels?)` | `integer?` |
| `obm.ui.menu(items, selected?, columns?)` | `integer?`, `boolean?` |
| `obm.ui.navigate(index, count, columns?)` | `integer?`, `boolean` |
| `obm.ui.open_popup(id)` | — |
| `obm.ui.panel(id, opts, draw)` | `obm.Subscription` |
| `obm.ui.row(items)` | — |
| `obm.ui.same_line(offset?, spacing?)` | — |
| `obm.ui.separator()` | — |
| `obm.ui.set_next_item_width(pixels)` | — |
| `obm.ui.set_visible(on)` | — |
| `obm.ui.slider_float(label, value, min, max, format?)` | `number`, `boolean` |
| `obm.ui.slider_int(label, value, min, max)` | `integer`, `boolean` |
| `obm.ui.small_button(label)` | `boolean` |
| `obm.ui.styled(style, draw)` | `...any` |
| `obm.ui.table(id, headers, rows)` | — |
| `obm.ui.tabs(id, labels, active?)` | `integer` |
| `obm.ui.text(text)` | — |
| `obm.ui.text_disabled(text)` | — |
| `obm.ui.text_wrapped(text)` | — |
| `obm.ui.transform(id, x, y, z, yaw, snap?, degrees?)` | `number`, `number`, `number`, `number`, `boolean` |
| `obm.ui.widget(id, initial, draw)` | `obm.Subscription` |

## obm.weapons

```lua
obm.weapons.list()
```

| Call | Results |
| --- | --- |
| `obm.weapons.list()` | `obm.WeaponTemplate[]` |
| `obm.weapons.set_stats(ref_or_name, patch)` | `boolean` |

## obm.world

```lua
obm.world.player()
```

| Call | Results |
| --- | --- |
| `obm.world.actor(ref)` | `obm.Actor?` |
| `obm.world.actor_items(ref)` | `obm.ActorItem[]?` |
| `obm.world.actors(options?)` | `obm.Actor[]` |
| `obm.world.actors_near(x, y, z, radius)` | `obm.Ref[]` |
| `obm.world.bind_hinged_door(ref, locked, opened, scripted?, side?)` | `boolean` |
| `obm.world.bind_sliding_door(ref, locked, opened)` | `boolean` |
| `obm.world.bone_link(child, parent, bone, x?, y?, z?)` | `boolean` |
| `obm.world.cameras()` | `obm.SecurityCamera[]` |
| `obm.world.children(ref?)` | `obm.Ref[]?` |
| `obm.world.components(ref)` | `obm.Components?` |
| `obm.world.contact_response(ref, friction?, restitution?)` | `boolean` |
| `obm.world.create_node(name, parent?, clone?, recursive?)` | `obm.Ref?` |
| `obm.world.destroy_node(ref)` | `boolean` |
| `obm.world.distance(a, b)` | `number?`, `string?` |
| `obm.world.distract(x, y, z, radius?)` | `integer` |
| `obm.world.door(ref)` | `obm.Door?` |
| `obm.world.doors()` | `obm.Door[]` |
| `obm.world.exists(ref)` | `boolean` |
| `obm.world.explode(x, y, z, radius?, damage?, force?)` | `integer` |
| `obm.world.find_by_tag(tag)` | `obm.Ref[]` |
| `obm.world.find_geom(pattern)` | `obm.Ref?` |
| `obm.world.get_pos(ref, center?)` | `number?`, `number`, `number` |
| `obm.world.get_prop(ref, name)` | `any`, `string?` |
| `obm.world.give_actor_item(ref, template)` | `obm.Ref?` |
| `obm.world.ground_height(x, z, y_from?)` | `number?`, `obm.Ref` |
| `obm.world.interactables(max_dist?)` | `{ref:obm.Ref, x:number, y:number, z:number, dist:number, pickup:boolean}[]` |
| `obm.world.item_templates()` | `obm.ItemTemplate[]` |
| `obm.world.items()` | `obm.Item[]` |
| `obm.world.light_links(ref)` | `{ref: obm.Ref, name: string}[]?` |
| `obm.world.map_icons(options?)` | `obm.MapIcon[]` |
| `obm.world.map_labels()` | `{text:string, x:number, y:number, z:number, current:boolean}[]` |
| `obm.world.nav_gate(id?, x?, y?, z?, xx?, yy?, zz?, open?, mask?, priority?)` | `integer\|boolean?` |
| `obm.world.nav_obstacle(id?, x?, y?, z?, radius?)` | `integer\|boolean?` |
| `obm.world.nearby_geoms(max_dist?)` | `obm.NearbyGeom[]` |
| `obm.world.nearest(opts?)` | `obm.QueryResult?` |
| `obm.world.object(ref)` | `obm.WorldObject?` |
| `obm.world.outfits()` | `obm.Outfit[]` |
| `obm.world.override(ref, name, value)` | `obm.Subscription?`, `string?` |
| `obm.world.path(x1, y1, z1, x2, y2, z2, options?)` | `obm.PathPoint[]?`, `number` |
| `obm.world.place_disguise(ref_or_name, x, y, z, yaw?)` | `obm.Ref?`, `string?` |
| `obm.world.player()` | `obm.Player?` |
| `obm.world.props(ref)` | `obm.ObjectProperty[]?` |
| `obm.world.query(opts?)` | `obm.QueryResult[]` |
| `obm.world.raycast(x1, y1, z1, x2, y2, z2)` | `obm.RaycastHit?` |
| `obm.world.ref(name_or_path)` | `obm.Ref?` |
| `obm.world.reparent(ref, parent?)` | `boolean` |
| `obm.world.rigid_component(ref, event?)` | `integer\|boolean?` |
| `obm.world.rigid_motion(ref, x?, y?, z?, impulse?)` | `number?`, `number?`, `number?`, `number?` |
| `obm.world.room_at(x, y, z)` | `obm.Room?` |
| `obm.world.rooms()` | `obm.Room[]` |
| `obm.world.root()` | `obm.Ref?` |
| `obm.world.scene_path(ref)` | `string?` |
| `obm.world.set_actor_hp(ref, hp)` | `boolean` |
| `obm.world.set_actor_outfit(ref, outfit)` | `boolean`, `string?` |
| `obm.world.set_actor_role(ref, role)` | `boolean` |
| `obm.world.set_actor_weapon(ref, template)` | `boolean` |
| `obm.world.set_camera_disabled(ref, disabled)` | `boolean` |
| `obm.world.set_door(ref, action, operator?)` | `boolean` |
| `obm.world.set_pos(ref, x, y, z, yaw?)` | `boolean` |
| `obm.world.set_prop(ref, name, value)` | `boolean`, `string?` |
| `obm.world.set_trespassing(active)` | `boolean` |
| `obm.world.set_yaw(ref, degrees)` | `boolean` |
| `obm.world.spawn_item(template, x, y, z, yaw?)` | `obm.Ref?` |
| `obm.world.sphere_cast(x, y, z, x2, y2, z2, radius, height?, depth?)` | `obm.CastHit?` |
| `obm.world.stow_body(ref)` | `boolean` |
| `obm.world.swap_items(ref_a, ref_b)` | `boolean` |
| `obm.world.tag(ref, tag, enabled?)` | `boolean`, `string?` |
| `obm.world.take_actor_item(ref, item)` | `boolean` |
| `obm.world.traversal_guides()` | `{kind:string, x:number, y:number, z:number, corners:{x:number, y:number, z:number}[], models:obm.Ref[]}[]` |
| `obm.world.trigger_alarm(on)` | `integer` |
| `obm.world.watch(ref, property, fn)` | `obm.Subscription?`, `string?` |

## Quest

| Call | Results |
| --- | --- |
| `Quest:advance(event)` | `boolean`, `string?` |

## Random

| Call | Results |
| --- | --- |
| `Random:integer(low, high)` | `integer` |
| `Random:next()` | `number` |
| `Random:shuffle(list)` | `table` |

## require

| Call | Results |
| --- | --- |
| `require(name)` | `any` |

## Scope

| Call | Results |
| --- | --- |
| `Scope:add(value, dispose?)` | `T` |
| `Scope:disconnect()` | `boolean` |
| `Scope:own(value, dispose?, parent?)` | `obm.Owned` |
| `Scope:run(fn, ...)` | `...any` |

## ScriptSelf

| Call | Results |
| --- | --- |
| `ScriptSelf:wait(seconds)` | — |

## Subscription

| Call | Results |
| --- | --- |
| `Subscription:disconnect()` | `boolean` |

## Timeline

| Call | Results |
| --- | --- |
| `Timeline:call(fn, ...)` | `obm.Timeline` |
| `Timeline:play(from?)` | `obm.Timeline` |
| `Timeline:stop()` | `boolean` |
| `Timeline:wait(seconds)` | `obm.Timeline` |

## Vec

| Call | Results |
| --- | --- |
| `Vec:cross(b)` | `obm.Vec3` |
| `Vec:distance(b)` | `number` |
| `Vec:distance_squared(b)` | `number` |
| `Vec:dot(b)` | `number` |
| `Vec:length()` | `number` |
| `Vec:lerp(b, t)` | `obm.Vec3` |
| `Vec:normalized()` | `obm.Vec3` |
| `Vec:rotate_y(degrees)` | `obm.Vec3` |
| `Vec:to_local(origin, yaw)` | `obm.Vec3` |
| `Vec:to_world(origin, yaw)` | `obm.Vec3` |
| `Vec:unpack()` | `number`, `number`, `number` |

## Voice

| Call | Results |
| --- | --- |
| `Voice:fade(volume, seconds?)` | `boolean` |
| `Voice:stop(seconds?)` | `boolean` |
| `Voice:time(seek?)` | `number?`, `number?` |

## Zone

| Call | Results |
| --- | --- |
| `Zone:contains(point)` | `boolean` |
| `Zone:remove()` | `boolean` |
