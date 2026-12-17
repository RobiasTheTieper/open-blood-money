-- Install this test package like any mod. It never writes to the game save.
-- Exercise results that cannot be checked in the asset-free contract host.
local Builder = require("builder")
local function expect(kind, names, ...)
    for name in names:gmatch("%S+") do
        local ok, value = obm.call(name, ...)
        assert(ok and type(value) == kind, name .. " expected " .. kind .. ", got " .. tostring(value))
    end
end

local function checkScene(player)
    expect("string", "scene.name mission.dir platform version locale.language mods.current")
    expect(
        "number",
        [[
        mission.level_time mission.game_time time.get_scale time.real_dt time.now
        player.get_health player.get_forward hud.suspicion_meter hud.edge_shift
        input.mouse_delta world.root resources.priority
    ]]
    )
    expect(
        "boolean",
        [[
        scene.is_gameplay scene.loading scene.menu_open time.is_paused mission.held
        hud.crosshair_shown hud.game_hud_shown hud.osd_visible hud.preview
        input.pad_connected input.pointer_down player.is_walking save.can_quick_save
        ui.is_visible cutscene.playing movies.playing debug.is_open
    ]]
    )
    expect(
        "table",
        [[
        build_info mods.list resources.list task.list storage.keys save.slots
        debug.scopes debug.dependencies debug.listeners debug.resources
        time.local_settings debug.retained world.query
        hud.size player.get player.inventory player.actions player.interaction_targets
        player.state scripts.list props.list difficulty.get cheats.get
        world.actors world.items world.item_templates world.doors world.cameras
        world.rooms world.map_labels world.traversal_guides world.outfits
    ]]
    )
    expect("table", "world.components world.object world.props world.children entity.get", player.ref)
    expect("string", "world.scene_path", player.ref)
    assert(obm.world.exists(player.ref) and obm.world.distance(player.ref, player.ref) == 0)
    local actor = obm.world.actors({ alive = true, limit = 1 })[1]
    if actor then
        expect("table", "world.actor ai.state ai.observe ai.anims", actor.ref)
        expect("boolean", "ai.is_ally ai.is_enforcer ai.is_invulnerable", actor.ref)
        expect("number", "ai.get_forward ai.get_suspicion", actor.ref)
    end
end

obm.on("mission_ready", function(scene)
    local label = obm.platform() .. " " .. scene
    local scope = obm.scope("device")
    local function run()
        local ok, player = obm.call("world.player")
        assert(ok and player, "missing player")
        checkScene(player)
        local point = obm.vec3(player.x, player.y, player.z)
        local entry = { title = "Arrive", position = point, radius = 200, destination = 2 }
        local exit = { title = "Done", position = point, radius = 100, destination = 0 }
        local def = Builder.compile({ { name = "Start", goals = { entry } }, { name = "End", goals = { exit } } })
        assert(obm.validate("mission.director", def))
        local director = scope:add(assert(obm.mission.director(def)))
        local actor = obm.world.actors({ alive = true, limit = 1 })[1]
        local group
        if actor then
            group = scope:add(obm.ai.group({ { ref = actor.ref, role = "host" } }, {
                {
                    at = 0,
                    run = function(ref, role, team)
                        assert(ref == actor.ref and role == "host")
                        team.data.ready = true
                    end,
                },
            }))
        end
        local task = scope:add(obm.task.operation(function()
            obm.task.wait_frames(2)
            return "awake"
        end))
        local clock = scope:add(obm.timeline()
            :wait(0)
            :call(function()
                director.data.checked = true
            end)
            :play())
        local channel = obm.sync.channel("device", { x = 2 })
        local replica = obm.sync.channel("device")
        local base = channel:snapshot()
        assert(replica:reconnect("server", base))
        channel.state.x = 6
        assert(replica:receive("server", channel:delta(base)))
        assert(replica:interpolate(base.state, replica.state, 0.5).x == 4)
        local saved = obm.scene.journey("journey")
        saved.data.scene = scene
        assert(saved:save() and obm.scene.journey("journey").data.scene == scene)
        local treeDef = {
            start = "greeting",
            nodes = {
                greeting = {
                    choices = {
                        {
                            action = function(data)
                                data.met = true
                            end,
                        },
                    },
                },
            },
        }
        local talk = obm.dialogue.conversation("greeting", treeDef)
        if talk.node then assert(talk:choose(1)) end
        assert(obm.dialogue.conversation("greeting", treeDef).data.met)
        local generated = obm.mission.generate(4, { points = { point }, goals = { { id = "here" } } })
        local scenario = scope:add(assert(obm.mission.scenario(generated)))
        local doc = assert(obm.storage.open("device", { default = {} }))
        assert(doc:write({ platform = obm.platform(), scene = scene }))
        assert(doc:read().scene == scene)
        local tree = scope:add(assert(obm.entity.prefab({
            id = "DeviceProbe",
            children = { { id = "Marker" } },
        }, point)))
        assert(tree.nodes.Marker:parent().ref == tree.root.ref)
        local voice = scope:add(assert(obm.audio.start("device-silence.wav", {
            stream = true,
            group = "test.device",
            position = point,
        })))
        local t, duration = voice:time(0.25)
        assert(t and math.abs(t - 0.25) < 0.01 and math.abs(duration - 1) < 0.01)
        local routes = obm.navigation.obstacle(point + obm.vec3(100, 0, 0), 5)
        assert(routes:disconnect())
        local rendered = false
        scope:add(obm.on("hud_draw", function()
            obm.hud.meter(24, 28, 180, 8, 1)
            rendered = true
        end, { scope = "scene" }))
        obm.task.wait_frames(6)
        assert(rendered, "missing HUD draw")
        assert(
            director.id == "stage2" and director.data.checked and not clock.id,
            "mission transition or clock failed"
        )
        assert(scenario.goals.here.complete, "generated trigger did not fire")
        assert(not group or group.data.ready, "group did not start")
        local state, result = task:await()
        assert(state == "completed" and result == "awake", "asynchronous result missing")
        expect("table", "camera.get_pose")
    end
    obm.task.run(function()
        local ok, reason = pcall(run)
        scope:disconnect()
        local status = ok and "DEVICE PASSED" or ("DEVICE FAILED " .. tostring(reason))
        obm.log.info(status, label)
        obm.hud.notify(status .. " " .. label, 10, ok and 0x66ee99 or 0xff7766)
    end)
end)
