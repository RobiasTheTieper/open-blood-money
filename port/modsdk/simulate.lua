-- Portable test double for pure Lua helpers. For native behavior use --runtime.
local bundle, id, entry, frames, library = table.unpack(arg, 1, 5)
package.path = "scripts/?.lua;" .. library .. "/scripts/?.lua;" .. package.path
local listeners, values, running = {}, {}, {}
local frame, now, serial = 0, 0, 0
local function noop() end
local function emit(event, ...)
    local list = listeners[event] or {}
    for i = 1, #list do
        if list[i].active then list[i].fn(...) end
    end
end
local function on(event, fn)
    local list = listeners[event] or {}
    listeners[event] = list
    local item = { active = true, fn = fn }
    function item:disconnect()
        local active = self.active
        self.active = false
        return active
    end
    list[#list + 1] = item
    return item
end
local function resume(job, ...)
    local ok, wait = coroutine.resume(job.thread, ...)
    if not ok then error(debug.traceback(job.thread, wait)) end
    if coroutine.status(job.thread) == "dead" then
        running[job.id] = nil
    else
        job.wake = frame + math.max(1, wait or 1)
    end
end
local function run(fn, ...)
    serial = serial + 1
    local job = { id = serial, thread = coroutine.create(fn) }
    running[serial] = job
    resume(job, ...)
    return job.id
end
local function wait(seconds)
    return coroutine.yield(math.ceil(seconds * 60))
end
local function clone(value)
    if type(value) ~= "table" then return value end
    local t = {}
    for k, v in pairs(value) do
        t[k] = clone(v)
    end
    return t
end
local function read(key)
    if values[key] == nil then return nil, "missing" end
    return clone(values[key])
end
local function write(key, value)
    values[key] = clone(value)
    return true
end
local function empty()
    return {}
end
local function player()
    return { ref = 1, x = 0, y = 0, z = 0 }
end
local function zero()
    return 0, 0, 0
end
local exports = {}
obm = {
    log = print,
    warn = print,
    debug = {},
    ui = { set_visible = noop },
    scene = {
        name = function()
            return "sim"
        end,
    },
    mods = {
        current = function()
            return id
        end,
        list = function()
            return { { id = id, active = true } }
        end,
    },
    exports = {
        register = function(name, fn)
            exports[name] = fn
        end,
    },
    imports = {
        names = function()
            local names = {}
            for name in pairs(exports) do
                names[#names + 1] = name
            end
            return names
        end,
        call = function(_, name, ...)
            return exports[name](...)
        end,
    },
    on = on,
    events = { on = on, emit = emit },
    once = function(event, fn)
        local sub
        sub = on(event, function(...)
            sub:disconnect()
            fn(...)
        end)
        return sub
    end,
    dev = {
        frame = function()
            return frame
        end,
    },
    world = {
        player = player,
        actors = empty,
        items = empty,
        doors = empty,
        cameras = empty,
        get_pos = zero,
        object = player,
    },
    storage = {
        read = read,
        write = write,
        delete = function(key)
            return write(key, nil)
        end,
    },
    time = {
        now = function()
            return now
        end,
        real_dt = function()
            return 1 / 60
        end,
    },
    task = {
        run = run,
        wait = wait,
        wait_frames = coroutine.yield,
        wait_event = function(event)
            assert(event == "frame", "simulation only supports waiting for frame")
            coroutine.yield(1)
            return 1 / 60
        end,
        wait_real = wait,
        cancel = function(n)
            local job = running[n]
            running[n] = nil
            return job ~= nil
        end,
    },
    locale = {
        language = function()
            return "en"
        end,
        get = noop,
    },
    files = {
        read = function(name)
            local file = assert(io.open(name, "rb"))
            local bytes = file:read("a")
            file:close()
            return bytes
        end,
    },
    hud = {
        batch = noop,
        world_to_screen = function()
            return 0, 0, false
        end,
        size = function()
            return { w = 1280, h = 720 }
        end,
        text = noop,
        rect = noop,
        line = noop,
        circle = noop,
        image = noop,
    },
    ai = {},
    audio = {},
    music = {
        available = function()
            return false, "no level music"
        end,
    },
    camera = { set_fov = noop, set_override = noop, clear_override = noop },
    physics = {},
    mission = {},
    dialogue = {},
    lights = {},
    shader = {},
    fx = {},
    difficulty = {},
    atmosphere = {},
}
local reset = assert(loadfile(bundle))(print, print, {})
assert(loadfile(entry))()
emit("init")
emit("scene_loaded", "sim")
emit("mission_ready", "sim", true)
for i = 6, #arg do
    assert(loadfile(arg[i]))()
end
for i = 1, tonumber(frames) do
    frame, now = i, i / 60
    for j = 1, serial do
        local job = running[j]
        if job and job.wake <= frame then resume(job) end
    end
    emit("frame", 1 / 60)
    emit("hud_draw")
end
emit("scene_unload", "sim")
emit("shutdown")
reset(true)
