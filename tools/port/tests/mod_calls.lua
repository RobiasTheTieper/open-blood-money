-- Exercise the production bindings in an isolated menu without a loaded level.
-- Each case specifies the ordinary arguments and both observable return shapes.
local p, q = obm.vec3(0, 0, 0), obm.vec3(1, 1, 1)
local keys = { { position = p, target = q }, { position = q, target = p } }
local graph = { start = "a", nodes = { a = {} } }
local function noop() end
local function yes()
    return true
end
local function shape(ok, ...)
    if not ok then return "error" end
    local result = {}
    for i = 1, select("#", ...) do
        local v = select(i, ...)
        result[i] = type(v) == "boolean" and tostring(v) or type(v)
    end
    return #result > 0 and table.concat(result, ",") or "void"
end
-- All results matter, including the distinction between nil, false and
-- zero results. Commands with no required arguments may ignore extra input.
-- Task waits and server-only commands are expected to reject the menu host.
local function check(name, good, bad, ...)
    local fn = obm
    for part in name:gmatch("[^.]+") do
        fn = fn[part]
    end
    local accepted, reason = obm.validate(name, ...)
    assert(accepted, name .. " " .. tostring(reason))
    local result = shape(pcall(fn, ...))
    local invalid = shape(pcall(fn, noop))
    assert(result == good, name .. " expected " .. good .. ", got " .. result)
    assert(invalid == bad, name .. " unexpected input expected " .. bad .. ", got " .. invalid)
end

-- core
check("version", "string", "string")
check("platform", "string", "string")
check("build_info", "table", "table")
check("has_feature", "true", "error", "world.player")
check("vec3", "table", "error", 1, 1, 1)
check("warn", "void", "error", "sample")
check("on", "table", "error", "frame", noop)
check("once", "table", "error", "frame", noop)
check("off", "true", "error", "frame", noop)
check("intercept", "table", "error", "suspicion", noop)
check("unintercept", "true", "error", "suspicion", noop)
check("reload", "void", "void")
check("random", "table", "error", 1)
check("state_machine", "table", "error", { initial = "a", states = { a = {} } })
check("timeline", "table", "table")
check("try", "true,true", "true", yes)
check("scope", "table", "error")
check("quest", "table", "error", graph)
check("checkpoint", "table", "error", {})

-- log
check("log", "void", "void", "probe")
check("log.info", "void", "void", "probe")
check("log.warn", "void", "void", "probe")
check("log.error", "void", "void", "probe")
check("log.debug", "void", "void", "probe")

-- math
check("math.lerp", "number", "error", 1, 1, 1)
check("math.smoothstep", "number", "error", 1)
check("math.angle_delta", "number", "error", 1, 1)

-- mods
check("mods.current", "string", "string")
check("mods.list", "table", "table")
check("mods.is_active", "false", "error", "sample")
check("mods.provide", "void", "error", "sample")
check("mods.has_feature", "false", "error", "sample", "sample")
check("mods.reload", "false,string", "error", "unknown")

-- events
check("events.on", "table", "error", "test.sample", noop)
check("events.emit", "number", "error", "test.sample", {})

-- scene
check("scene.name", "string", "string")
check("scene.is_gameplay", "false", "false")
check("scene.load", "void", "error", "sample")
check("scene.loading", "false", "false")
check("scene.menu_open", "false", "false")

-- gamemode
check("gamemode.active", "nil", "nil")
check("gamemode.quit_to_launcher", "void", "void")

-- level
check("level.active", "nil", "nil")
check("level.info", "nil", "nil")
check("level.load_json", "nil", "error", "sample")

-- config
check("config.get", "nil", "error", "sample")
check("config.set", "false", "error", "sample", false)

-- storage
check("storage.size", "nil,string", "error", "sample")
check("storage.exists", "false", "error", "sample")
check("storage.flush", "true", "true")
check("storage.update", "true,true", "error", "sample", yes, true)
check("storage.read", "true", "error", "sample")
check("storage.write", "true,nil", "error", "sample", {})
check("storage.delete", "true,nil", "error", "sample")
check("storage.keys", "table", "table")
check("storage.open", "table", "error", "sample")

