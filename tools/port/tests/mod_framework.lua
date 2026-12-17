-- Shared production VM and portable simulator checks. No mission files required.
local scene = obm.world
local p = obm.vec3(0, 0, 0)
local rows, reads = {}, 0
for i = 1, 512 do
    rows[i] = { ref = i, name = "row" .. i, x = (i % 32 - 16) * 110, y = i % 5, z = (i // 32 - 8) * 125 }
end
scene.actors = function()
    reads = reads + 1
    return rows
end
local out = {}
local expected = {}
for _, row in ipairs(rows) do
    if p:distance_squared(row) <= 600 * 600 then expected[#expected + 1] = row.ref end
end
local before = obm.time.now()
for i = 1, 10 do
    local actual = scene.query({ radius = 600, origin = p, out = out })
    assert(actual == out and #actual == #expected)
    for k, row in ipairs(actual) do
        assert(row.ref == expected[k])
    end
end
assert(reads == 1)
obm.log.info("Benchmark 512 actors, ten radius queries (ms)", (obm.time.now() - before) * 1000)
assert(not pcall(scene.query, { radius = -1 }))
assert(not pcall(obm.random, "zero"))
assert(not pcall(obm.trigger.box, { id = "invalid", half_extents = obm.vec3(-1, 1, 1) }))
assert(not pcall(obm.objectives.create, { id = "locked", depends = { "unknown" } }))
assert(not pcall(obm.timeline().wait, obm.timeline(), -1))
assert(not pcall(obm.commands.register, "bad name", function() end))
assert(not pcall(obm.storage.open, "key", { scope = "invalid" }))
local machine = obm.state_machine({
    initial = "a",
    states = {
        a = { next = "b" },
        b = {
            guard = function()
                return false
            end,
        },
        c = {
            enter = function()
                error("boom")
            end,
        },
    },
})
assert(not machine:dispatch("next") and machine.current == "a")
assert(not pcall(machine.transition, machine, "missing"))
assert(not pcall(machine.transition, machine, "c") and machine.current == "a")
assert(obm.locale.format("hello", {}) ~= nil)
local value = obm.random(17):integer(1, 10)
assert(value >= 1 and value <= 10)
local r = obm.random(9)
for i = 1, 32 do
    assert(r:integer(-1, -1) == -1)
end
local calls, exits = 0, 0
scene.object = function(ref)
    return { ref = ref, path = "test", x = p.x, y = p.y, z = p.z }
end
scene.get_pos = function()
    return p:unpack()
end
scene.set_pos = function(_, x, y, z)
    p = obm.vec3(x, y, z)
    return true
end
scene.raycast = function()
    return nil
end
local z = obm.trigger.sphere({
    id = "origin",
    actors = { 1 },
    position = p,
    radius = 1,
    on_enter = function(actor)
        assert(actor == 1)
        calls = calls + 1
    end,
    on_exit = function(actor)
        assert(actor == 1)
        exits = exits + 1
    end,
})
assert(z:contains(1))
assert(obm.physics.apply_force(1, obm.vec3(10, 0, 0), 2, 2))
assert(obm.physics.velocity(1).x == 10)
local path = { p, obm.vec3(5, 0, 0) }
scene.path = function()
    return path, 5
end
assert(obm.navigation.reachable(1, p, 6) and not obm.navigation.reachable(1, p, 4))
local fired = false
local cancel = obm.timeline()
    :wait(0)
    :call(function()
        fired = true
    end)
    :play()
assert(cancel:stop())
local frame = 0
obm.on("frame", function()
    frame = frame + 1
    if frame == 20 then
        assert(calls == 1 and exits == 1 and z:remove() and not fired)
        obm.log.info("Framework motion and trigger checks passed")
    end
end)

local keys = { { position = p, target = path[2] }, { position = path[2], target = p, duration = 1 } }
local camera = obm.camera.path(keys, { spline = true, ease = "ease_out" })
local firedCamera = false
obm.on("frame", function()
    if firedCamera then return end
    firedCamera = true
    local has = false
    for _, layer in ipairs(obm.resources.list()) do
        if layer.key == "camera.pose" then has = true end
    end
    assert(has and camera:disconnect() and not camera:disconnect())
    for _, layer in ipairs(obm.resources.list()) do
        assert(layer.key ~= "camera.pose")
    end
end)
assert(not pcall(obm.camera.path, keys, { ease = "unknown" }))
assert(not pcall(obm.camera.set_fov, 0 / 0))
assert(not pcall(obm.lights.set_global, 1, 1, "bad"))
assert(not pcall(obm.music.stop, "slow"))
local scope, trace = obm.scope(), ""
scope:add(function()
    trace = trace .. "a"
end)
scope:add(function()
    trace = trace .. "b"
end)
assert(scope:disconnect() and not scope:disconnect() and trace == "ba")
assert(not obm.try(function()
    error("bad")
end))
assert(obm.try(function()
    return true
end))
local blocked = obm.navigation.obstacle(obm.vec3(2, 0, 0), 1)
assert(not obm.navigation.path(p, path[2], {
    accept = function()
        return false
    end,
}))
assert(blocked:disconnect())
local link = obm.navigation.link(p, path[2], { cost = 1, tag = "bridge" })
local route, cost = obm.navigation.path(p, path[2], { max_cost = 2 })
assert(cost == 1 and route[#route].link == "bridge")
assert(link:disconnect())
local tree = obm.ai.behaviour({
    sequence = {
        function(c)
            c.n = c.n + 1
            return true
        end,
        function(c)
            return c.n == 1
        end,
    },
}, { n = 0 })
assert(tree:tick() and not tree:tick())
local graph = obm.quest({
    start = "first",
    nodes = {
        first = { choices = { { event = "yes", to = "last" } } },
        last = { choices = { { event = "end" } } },
    },
})
assert(not graph:advance("skip") and graph:advance("yes") and graph:advance("end") and not graph.node)
local a, b = obm.sync.channel("test", { n = 2 }), obm.sync.channel("test")
local first = a:snapshot()
a.state.n = 3
assert(b:receive("peer", a:snapshot()) and not b:receive("peer", first) and b.state.n == 3)
assert(not b:receive("peer", {}))

local timelineSeen = 0
local preview = obm.timeline()
    :wait(0.1)
    :call(function()
        error("skipped cue")
    end)
    :wait(0.2)
    :call(function()
        timelineSeen = timelineSeen + 1
    end)
preview:play():pause():seek(0.25)
obm.task.after(0.1, function()
    assert(preview.elapsed == 0.25 and timelineSeen == 0)
    preview:pause(false)
end)
obm.task.after(0.4, function()
    assert(timelineSeen == 1 and not preview.id)
end)
local config =
    { points = { { x = 0, y = 0, z = 0 }, { x = 1, y = 0, z = 0 } }, goals = { { id = "one" }, { id = "two" } } }
local sample = obm.mission.generate(101, config)
assert(sample.zones[1].position.x == obm.mission.generate(101, config).zones[1].position.x)
assert(sample.goals[1].id ~= sample.goals[2].id and config.goals[1].id == "one")
local scenario = assert(obm.mission.scenario(sample))
sample.zones[1].on_enter()
assert(scenario.goals[sample.goals[1].id].complete)
scenario:disconnect()

-- Calling seek from a cue schedules another pass on the next update.
local count = 0
local loop = obm.cutscene.sequence({ {
    at = 0,
    run = function(sequence)
        count = count + 1
        sequence:seek(0)
    end,
} })
assert(count == 1)
loop:disconnect()
