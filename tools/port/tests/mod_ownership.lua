-- Run the bundled library against independent engine doubles. Explicitly
-- inspect mutations that cannot be observed by looking at the Lua tables.
local source = assert(io.open(arg[1], "rb")):read("a")
local shared, state = {}, { fov = 1, track = nil, prop = 10, x = 1 }
local function noop() end
local function new(id, staging)
    local callbacks = {}
    local function on(name, fn)
        local list = callbacks[name] or {}
        callbacks[name] = list
        local h = { fn = fn }
        function h:disconnect()
            self.fn = nil
        end
        list[#list + 1] = h
        return h
    end
    local function emit(name, ...)
        local list = callbacks[name] or {}
        for i = 1, #list do
            if list[i].fn then list[i].fn(...) end
        end
    end
    local api = {
        mods = {
            current = function()
                return id
            end,
        },
        on = on,
        log = noop,
        warn = noop,
        debug = {},
        math = {},
        storage = {},
        task = {},
        hud = {},
        fx = {},
        lights = {},
        shader = {},
        difficulty = {},
        atmosphere = {},
        audio = {},
        mission = {},
        imports = {},
        exports = {},
        dialogue = {},
        ui = {},
        physics = {},
        files = {},
        locale = {},
        dev = {},
        player = {
            get_health = function()
                return state.hp
            end,
            set_health = function(hp)
                state.hp = hp
                return true
            end,
            heal = function(n)
                state.hp = state.hp + n
                return true
            end,
        },
        world = {
            object = function()
                return { path = "a" }
            end,
            get_prop = function(_, k)
                if k == "Matrix" then return { state.angle } end
                return state.prop
            end,
            set_prop = function(_, k, v)
                if k == "Matrix" then
                    state.angle = v[1]
                else
                    state.prop = v
                end
                return true
            end,
            set_yaw = function(_, yaw)
                state.angle = yaw
                return true
            end,
            get_pos = function()
                return state.x, 0, 0
            end,
            set_pos = function(_, v, _, _, yaw)
                state.x, state.angle = v, yaw or state.angle
                return true
            end,
        },
        camera = {
            set_fov = function(fov)
                state.fov = fov
            end,
            set_override = function(x)
                state.eye = x
            end,
            clear_override = function()
                state.eye = nil
            end,
        },
        ai = {
            play_anim = function()
                return true
            end,
            clip = function()
                return state.frame, 1, state.sequence, 10
            end,
            release = function()
                state.releases = (state.releases or 0) + 1
                return true
            end,
        },
        music = {
            state = function()
                return { playing = state.track ~= nil, track = state.track }
            end,
            available = function(track)
                return track == "a" or track == "b", "unknown track"
            end,
            play = function(track)
                state.track = track
                return true
            end,
            stop = function(fade)
                state.fade, state.track = fade, nil
                return true
            end,
        },
    }
    local env = setmetatable({ obm = api }, { __index = _G })
    local cleanup = assert(load(source, "@obm/standard.lua", "t", env))(error, noop, shared, nil, nil, staging)
    api.reset, api.fire = cleanup, emit
    return api
end

do
    local m = new("transition")
    local function scenario()
        return {
            goals = { { id = "go" } },
            zones = { { id = "zone", radius = 5, position = { x = 0, y = 0, z = 0 } } },
        }
    end
    local d = assert(m.mission.director({
        start = "a",
        data = { nested = { score = 1 } },
        encounters = {
            a = { scenario = scenario() },
            b = { scenario = scenario() },
            fail = {
                scenario = scenario(),
                enter = function(data)
                    data.nested.score = 9
                    m.world.set_prop(7, "test", 99)
                    m.camera.set_fov(1.7)
                    error("refused")
                end,
            },
            close = {
                enter = function(_, _, owner)
                    owner:disconnect()
                end,
            },
        },
    }))
    local before = m.objectives.get("go")
    local area = m.trigger.get("zone")
    local ok, reason = d:enter("fail")
    assert(not ok and reason:find("refused") and d.id == "a" and d.data.nested.score == 1)
    assert(state.prop == 10 and state.fov == 1)
    assert(m.objectives.get("go") == before and m.trigger.get("zone") == area)
    local old = d.active
    assert(old:run(function()
        return d:enter("b")
    end))
    assert(
        old.closed and not d.active.closed and m.objectives.get("go") ~= before and m.trigger.get("zone") ~= area
    )
    assert(not before:advance() and not area:remove())
    assert(not d:enter("close") and not d:disconnect() and #m.debug.scopes() == 0)
    assert(not m.objectives.get("go") and not m.trigger.get("zone"))
    local cycle = {}
    cycle.self = cycle
    local component, err = m.entity.component(7, "test", { data = cycle })
    assert(not component and err:find("cyclic") and #m.debug.scopes() == 0)
    local identity = 1
    m.world.object = function()
        return { identity = identity }
    end
    local stale = assert(m.entity.get(7))
    identity = 2
    assert(
        not stale:valid()
            and not stale:components()
            and not stale:destroy()
            and not stale:move({ x = 0, y = 0, z = 0 })
    )
    local ch = m.sync.channel("x", { n = 0 })
    local function inc(s, input)
        s.n = s.n + input.n
    end
    ch:predict({ n = 1 }, inc)
    assert(ch:reconcile("host", { channel = "x", seq = 3, state = { n = 1 } }, 1))
    ch:predict({ n = 2 }, inc)
    ch:forget("host")
    assert(ch:reconcile("host", { channel = "x", seq = 1, state = { n = 100 } }, 0))
    assert(ch.state.n == 100 and ch:predict({ n = 1 }, inc) == 1)
    m.reset(true)
end
local a, b = new("a"), new("b")
assert(a.music.play("a"))
assert(b.music.play("b"))
assert(b.music.stop(2.5) and state.track == "a")
assert(a.music.stop(4.5) and state.track == nil and state.fade == 4.5)
state.track = "a"
assert(b.music.play("b") and b.music.stop(10) and state.track == "a")
state.track = nil
a.resources.priority(2)
a.camera.set_fov(1.3)
assert(not pcall(b.camera.set_fov, "bad") and state.fov == 1.3)
assert(not pcall(b.camera.set_override, 1, 2, 3, 4, 5, 0 / 0))
assert(not pcall(b.lights.set_global, 1, "bad", 1))
assert(not pcall(b.atmosphere.fog, 50, 10, 1))
b.camera.set_fov(1.1)
local old = b.resources.handle("camera.fov")
b.camera.set_fov(1.2)
assert(not old:disconnect() and state.fov == 1.3)
state.hp = 50
local high = assert(a.world.override(7, "test", 80))
local low = assert(b.world.override(7, "test", 40))
assert(state.prop == 80 and high:disconnect() and state.prop == 40 and low:disconnect() and state.prop == 10)
local candidate = new("a", true)
candidate.player.heal(20)
candidate.player.set_health(55)
candidate.resources.priority(3)
candidate.camera.set_fov(1.5)
candidate.world.set_prop(7, "test", 20)
state.angle = 30
candidate.world.set_pos(7, 4, 0, 0, 45)
candidate.world.set_yaw(7, 90)
assert(state.angle == 90)
assert(state.fov == 1.5 and state.x == 4 and state.prop == 20)
candidate.reset(true)
assert(state.hp == 50)
assert(state.fov == 1.3 and state.x == 1 and state.prop == 10 and state.angle == 30)
a.reset(true)
assert(state.fov == 1.2)
b.reset(true)
assert(state.fov == 1 and #a.resources.list() == 0)
local c = new("cinema")
local bag = { { ref = 9, template = "ticket" } }
c.player.inventory = function()
    return bag
end
c.player.grant_item = function(template)
    if template == "missing" then return nil, "unavailable" end
    local item = { template = template, ref = 10 }
    bag[#bag + 1] = item
    return item.ref
end
c.player.remove_item = function(ref)
    assert(ref == 10)
    table.remove(bag)
end
c.player.equip = function()
    return false, "unavailable"
end
assert(not c.inventory.loadout({ "ticket", "key", "missing" }) and #bag == 1)
assert(not c.inventory.loadout({ { template = "key", equip = true } }) and #bag == 1)
assert(not c.mission.scenario({ goals = { { id = "one" }, { id = "one" } } }))
assert(not c.objectives.get("one"))
local scenario = assert(c.mission.scenario({ goals = { { id = "one" } } }))
assert(scenario:disconnect() and not c.objectives.get("one"))
local spawner = c.entity.spawner({ name = "test" })
assert(spawner:disconnect() and not spawner:spawn())
local p, q = c.vec3(0, 0, 0), c.vec3(10, 0, 0)
local keys = { { position = p, target = q }, { position = q, target = p } }
local shot = c.camera.path(keys, { smooth = false })
c.fire("frame", 0.5)
assert(state.eye == 5 and shot:disconnect() and state.eye == nil)
local held = c.camera.path(keys, { hold = true })
c.fire("frame", 1.01)
assert(state.eye == 10 and held:disconnect() and state.eye == nil)
local staleShot = c.camera.path(keys)
c.fire("frame", 0.1)
c.camera.set_override(42, 0, 0, 0, 1, 1)
c.fire("frame", 0.1)
assert(not staleShot:disconnect() and state.eye == 42, "stale path cleared manual pose")
c.camera.clear_override()
local calls = 0
local graph = c.quest({
    start = "origin",
    nodes = {
        origin = {
            choices = {
                {
                    event = "left",
                    to = "left",
                    when = function()
                        calls = calls + 1
                        return calls == 1
                    end,
                },
                { event = "right", to = "right" },
            },
        },
        left = {},
        right = {},
    },
})
assert(graph:advance("left") and calls == 1 and graph.id == "left", "guard evaluated twice")
local ended, interrupted = 0, 0
state.sequence, state.frame = 1, 0
local opts = {
    on_complete = function()
        ended = ended + 1
    end,
    on_interrupt = function()
        interrupted = interrupted + 1
    end,
}
local clip = c.animation.play(7, "run", opts)
state.sequence = 2
c.fire("animation_ended", 1, true)
assert(clip.done and interrupted == 1 and ended == 0)
clip = c.animation.play(7, "run", opts)
state.frame = 10
c.fire("frame", 0.02)
state.sequence = nil
c.fire("animation_ended", 2, false)
assert(clip.done and interrupted == 1 and ended == 1)
local other = new("other")
state.sequence = 3
local stale = assert(c.animation.play(7, "walk"))
state.sequence = 4
local current = assert(other.animation.play(7, "run"))
local beforeRelease = state.releases
assert(stale:stop() and state.releases == beforeRelease)
assert(current:stop() and state.releases == beforeRelease + 1)
state.sequence = nil
assert(c.animation.play(7, "walk"):stop() and state.releases == beforeRelease + 2)
local locked = false
c.ai.play_anim = function(_, _, params)
    state.sequence = (state.sequence or 0) + 1
    if params.lock then locked = true end
    return true
end
c.ai.release = function(_, _, sequence, unlock)
    if not sequence or unlock then locked = false end
    return true
end
local first = assert(c.animation.play(1, "walk", { lock = true }))
local replacement = assert(c.animation.play(1, "run", { lock = false }))
assert(first.done and not locked and replacement:stop(), "movement lock leaked")
other.reset(true)
c.reset(true)

-- Seeded differential test against a separate priority/order model.
local mods, expected = {}, {}
for i = 1, 8 do
    mods[i] = new("test" .. i)
end
math.randomseed(12567)
local function churn(count)
    for step = 1, count do
        local i = math.random(#mods)
        local m = mods[i]
        if math.random(2000) == 1 then
            local staged = new("test" .. i, true)
            local before = state.prop
            staged.world.set_prop(7, "test", step)
            local priority, scale = math.random(-2, 2), math.random(50, 175) / 100
            staged.resources.priority(priority)
            staged.camera.set_fov(scale)
            if math.random(2) == 1 then
                staged.reset(true)
                assert(state.prop == before)
            else
                staged.reset("commit")
                m.reset(true)
                mods[i] = staged
                expected[i] = { priority = priority, fov = scale, order = step }
            end
        elseif math.random(5) == 1 then
            m.resources.clear("camera.fov")
            expected[i] = nil
        else
            local priority, scale = math.random(-2, 2), math.random(50, 175) / 100
            m.resources.priority(priority)
            m.camera.set_fov(scale)
            expected[i] = { priority = priority, fov = scale, order = step }
        end
        local top
        for _, entry in pairs(expected) do
            if
                not top
                or entry.priority > top.priority
                or (entry.priority == top.priority and entry.order > top.order)
            then
                top = entry
            end
        end
        assert(state.fov == (top and top.fov or 1))
    end
    for i, m in ipairs(mods) do
        m.resources.clear("camera.fov")
        expected[i] = nil
    end
    assert(state.fov == 1)
end
churn(500)
collectgarbage()
local before = collectgarbage("count")
local start = os.clock()
local count = tonumber(os.getenv("OBM_STRESS_STEPS")) or 50000
churn(count)
local elapsed = os.clock() - start
collectgarbage()
local growth = collectgarbage("count") - before
print(("Ownership stress: %d operations, %.3f s, %.1f KiB retained"):format(count, elapsed, growth))
assert(growth < 128, "unexpected retained memory")
assert(elapsed / count < 0.00005, "priority arbitration exceeded 50 microseconds per operation")