-- world
check("world.exists", "false", "error", 1)
check("world.distance", "number", "error", p, p)
check("world.query", "table", "error", {})
check("world.nearest", "nil", "error")
check("world.tag", "false,string", "error", 1, "sample")
check("world.find_by_tag", "table", "table", "sample")
check("world.watch", "nil,string", "error", 1, "sample", noop)
check("world.player", "nil", "nil")
check("world.actors", "table", "error")
check("world.map_icons", "table", "table")
check("world.map_labels", "table", "table")
check("world.traversal_guides", "table", "table")
check("world.interactables", "table", "error")
check("world.actor", "nil", "error", 1)
check("world.set_actor_role", "false", "error", 1, "civilian")
check("world.stow_body", "false", "error", 1)
check("world.set_actor_hp", "false", "error", 1, 1)
check("world.items", "table", "table")
check("world.item_templates", "table", "table")
check("world.spawn_item", "nil", "error", "sample", 1, 1, 1)
check("world.outfits", "table", "table")
check("world.set_actor_weapon", "false", "error", 1, "sample")
check("world.swap_items", "false", "error", 1, 1)
check("world.ref", "nil", "error", "sample")
check("world.find_geom", "nil", "error", "sample")
check("world.light_links", "nil", "error", 1)
check("world.nearby_geoms", "table", "error")
check("world.get_pos", "void", "error", 1)
check("world.set_pos", "false", "error", 1, 1, 1, 1)
check("world.set_yaw", "false", "error", 1, 1)
check("world.set_actor_outfit", "false,string", "error", 1, "sample")
check("world.give_actor_item", "nil", "error", 1, "sample")
check("world.take_actor_item", "false", "error", 1, 1)
check("world.actor_items", "nil", "error", 1)
check("world.explode", "number", "error", 1, 1, 1)
check("world.distract", "number", "error", 1, 1, 1)
check("world.raycast", "nil", "error", 1, 1, 1, 1, 1, 1)
check("world.doors", "table", "table")
check("world.door", "void", "error", 1)
check("world.bind_sliding_door", "false", "error", 1, false, false)
check("world.bind_hinged_door", "false", "error", 1, false, false, false, 1)
check("world.set_trespassing", "false", "false", false)
check("world.place_disguise", "nil,string", "error", 1, 1, 1, 1)
check("world.set_door", "false", "error", 1, "open")
check("world.cameras", "table", "table")
check("world.set_camera_disabled", "false", "error", 1, false)
check("world.trigger_alarm", "number", "number", false)
check("world.object", "nil", "error", 1)
check("world.root", "nil", "nil")
check("world.children", "nil", "error")
check("world.scene_path", "nil", "error", 1)
check("world.props", "nil", "error", 1)
check("world.get_prop", "nil,string", "error", 1, "sample")
check("world.set_prop", "false,string", "error", 1, "sample", {})
check("world.path", "nil", "error", 1, 1, 1, 1, 1, 1)
check("world.rooms", "table", "table")
check("world.room_at", "nil", "error", 1, 1, 1)
check("world.ground_height", "nil", "error", 1, 1)
check("world.actors_near", "table", "error", 1, 1, 1, 1)
check("world.create_node", "void", "error", "sample")
check("world.destroy_node", "false", "error", 1)
check("world.reparent", "false", "error", 1)
check("world.components", "void", "error", 1)
check("world.bone_link", "false", "error", 1, 1, 1)
check("world.rigid_motion", "void", "error", 1)
check("world.sphere_cast", "void", "error", 1, 1, 1, 1, 1, 1, 1)

-- player
check("player.get", "nil", "nil")
check("player.front_actor", "void", "void")
check("player.get_health", "number", "number")
check("player.set_health", "false", "error", 1)
check("player.heal", "false", "error")
check("player.give_money", "number", "error", 1)
check("player.give_item", "true", "error", "sample")
check("player.grant_item", "nil,string", "error", "sample")
check("player.inventory", "table", "table")
check("player.remove_item", "false", "error", 1)
check("player.set_ammo", "false", "error", 1)
check("player.outfit", "nil", "nil")
check("player.get_forward", "nil", "nil")
check("player.set_disguise", "false", "error", 1)
check("player.give_default_weapons", "false", "false")
check("player.aim_target", "nil", "nil")
check("player.weapon_state", "nil", "nil")
check("player.ammo_warning", "nil", "nil")
check("player.last_stand", "nil", "nil")
check("player.interaction_targets", "table", "table")
check("player.walk_to", "false,string", "error", 1, 1, 1)
check("player.stop", "void", "void")
check("player.is_walking", "false", "false")
check("player.face", "false,string", "error", 1)
check("player.aim_at", "false,string", "error", 1)
check("player.actions", "table", "table")
check("player.do_action", "false,string", "error", 1)
check("player.use", "false,string", "error", 1)
check("player.equip", "false,string", "error", 1)
check("player.holster", "false,string", "false,string")
check("player.crouch", "true", "false,string", false)
check("player.fire", "false,string", "false,string")
check("player.push", "false,string", "error", 1)
check("player.play_anim", "false,string", "error", "/Hero_Generic/PushButtonLeft")
check("player.throw_body", "false,string", "false,string")
check("player.hide_in", "false,string", "error", 1, 0, 0, 0)
check("player.state", "nil", "nil")

-- mission
check("mission.set_target", "false,string", "error", 1, 1)
check("mission.validate", "true", "false,string", {})
check("mission.set_custom_rules", "void", "error", false)
check("mission.complete", "void", "void")
check("mission.complete_all", "false", "false")
check("mission.hold", "void", "error")
check("mission.release", "void", "void")
check("mission.held", "false", "false")
check("mission.restart", "false", "false")
check("mission.stay", "void", "error")
check("mission.fail", "void", "error")
check("mission.level_time", "number", "number")
check("mission.game_time", "number", "number")
check("mission.set_objective_text", "void", "error", 1, "sample")
check("mission.complete_objective", "void", "error", 1)
check("mission.add_objective", "nil", "error", "sample")
check("mission.show_info", "void", "error", "sample")
check("mission.show_warning", "void", "error", "sample")
check("mission.define", "table", "error", {})
check("mission.actor", "nil", "error", "sample")
check("mission.object", "nil", "error", "sample")
check("mission.outcome", "nil", "nil")
check("mission.dir", "string", "string")
check("mission.play", "false", "error", "sample")
check("mission.say", "void", "void", "hello")
check("mission.scenario", "table", "nil,string", {})

-- rating
check("rating.live", "nil", "nil")
check("rating.display", "false,false", "false,false")

-- difficulty
check("difficulty.get", "nil", "nil")
check("difficulty.set", "void", "error", {})
check("difficulty.reset", "void", "void")

-- weapons
check("weapons.list", "table", "table")
check("weapons.set_stats", "false", "error", 1, {})

-- interactions
check("interactions.define", "void", "error", "sample", { approach = p })
check("interactions.use", "nil,string", "nil,string", 1, "sample")
check("interactions.current", "nil", "nil", 1)
check("interactions.cancel", "false", "false", 1)
check("interactions.status", "table", "nil", "sample")
check("interactions.set_enabled", "true", "false", "sample", false)

-- ai
check("ai.teleport", "false", "error", 1, 1, 1, 1)
check("ai.set_patrol", "true", "error", 1, { p, q })
check("ai.clear_patrol", "true", "error", 1)
check("ai.play_anim", "false,string", "error", 1, "sample")
check("ai.anim_info", "void", "error", 1, "sample")
check("ai.release", "false", "error", 1)
check("ai.noticed", "nil", "error", 1)
check("ai.anims", "nil", "error", 1)
check("ai.drop_weapon", "false", "error", 1)
check("ai.set_enforcer", "void", "error", 1, false)
check("ai.is_enforcer", "false", "error", 1)
check("ai.make_ally", "void", "error", 1, false)
check("ai.is_ally", "false", "error", 1)
check("ai.set_suspicion", "void", "error", 1, 1)
check("ai.get_suspicion", "number", "error", 1)
check("ai.set_invulnerable", "false", "error", 1, false)
check("ai.is_invulnerable", "false", "error", 1)
check("ai.get_forward", "nil", "error", 1)
check("ai.state", "nil", "error", 1)
check("ai.observe", "void", "error", 1)
check("ai.can_see", "nil", "error", 1, 1)
check("ai.go_to", "false", "error", 1, 1, 1, 1)
check("ai.stop", "false", "error", 1)
check("ai.alert", "false", "error", 1, "strange")
check("ai.knock_out", "false", "error", 1)
check("ai.clip", "void", "error", 1, "sample")
check("ai.behaviour", "table", "table", { selector = { noop } })
check("ai.schedule", "table", "error", 1, {})

-- dialogue
check("dialogue.say", "void", "error", "sample", "sample")
check("dialogue.tree", "table", "error", graph)

-- time
check("time.set_scale", "void", "error", 1)
check("time.set_scale_cap", "void", "error")
check("time.get_scale", "number", "number")
check("time.pause", "void", "void", false)
check("time.is_paused", "false", "false")
check("time.real_dt", "number", "number")
check("time.now", "number", "number")
check("time.frame_limit", "number", "number")

-- physics
check("physics.ragdoll", "false", "error", 1)
check("physics.apply_force", "false,string", "error", 1, p, 1)
check("physics.overlap", "table", "error", p, 1)
check("physics.raycast", "nil", "error", p, q)
check("physics.set_velocity", "false,string", "error", 1, p)
check("physics.velocity", "void", "error", 1)
check("physics.cast", "void", "error", p, q, 1)
check("physics.impulse", "false,string", "error", 1, p)
check("physics.on_collision", "table", "error", 1, noop)

-- camera
check("camera.set_fov", "void", "error", 1)
check("camera.shake", "void", "error", 1)
check("camera.get_pose", "nil", "nil")
check("camera.set_override", "void", "error", 1, 2, 3, 4, 5, 6)
check("camera.clear_override", "void", "void")
check("camera.path", "table", "error", keys)
check("camera.stop", "true", "void")
check("camera.track", "table", "error", 1, q)
check("camera.sequence", "table", "error", { { points = keys } })

-- lights
check("lights.set_global", "void", "error", 1, 1, 1)
check("lights.set_blackout", "void", "error", false)
check("lights.set_flashlight", "void", "error", false)
check("lights.add_point", "true", "error", "sample", 1, 1, 1)
check("lights.add_spot", "true", "error", "sample", 1, 1, 1, 1, 1, 1)
check("lights.remove", "void", "error", "sample")
check("lights.clear", "void", "error")
check("lights.reset", "void", "void")
check("lights.transition", "table", "error", p, p, 1)

-- fx
check("fx.highlight", "false", "error", 1)
check("fx.set_highlight_style", "void", "error", {})
check("fx.highlight_overlay", "false", "error", 1, {}, {})
check("fx.set_weather", "void", "error", "snow")

-- atmosphere
check("atmosphere.set", "void", "error", {})
check("atmosphere.fog", "void", "error")
check("atmosphere.reset", "void", "void")

-- shader
check("shader.set_preset", "void", "error", "crt")
check("shader.load_custom", "void", "error")
check("shader.clear", "void", "void")

-- audio
check("audio.playing", "false", "error", "sample")
check("audio.play", "false", "error", "sample")
check("audio.play_3d", "false", "error", "sample", 1, 1, 1)
check("audio.emitter_gain", "false", "error", "sample", 1)
check("audio.stop_emitter", "false", "error", "sample")
check("audio.attach", "false", "error", "sample", 1)
check("audio.detach", "false", "error", "sample")
check("audio.set_pitch", "void", "error")
check("audio.set_music_layer", "false", "error", "test", "")
check("audio.stop_all", "void", "void")
check("audio.duck_music", "false", "error")
check("audio.set_high_gain", "void", "error", 1)
check("audio.group", "void", "error", "sample", 1)
check("audio.playlist", "table", "error", { { path = "missing.wav", seconds = 0.1 } })
check("audio.start", "nil,string", "error", "sample")
check("audio.playback", "void", "error", "sample")
check("audio.stream", "false", "error", "sample")

-- music
check("music.state", "nil", "nil")
check("music.play", "false,string", "error", "sample")
check("music.stop", "false", "error")
check("music.prevent_action", "false", "error", false)
check("music.available", "false,string", "error", "sample")

-- map
check("map.add_icon", "false,string", "error", "sample", 1, "exit")
check("map.add_label", "false,string", "error", "sample", p, "test")
check("map.remove", "false", "error", "sample")
check("map.clear", "void", "error")

-- models
check("models.replace", "number", "error", 1, "missing.glb")
check("models.clear", "void", "error")
check("models.stats", "table", "table")

-- props
check("props.clear", "void", "error")
check("props.spawn", "true", "error", "sample", "sample", 1, 1, 1)
check("props.set_transform", "true", "error", "sample", 1, 1, 1)
check("props.remove", "true", "error", "sample")
check("props.list", "table", "table")

-- draw3d
check("draw3d.line", "void", "error", 1, 1, 1, 1, 1, 1)
check("draw3d.box", "void", "error", 1, 1, 1, 1, 1, 1)
check("draw3d.sphere", "void", "error", 1, 1, 1, 1)
check("draw3d.cone", "void", "error", 1, 1, 1, 1, 1, 1, 1)
check("draw3d.circle", "void", "error", 1, 1, 1, 1)
check("draw3d.avatar", "void", "error", 1, 1, 1)

-- projectiles
check("projectiles.spawn", "true", "error", {})
check("projectiles.clear", "void", "error")

-- actions
check("actions.register", "true", "error", "sample", {}, noop)
check("actions.set_enabled", "true", "error", "sample", false)
check("actions.unregister", "void", "error", "sample")
check("actions.clear", "void", "void")

-- input
check("input.is_down", "false", "error", "space")
check("input.just_pressed", "false", "error", "space")
check("input.binding_down", "false", "error", "sample")
check("input.binding_pressed", "false", "error", "sample")
check("input.binding_released", "false", "error", "sample")
check("input.binding_info", "nil", "error", "sample")
check("input.mouse_delta", "number,number", "number,number")
check("input.pad_connected", "false", "false")
check("input.pad_axis", "number", "error", "leftx")
check("input.pad_down", "false", "error", "south")
check("input.pad_pressed", "false", "error", "south")
check("input.fast_descend_prompt", "nil", "nil")
check("input.pointer_down", "false", "false")
check("input.pointer", "number,number", "number,number")
check("input.keyboard_prompts", "false", "false")
check("input.set_look_scale", "void", "error", 1)

-- hud
check("hud.suspicion_meter", "number", "number")
check("hud.crosshair_shown", "false", "false")
check("hud.size", "table", "table")
check("hud.weapon_icon", "void", "error", 1, 1, 1, 1)
check("hud.item_silhouette", "false", "error", 1, 1, 1, 1)
check("hud.floorplan", "void", "error", 1, 1, 1, 1, 1)
check("hud.rect", "void", "void", 1, 1, 1, 1, 1)
check("hud.rect_outline", "void", "void", 1, 1, 1, 1, 1)
check("hud.band", "void", "void", 1, 1, 1, 1)
check("hud.text", "void", "void", 1, 1, 1, 1, 1, "sample")
check("hud.text_size", "number,number", "error", 1, "sample")
check("hud.line", "void", "void", 1, 1, 1, 1, 1)
check("hud.circle", "void", "void", 1, 1, 1, 1)
check("hud.arc", "void", "void", 1, 1, 1, 1, 1, 1)
check("hud.polygon", "void", "error", { 0, 0, 1, 1, 1, 0 }, 1)
check("hud.gradient_rect", "void", "void", 1, 1, 1, 1, 1, 1, 1)
check("hud.radial_gradient", "void", "void", 1, 1, 1, 1, 1, 1, 1)
check("hud.push_clip", "void", "void", 1, 1, 1, 1)
check("hud.pop_clip", "void", "void")
check("hud.icon", "void", "error", "exit", 1, 1, 1)
check("hud.progress_bar", "void", "void", 1, 1, 1, 1, 1)
check("hud.load_image", "nil", "error", "sample")
check("hud.image", "void", "void", 1, 1, 1, 1, 1)
check("hud.image_region", "void", "void", 1, 1, 1, 1, 1, 1, 1, 1, 1)
check("hud.snapshot", "nil", "error", "sample", 1, 1, 1, 1)
check("hud.image_ready", "false", "error", 1)
check("hud.icon_target", "void", "void", 1, 1, 1)
check("hud.world_to_screen", "nil,nil,false", "error", 1, 1, 1)
check("hud.logical_to_screen", "number,number", "error", 1, 1)
check("hud.place", "number,number", "error", 1, 1)
check("hud.edge_shift", "number", "number")
check("hud.game_hud_shown", "false", "false")
check("hud.actions", "table", "table")
check("hud.preview", "false", "false")
check("hud.set_vanilla_visible", "void", "error", "health", false)
check("hud.vanilla_visible", "false", "error", "health")
check("hud.set_osd_visible", "void", "error", false)
check("hud.osd_visible", "false", "false")
check("hud.weapon_display", "false,false", "false,false")
check("hud.view_reticle", "false", "false")
check("hud.osd_sound", "void", "error", 1)
check("hud.batch", "void", "error", {})
check("hud.unload_image", "false", "error", 1)
check("hud.meter", "void", "error", 1, 1, 1, 1, 1)
check("hud.notify", "table", "table", "sample")
check("hud.burst", "function", "error", 1, 1, 1, { p })
check("hud.surface", "void", "error", 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1)

-- instinct
check("instinct.objects", "table", "error")
check("instinct.state", "nil", "nil")
check("instinct.sound", "void", "void", false)
check("instinct.duck_emitters", "void", "error", {})

-- gaze
check("gaze.target", "nil", "nil")
check("gaze.pickup", "nil", "nil")

-- ui
check("ui.set_visible", "void", "void", false)
check("ui.is_visible", "true", "error")
check("ui.begin_window", "false", "false", "sample")
check("ui.end_window", "void", "void")
check("ui.text", "void", "void", "sample")
check("ui.separator", "void", "void")
check("ui.text_disabled", "void", "void", "sample")
check("ui.text_wrapped", "void", "void", "sample")
check("ui.same_line", "void", "void")
check("ui.button", "false", "false", "sample")
check("ui.small_button", "false", "false", "sample")
check("ui.checkbox", "false,false", "false,false", "sample", false)
check("ui.slider_float", "number,false", "error", "sample", 0, 0, 1)
check("ui.slider_int", "number,false", "error", "sample", 0, 0, 1)
check("ui.combo", "number,false", "error", "sample", 1, { "row" })
check("ui.set_next_item_width", "void", "void", 1)
check("ui.collapsing_header", "false", "error", "sample")
check("ui.open_popup", "void", "void", "sample")
check("ui.begin_popup", "false", "error", "sample")
check("ui.end_popup", "void", "void")
check("ui.close_popup", "void", "void")
check("ui.begin_disabled", "void", "void")
check("ui.end_disabled", "void", "void")
check("ui.input_text", "string,false", "error", "sample")
check("ui.copy_to_clipboard", "false", "error", "sample")
check("ui.colored", "void", "error", 1, "sample")
check("ui.image", "void", "error", 1)
check("ui.navigate", "number,false", "error", 1, 2)
check("ui.row", "void", "error", { noop })
check("ui.table", "void", "error", "sample", { "field" }, {})
check("ui.tabs", "number", "error", "sample", { "one" })
check("ui.widget", "table", "error", "sample", {}, noop)
check("ui.menu", "number,false", "error", { { label = "test" } })
check("ui.load_font", "void", "error", "sample")
check("ui.label", "void", "error", 1, "sample")
check("ui.drag", "void", "error", "sample", "payload")
check("ui.drop", "void", "error", "sample")
check("ui.focus_next", "void", "void")

-- task
check("task.after", "number", "error", 1, noop)
check("task.every", "number", "error", 1, noop)
check("task.wait_until", "true", "error", yes)
check("task.wait_event", "error", "error", "frame")
check("task.run", "number", "number", noop)
check("task.wait", "error", "error", 0)
check("task.wait_real", "error", "error", 0)
check("task.wait_frames", "error", "error", 1)
check("task.cancel", "true", "error", 1)
check("task.list", "table", "error")
check("task.pause", "false", "error", 1, false)

-- json
check("json.encode", "string", "string", { x = 1 })
check("json.decode", "table", "error", '{"x":1}')

-- locale
check("locale.get", "nil", "error", "sample")
check("locale.language", "string", "string")
check("locale.format", "string", "error", "sample")
check("locale.register", "void", "error", "sample", {})
check("locale.select", "void", "error")

-- menu
check("menu.current", "nil", "nil")
check("menu.select", "false,string", "false,string", 1)
check("menu.back", "false,string", "false,string")
check("menu.pause", "false,string", "false,string")
check("menu.resume", "false,string", "false,string")

-- cutscene
check("cutscene.playing", "false,false", "false,false")
check("cutscene.skip", "false,string", "false,string")

-- debug
check("debug.inspect", "string", "string", {})
check("debug.resources", "table", "error")
check("debug.profile", "void", "error", "sample", noop)
check("debug.add_tab", "table", "error", "sample", noop)
check("debug.open", "void", "error")
check("debug.close", "void", "void")
check("debug.is_open", "false", "false")
check("debug.evaluate", "number", "error", "6*7")
check("debug.listeners", "table", "error")
check("debug.profiler", "table", "table")
check("debug.watch_files", "false", "true", false)
check("debug.breakpoint", "false", "error", "probe/scripts/main.lua", 1, false)
check("debug.resume", "false", "false")
check("debug.snapshot", "false,string", "false,string")

-- dev
check("dev.frame", "number", "number")
check("dev.wait", "error", "error", 1)
check("dev.wait_until", "error", "error", yes)
check("dev.run", "number", "number", noop)
check("dev.tasks", "table", "table")
check("dev.cancel", "false", "error", 1)
check("dev.pause", "error", "error")
check("dev.resume", "error", "error")
check("dev.is_paused", "false", "false")
check("dev.step", "error", "error")
check("dev.press", "number", "error", "space", 1)
check("dev.key", "void", "error", "space")
check("dev.input", "number", "error", "1 5 space 1")
check("dev.clear_input", "void", "void")
check("dev.input_tick", "number", "number")
check("dev.screenshot", "nil,string", "error")
check("dev.log", "table", "table")
check("dev.stats", "table", "error")
check("dev.mod_save", "table", "error", "sample")
check("dev.status", "table", "table")
check("dev.states", "table", "table")
check("dev.save_state", "void", "error", "sample")
check("dev.load_state", "void", "error", "sample")
check("dev.delete_state", "void", "error", "sample")
check("dev.settings", "table", "table")
check("dev.set_setting", "false", "error", "sample", false)
check("dev.pixel", "nil,string", "error", 1, 1)
check("dev.compare", "nil,string", "error", "sample", "sample")
check("dev.trace", "void", "error", "OPENBLOOD_TRACE_SCRIPT_CALLS", false)
check("dev.traces", "table", "table")
check("dev.env", "error", "error", "sample")
check("dev.view", "table", "error", { rooms = false, range = 100 })
check("dev.freeze_ai", "void", "void", false)
check("dev.noclip", "true", "false", false)
check("dev.freecam", "true", "false", false)
check("dev.restart_mission", "false", "false")
check("dev.seed", "void", "error")
check("dev.memory", "table", "table")
check("dev.dump", "string", "string", {})
check("dev.quit", "void", "void")

-- cheats
check("cheats.get", "table", "table")
check("cheats.set", "void", "error", {})

-- save
check("save.can_quick_save", "false", "false")
check("save.quick_save", "false", "false")
check("save.quick_load", "false", "false")
check("save.slots", "table,number", "table,number")
check("save.last", "nil", "nil")
check("save.save", "false", "error", 1, "probe")
check("save.load", "false", "error", 1)
check("save.set_data", "void", "error", {})
check("save.get_data", "table", "table")
check("save.keep", "void", "error", "probe", function() return 1 end, function() end)
check("save.loading", "false", "false")
check("save.scope", "nil,string", "nil,string")

-- movies
check("movies.playing", "false", "false")
check("movies.skip_intros", "void", "void", false)
check("movies.skip", "false", "false")

-- ghost
check("ghost.clear", "void", "error")
check("ghost.start_record", "void", "void")
check("ghost.stop_record", "table", "table")
check("ghost.play", "true", "error", "sample", {})
check("ghost.set_pose", "true", "error", "sample", 1, 1, 1)
check("ghost.remove", "void", "error", "sample")

-- net
check("net.allowed", "false", "false")
check("net.open", "false", "error", 0)
check("net.send", "false", "error", "127.0.0.1", 1, "")
check("net.poll", "nil", "nil")
check("net.close", "void", "void")

-- contracts
check("contracts.list", "table", "table")
check("contracts.active", "nil", "nil")
check("contracts.start", "false", "error", "sample")
check("contracts.clear", "void", "void")
check("contracts.save", "true,string", "error", {})
check("contracts.delete", "true", "error", "sample")

-- scripts
check("scripts.list", "table", "table")
check("scripts.send", "false", "error", 1, "sample")
check("scripts.on_message", "table", "error", "sample", noop)
check("scripts.hook_api", "table", "error", "Silevelcontrol__Missionfailed", noop)
check("scripts.disable", "table", "error", "sample")
check("scripts.replace", "table", "error", "sample", {})
check("scripts.signature", "nil", "error", "sample")

-- animation
check("animation.attach", "nil,string", "error", 1, 1)
check("animation.play", "nil,string", "error", 1, "sample")
check("animation.bone", "nil,string", "error", 1, 1, 1)

-- assets
check("assets.preload", "table", "error", "mod.json")
check("assets.unload", "true", "error", "mod.json")

-- commands
check("commands.complete", "table", "error", "sample")
check("commands.register", "void", "error", "sample", noop)
check("commands.run", "void", "error", "/sample")

-- effects
check("effects.decal", "table", "error", { id = 1, w = 4, h = 4 }, p, 1, 1)
check("effects.environment", "void", "error", {})
check("effects.fade", "table", "error", 1, 1, 1)
check("effects.particles", "table", "error", p, { p })
check("effects.grade", "table", "error", { r = 1 }, { r = 0 }, 1)

-- entity
check("entity.get", "nil,string", "error", 1)
check("entity.create", "nil,string", "error", "sample")
check("entity.spawner", "table", "error", { name = "sample" })

-- exports
check("exports.register", "void", "error", "sample", noop)

-- files
check("files.json", "table", "error", "mod.json")
check("files.list", "table", "error")
check("files.read", "string", "error", "mod.json")

-- imports
check("imports.call", "void", "error", "probe", "sample")
check("imports.get", "table", "error", "probe")
check("imports.names", "table", "error", "probe")

-- navigation
check("navigation.draw", "void", "error", {})
check("navigation.path", "nil", "error", p, p)
check("navigation.reachable", "false,nil", "error", p, p)
check("navigation.obstacle", "table", "error", p, 1)
check("navigation.link", "table", "error", p, q)

-- objectives
check("objectives.complete", "true", "true")
check("objectives.create", "table", "error", { id = "sample" })
check("objectives.get", "table", "nil", "sample")

-- resources
check("resources.clear", "false", "false", "sample")
check("resources.list", "table", "table")
check("resources.priority", "number", "error")
check("resources.handle", "nil,string", "nil,string", "sample")

-- trigger
check("trigger.box", "table", "error", { id = "box", position = p, half_extents = q })
check("trigger.get", "nil", "nil", "sphere")
check("trigger.sphere", "table", "error", { id = "sphere", position = p, radius = 1 })

-- inventory
check("inventory.find", "void", "void", "sample")
check("inventory.loadout", "table", "error", {})

-- sync
check("sync.channel", "table", "error", "sample")

-- Exercise real file-backed and decoded audio without an output device.
for _, stream in ipairs({ true, false }) do
    local voice = assert(obm.audio.start("probe.wav", { stream = stream }))
    local pos, duration = voice:time(0.75)
    assert(math.abs(duration - 1) < 0.001 and math.abs(pos - 0.75) < 0.001)
    assert(not pcall(voice.stop, voice, "invalid") and voice:time())
    assert(voice:stop() and not voice:stop())
    assert(not obm.audio.start("mod.json", { stream = stream }))
end
for i = 1, 8 do
    assert(obm.audio.set_music_layer("test", "probe.wav", 1, 0))
    assert(not obm.audio.set_music_layer("test", "mod.json", 1, 0))
    assert(obm.audio.set_music_layer("test", "second.wav", 1, 0))
    assert(obm.audio.set_music_layer("test", "", 0, 0))
end

local zipped = assert(obm.audio.start("archived.wav", { stream = true, position = p, group = "scene.air" }))
obm.audio.group("scene", 0.5)
assert(zipped:time(0.9) and zipped:time(0.1) and zipped:stop())

check("debug.scopes", "table", "error", "*")

check("entity.component", "nil,string", "error", 1, "signal", {})
check("entity.components", "table", "error", 1)
check("entity.prefab", "nil,string", "error", { name = "preview" })
check("actions.context", "table", "error", "test", { label = "Use" }, noop)
check("ai.relations", "table", "error", {})
local mission = {
    def = {}, started = false, state = "idle", targets = {}, exits = {}, exit_objective = 1, time = 0,
    escaped = false, ended = false, briefing = false, data = {},
}
check("mission.objectives", "table", "error", mission)
check("mission.screen_open", "false", "false")
check("mission.close_screen", "void", "void")
check("mission.briefing", "void", "error", "sample")
obm.mission.close_screen()
check("mission.show_objectives", "void", "error", mission)
obm.mission.close_screen()
check("mission.results", "void", "error", { delay = 60 })
check("mission.campaign", "table", "error", "trip", { start = "a", stages = { a = {} } })
check("mission.director", "table", "error", { start = "a", encounters = { a = {} } })
check("cutscene.sequence", "table", "error", { { at = 0, run = noop } }, { duration = 1 })

local order = {}
local scope = obm.scope("ownership")
local first = scope:own(function()
    order[#order + 1] = "parent"
end)
scope:own(function()
    order[#order + 1] = "child"
end, nil, first)
assert(first:disconnect() and not first:disconnect() and table.concat(order) == "childparent")
scope:disconnect()
local social = obm.ai.relations()
social:join("A", "staff")
social:change("staff", "guest", 35, true)
assert(social:score("A", "guest") == 35 and obm.ai.relations(social:snapshot()):score("guest", "A") == 35)
local tour = obm.mission.campaign(
    "tour",
    { scope = "mod", start = "checkin", stages = { checkin = { go = "lobby" }, lobby = { stop = true } } }
)
assert(tour:advance("go", function(data)
    data.score = 10
end))
assert(tour:read().stage == "lobby" and tour:advance("stop") and tour:read().finished)
local d =
    assert(obm.mission.director({ start = "a", encounters = { a = { transitions = { next = "b" } }, b = {} } }))
assert(not d:dispatch("skip") and d:dispatch("next") and d.id == "b")
assert(d:disconnect() and not d:enter("a"))
local server, client = obm.sync.channel("score", { n = 2 }), obm.sync.channel("score", { n = 0 })
local function add(state, input)
    state.n = state.n + input.n
end
client:predict({ n = 1 }, add)
client:predict({ n = 3 }, add)
local packet = server:snapshot()
assert(client:reconcile("s", packet, 1) and client.state.n == 5)
assert(not client:reconcile("s", packet, 1) and not client:reconcile("s", packet, 3))

check("world.nav_obstacle", "void", "error", nil, 1, 2, 3, 5)

check("shader.chain", "void", "error", { { spv = "a.spv" }, { msl = "b.msl" } })
obm.shader.clear()

check("effects.emitter", "table", "error", p, { q }, { duration = 1 })

check("ui.transform", "number,number,number,number,false", "error", "cursor", 0, 0, 0, 0)

check("ui.styled", "void", "error", { text = 0xffffff }, noop)
check("ui.layout", "false", "error", 2, { 1, 2 }, noop)
check("ui.panel", "table", "error", "panel", {}, noop)

check("world.contact_response", "false", "error", 1, 0.5, 0)
check("world.override", "nil,string", "error", 1, "Position", p)
check("physics.material", "nil,string", "error", 1, {})
check("physics.constraint", "nil,string", "error", 1, p)

check("call", "true,number", "false,string", "math.lerp", 1, 2, 0.5)

local valid, flag = obm.call("scene.is_gameplay")
assert(valid and flag == false)
assert(not obm.call("math.lerp", 0 / 0, 1, 1))
assert(not obm.call("world.get_prop", 1, "unknown"))
assert(not obm.call("world.set_pos", "wrong", 0, 0, 0))
assert(not obm.call("missing.namespace"))
assert(not obm.call("math.lerp", 1, 2))

check("world.nav_gate", "void", "error", nil, 0, 0, 0, 1, 1, 1, true)
check("navigation.gate", "nil,string", "error", p, q, false)

check("validate", "true", "false,string", "scene.name")
check("debug.retained", "table,table", "error")

local baseline = obm.debug.retained()
local tracked = obm.scope("growth")
for i = 1, 1000 do
    assert(tracked:own(noop):disconnect())
end
local _, added = obm.debug.retained(baseline)
assert(#added == 1 and added[1].added == 1 and added[1].owner == "probe" and added[1].source:find("contract"))
tracked:disconnect()
assert(#select(2, obm.debug.retained(baseline)) == 0)
assert(obm.validate("player.face", 1.3, 1, 1))
assert(obm.validate("scripts.hook_api", "demo", noop))

check("world.rigid_component", "void", "error", 1)
check("physics.body", "nil,string", "error", 1)

assert(not obm.validate("world.query", false))
assert(not obm.validate("world.distance", "invalid", p))
assert(obm.validate("world.distance", 1, p))

check("debug.dependencies", "table", "error")
check("task.operation", "table", "table", noop)
check("ai.action", "table", "error", { tick = yes })
check("ai.group", "table", "error", { { ref = 1, role = "lead" } }, {})
check("mission.generate", "table", "error", 42, { goals = { { id = "a" } }, points = { p } })
check("dialogue.conversation", "table", "error", "talk", graph)
check("scene.journey", "table", "error", "visit")

do
    local scope = obm.scope("auto")
    local count = 0
    scope:run(function()
        obm.events.on("probe.scoped", function()
            count = count + 1
        end)
        local child = obm.scope("inner")
        child:add(noop)
        local handle = scope:own(noop)
        scope:own(noop, nil, handle)
    end)
    assert(#obm.debug.dependencies() >= 5)
    obm.events.emit("probe.scoped", {})
    scope:disconnect()
    obm.events.emit("probe.scoped", {})
    assert(count == 1)
    local failed = obm.task.operation(function()
        error("deliberate")
    end)
    assert(failed:await() == "failed")
    local done = obm.task.operation(function()
        return nil, 3
    end)
    local status, first, last = done:await()
    assert(status == "completed" and first == nil and last == 3 and not done:cancel())
    local job = obm.task.operation(function()
        obm.task.wait(100)
    end)
    job:on_complete(function(s)
        assert(s == "cancelled")
        count = count + 1
    end)
    assert(job:cancel() and not job:cancel() and count == 2)
    local interrupted = 0
    local action = obm.ai.action({
        tick = function()
            return "running"
        end,
        cancel = function()
            interrupted = interrupted + 1
        end,
    })
    local brain = obm.ai.behaviour({ sequence = { action } })
    assert(brain:tick() == "running" and brain:interrupt() and not brain:interrupt() and interrupted == 1)
    local def = {
        start = "a",
        nodes = {
            a = {
                enter = function(d)
                    d.visits = (d.visits or 0) + 1
                end,
                choices = {
                    {
                        to = "b",
                        action = function(d)
                            d.answer = 3
                        end,
                    },
                },
            },
            b = { choices = { {} } },
        },
    }
    local talk = obm.dialogue.conversation("branch", def)
    if talk.id == "a" then assert(talk:choose(1)) end
    local restored = obm.dialogue.conversation("branch", def)
    assert(restored.data.visits == 1 and restored.data.answer == 3)
    if restored.id then assert(restored.id == "b" and restored:choose()) end
    assert(not obm.dialogue.conversation("branch", def).id)
    local journey = obm.scene.journey("world")
    journey.data.day = 4
    assert(journey:save() and obm.scene.journey("world").data.day == 4)
    local server = obm.sync.channel("delta", { x = 2, stable = { v = 3 }, gone = 4 })
    local client = obm.sync.channel("delta")
    local base = server:snapshot()
    server.state.x, server.state.gone = 8, nil
    local packet = server:delta(base)
    assert(not packet.state.stable and not client:receive(1, packet))
    assert(client:receive(1, base))
    client.state.stable.v = 100
    assert(client:receive(1, packet) and client.state.stable.v == 3 and not client.state.gone)
    assert(client:interpolate(base.state, client.state, 0.5).x == 5)
    assert(not client:reconnect(1, packet) and client:reconnect(1, base))
    local sequence = obm.cutscene.sequence({ { at = 4, run = noop } }, {
        on_complete = function()
            count = count + 1
        end,
    })
    assert(sequence:pause():seek(3).elapsed == 3 and sequence:skip() and not sequence:skip() and count == 3)
end

assert(not obm.validate("world.set_door", 1, "jam"))
assert(not obm.validate("on", "frame", function(dt, extra) end))
assert(obm.validate("on", "frame", function() end))
assert(not obm.validate("on", "frame", noop, { scope = "world" }))
assert(not obm.validate("trigger.sphere", { id = "a", position = p, on_enter = function(a, b, c) end }))
local valid, reason = obm.validate(
    "mission.director",
    {
        start = "a",
        encounters = {
            a = { scenario = { goals = { { id = "goal", required = "bad" } } } },
        },
    }
)
assert(not valid and reason:find("goals%[1%].required"), reason)
assert(not obm.validate("cutscene.sequence", { { at = 0, clip = { ref = 1, name = "a", weight = false } } }))
assert(not obm.validate("ai.group", { { ref = 1 } }, { { at = 1, run = "invalid" } }))
assert(not obm.validate("scene.load", {}))
assert(not obm.debug.evaluate("obm", "absent_mod"))

check("time.local_settings", "table", "table")
obm.time.set_scale(1.25, false)
obm.time.set_scale_cap(0.9)
obm.input.set_look_scale(0.6)
local rollback = assert(obm.mission.director({
    start = "first",
    encounters = {
        first = {},
        second = {
            enter = function()
                obm.time.set_scale(2, true)
                obm.time.set_scale_cap(0.2)
                obm.input.set_look_scale(0.8)
                obm.resources.priority(999)
                error("cancel")
            end,
        },
    },
}))
local priorityBefore = obm.resources.priority()
assert(not rollback:enter("second"))
local settings = obm.time.local_settings()
assert(not settings.follow_pitch and settings.scale == 1.25 and math.abs(settings.cap - 0.9) < 0.001)
assert(math.abs(settings.look_scale - 0.6) < 0.001 and obm.resources.priority() == priorityBefore)
rollback:disconnect()
obm.time.set_scale(1)
obm.time.set_scale_cap(1)
obm.input.set_look_scale(1)

do
    local outer, inner = obm.scope("first"), obm.scope("next")
    local before = obm.debug.resources().lights
    assert(outer:run(obm.lights.add_point, "scoped", 0, 0, 0))
    assert(inner:run(obm.lights.add_point, "scoped", 0, 1, 0))
    assert(inner:run(obm.lights.add_point, "scoped", 0, 2, 0))
    assert(inner.info.resources == 1)
    inner:disconnect()
    assert(obm.debug.resources().lights == before + 1)
    outer:disconnect()
    assert(obm.debug.resources().lights == before)
end
