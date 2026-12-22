-- Loaded once per in-game environment, after the native namespaces. Keep the
-- algorithms here so they can be exercised without a running game.
local api, task, world, storage = obm, obm.task, obm.world, obm.storage
local function finite(n)
    assert(type(n) == "number" and n > -math.huge and n < math.huge, "expected a finite number")
    return n
end

function obm.has_feature(path)
    assert(type(path) == "string", "expected an API path")
    path = path:gsub("^obm%.", "")
    if path == "" or path:match("^%.") or path:match("%.$") or path:find("..", 1, true) then return false end
    local current = api
    for part in path:gmatch("[^.]+") do
        if type(current) ~= "table" then return false end
        current = current[part]
    end
    return current ~= nil
end

-- Keep the original call form, including messages containing '%' characters.
local log, warn = api.log, api.warn
local logError, logDebug, shared, selectWinner, origin, staging, observe, callbackArity, front = ...
local journal = staging and {}
local bindings = setmetatable({}, { __mode = "k" })
local function currentContext()
    return bindings[coroutine.running()]
end
local function activeJournal()
    local ctx = currentContext()
    return ctx and ctx.undo or journal
end
local function rollback(entries)
    for i = #entries, 1, -1 do
        local ok, err = pcall(entries[i])
        if not ok then logError(tostring(err)) end
    end
end
-- Scoped jobs may yield. Keep the active scope on the calling thread only.
local function scoped(scope, atomic, fn, ...)
    local thread = coroutine.running()
    local parent = bindings[thread]
    local undo = activeJournal()
    local ctx = { scope = scope, undo = atomic and {} or undo }
    bindings[thread] = ctx
    local result = table.pack(pcall(fn, ...))
    bindings[thread] = parent
    if atomic then
        if not result[1] then
            rollback(ctx.undo)
        elseif undo then
            for _, entry in ipairs(ctx.undo) do
                undo[#undo + 1] = entry
            end
        end
    end
    return table.unpack(result, 1, result.n)
end
local cleanup, epoch = {}, 0
local owner = api.mods.current()
local function onReset(fn)
    cleanup[#cleanup + 1] = fn
end
local function message(...)
    if select("#", ...) == 1 then return tostring(...) end
    local values = {}
    for i = 1, select("#", ...) do
        values[i] = tostring(select(i, ...))
    end
    return table.concat(values, " ")
end
api.log = setmetatable({}, {
    __call = function(_, ...)
        log(message(...))
    end,
})
function obm.log.info(...)
    log(message(...))
end
function obm.log.warn(...)
    warn(message(...))
end
function obm.log.error(...)
    logError(message(...))
end
function obm.log.debug(...)
    logDebug(message(...))
end

function obm.debug.inspect(value)
    local seen, left = {}, 128
    local function show(v, depth)
        if type(v) == "string" then return string.format("%q", v) end
        if type(v) ~= "table" then return tostring(v) end
        if seen[v] then return "<cycle>" end
        if depth == 5 then return "{...}" end
        local parts = {}
        seen[v] = true
        for key, child in next, v do
            left = left - 1
            if left < 0 then
                parts[#parts + 1] = "..."
                break
            end
            parts[#parts + 1] = tostring(key) .. "=" .. show(child, depth + 1)
        end
        seen[v] = nil
        table.sort(parts)
        return "{" .. table.concat(parts, ", ") .. "}"
    end
    return show(value, 0)
end

function obm.task.after(seconds, fn, ...)
    assert(finite(seconds) >= 0 and type(fn) == "function", "expected delay and function")
    return task.run(function(...)
        task.wait(seconds)
        fn(...)
    end, ...)
end

function obm.task.every(seconds, fn, ...)
    assert(finite(seconds) >= 0 and type(fn) == "function", "expected interval and function")
    return task.run(function(...)
        repeat
            task.wait(seconds)
        until fn(...) == false
    end, ...)
end

function obm.task.wait_until(predicate, timeout)
    assert(type(predicate) == "function", "expected a predicate")
    if timeout ~= nil then assert(finite(timeout) >= 0, "negative timeout") end
    local deadline = timeout and (api.time.now() + timeout)
    while true do
        local value = predicate()
        if value then return value end
        if deadline and api.time.now() >= deadline then return nil, "timeout" end
        task.wait_frames()
    end
end

function obm.storage.exists(key)
    local _, status = storage.read(key)
    return status == nil or status == "recovered"
end

-- Writes are synchronous. There is no deferred Lua buffer to drain.
function obm.storage.flush()
    return true
end

-- Coordinates are in world units. Rotations use degrees about the Y axis.
local Vec = {}
Vec.__index = Vec
function obm.vec3(x, y, z)
    -- Use floats for vector arithmetic even with integer coordinates.
    return setmetatable({ x = finite(x) + 0.0, y = finite(y) + 0.0, z = finite(z) + 0.0 }, Vec)
end
local vec = obm.vec3
function Vec:unpack()
    return self.x, self.y, self.z
end
function Vec.__add(a, b)
    return vec(a.x + b.x, a.y + b.y, a.z + b.z)
end
function Vec.__sub(a, b)
    return vec(a.x - b.x, a.y - b.y, a.z - b.z)
end
function Vec.__unm(a)
    return vec(-a.x, -a.y, -a.z)
end
function Vec.__mul(a, b)
    if type(a) == "number" then
        a, b = b, a
    end
    return vec(a.x * finite(b), a.y * b, a.z * b)
end
function Vec.__div(a, b)
    return a * (1 / finite(b))
end
function Vec.__eq(a, b)
    return a.x == b.x and a.y == b.y and a.z == b.z
end
function Vec:dot(b)
    return self.x * b.x + self.y * b.y + self.z * b.z
end
function Vec:cross(b)
    return vec(self.y * b.z - self.z * b.y, self.z * b.x - self.x * b.z, self.x * b.y - self.y * b.x)
end
function Vec:length()
    return math.sqrt(self:dot(self))
end
function Vec:normalized()
    local n = self:length()
    if n == 0 then return vec(0, 0, 0) end
    return self / n
end
function Vec:distance_squared(b)
    local x, y, z = self.x - b.x, self.y - b.y, self.z - b.z
    return x * x + y * y + z * z
end
function Vec:distance(b)
    return math.sqrt(self:distance_squared(b))
end
function Vec:lerp(b, t)
    return self + (b - self) * t
end
function Vec:rotate_y(degrees)
    local angle = math.rad(finite(degrees))
    local c, s = math.cos(angle), math.sin(angle)
    return vec(self.x * c + self.z * s, self.y, self.z * c - self.x * s)
end
function Vec:to_world(origin, yaw)
    return self:rotate_y(yaw) + origin
end
function Vec:to_local(origin, yaw)
    return (self - origin):rotate_y(-yaw)
end

obm.math = {}
function obm.math.lerp(a, b, t)
    return a + (b - a) * t
end
function obm.math.smoothstep(t)
    t = math.max(0, math.min(1, finite(t)))
    return t * t * (3 - 2 * t)
end
function obm.math.angle_delta(a, b)
    return (b - a + 180) % 360 - 180
end

local function position(p)
    if type(p) == "number" then
        local x, y, z = world.get_pos(p)
        if x then return vec(x, y, z) end
    elseif p then
        return vec(p.x, p.y, p.z)
    end
end
function obm.world.exists(ref)
    return world.object(ref) ~= nil
end
function obm.world.distance(a, b)
    local x, y = position(a), position(b)
    if not x or not y then return nil, "missing position" end
    return x:distance(y)
end

-- Native rows are private, even when multiple environments share a snapshot.
local tags, localCache, sources = {}, {}, {}
local kinds = { actor = "actors", item = "items", door = "doors", camera = "cameras" }
for _, name in pairs(kinds) do
    sources[name] = world[name]
end
local function snapshot(kind, fresh, origin, radius)
    local name = assert(kinds[kind], "unknown query type")
    local store = world[name] == sources[name] and shared or localCache
    local current = api.dev.frame()
    if current ~= store.frame then
        store.rows, store.frame = {}, current
    end
    if fresh or not store.rows[kind] or (store == localCache and store.rows[kind].source ~= world[name]) then
        store.rows[kind] = { data = world[name](), source = store == localCache and world[name] or nil }
    end
    local bucket = store.rows[kind]
    local rows = bucket.data
    if not radius or radius > 4000 or #rows < 48 then return rows end
    -- Preserve engine order even when the sphere overlaps multiple cells.
    local function cell(x)
        return math.floor(x / 500)
    end
    if not bucket.grid then
        local grid = {}
        for i, row in ipairs(rows) do
            local x, z = cell(row.x), cell(row.z)
            grid[x] = grid[x] or {}
            local list = grid[x][z] or {}
            list[#list + 1], grid[x][z] = i, list
        end
        bucket.grid = grid
    end
    local found = {}
    local x0, z0 = cell(origin.x - radius), cell(origin.z - radius)
    for dx = 0, cell(origin.x + radius) - x0 do
        local column = bucket.grid[x0 + dx]
        if column then
            for dz = 0, cell(origin.z + radius) - z0 do
                local list = column[z0 + dz]
                if list then table.move(list, 1, #list, #found + 1, found) end
            end
        end
    end
    table.sort(found)
    for i, index in ipairs(found) do
        found[i] = rows[index]
    end
    return found
end
local function copy(t, visiting)
    local result = {}
    for k, v in pairs(t) do
        if type(v) == "table" then
            visiting = visiting or {}
            assert(v ~= t and not visiting[v], "cyclic table")
            visiting[t] = true
            result[k] = copy(v, visiting)
            visiting[t] = nil
        else
            result[k] = v
        end
    end
    return result
end
function obm.world.query(opts)
    opts = opts or {}
    local kind = opts.type or "actor"
    local radius, limit = opts.radius, opts.limit
    if radius ~= nil then assert(finite(radius) >= 0, "negative radius") end
    if limit ~= nil then assert(math.type(limit) == "integer" and limit >= 0, "invalid limit") end
    assert(opts.sort == nil or opts.sort == "distance" or opts.sort == "ref", "invalid sort")
    local result = opts.out or {}
    for i = #result, 1, -1 do
        result[i] = nil
    end
    local origin = position(opts.origin)
    if opts.origin ~= nil and not origin then return result end
    if not origin and (radius or opts.sort == "distance") then
        origin = position(world.player())
        if not origin then return result end
    end
    local nearest = limit == 1 and opts.sort == "distance"
    local bestD2, bestRef
    if limit == 0 then return result end
    for _, row in ipairs(snapshot(kind, opts.fresh, origin, radius)) do
        local d2 = origin and origin:distance_squared(row)
        if
            (not radius or d2 <= radius * radius)
            and (not opts.name or row.name == opts.name)
            and (not opts.tag or (tags[opts.tag] and tags[opts.tag][row.ref]))
        then
            -- A nearest lookup only needs the best candidate so far.
            local better = not bestD2 or d2 < bestD2 or (d2 == bestD2 and row.ref < bestRef)
            if better or opts.filter then
                local item = copy(row)
                if d2 then item.distance = math.sqrt(d2) end
                if (not opts.filter or opts.filter(item)) and better then
                    if nearest then
                        bestD2, bestRef = d2, row.ref
                        result[1] = item
                    else
                        result[#result + 1] = item
                        if not opts.sort and #result == limit then break end
                    end
                end
            end
        end
    end
    if opts.sort then
        table.sort(result, function(a, b)
            if opts.sort == "distance" and a.distance ~= b.distance then return a.distance < b.distance end
            return a.ref < b.ref
        end)
    end
    if limit then
        for i = #result, limit + 1, -1 do
            result[i] = nil
        end
    end
    return result
end
function obm.world.nearest(opts)
    local q = {}
    for k, v in pairs(opts or {}) do
        q[k] = v
    end
    q.limit, q.sort = 1, "distance"
    return world.query(q)[1]
end
function obm.world.tag(ref, tag, enabled)
    assert(type(tag) == "string" and #tag > 0, "expected a tag")
    if enabled ~= false and not world.exists(ref) then return false, "no such object" end
    if not tags[tag] then tags[tag] = {} end
    local undo, before = activeJournal(), tags[tag][ref]
    if undo then undo[#undo + 1] = function()
        tags[tag][ref] = before
    end end
    tags[tag][ref] = enabled ~= false or nil
    return true
end
function obm.world.find_by_tag(tag)
    local refs = {}
    for ref in pairs(tags[tag] or {}) do
        if world.exists(ref) then refs[#refs + 1] = ref end
    end
    table.sort(refs)
    return refs
end
local function equal(a, b)
    if type(a) ~= "table" or type(b) ~= "table" then return a == b end
    for k, v in pairs(a) do
        if not equal(v, b[k]) then return false end
    end
    for k in pairs(b) do
        if a[k] == nil then return false end
    end
    return true
end
local readProp, setProp = world.get_prop, world.set_prop
local watches = {}
onReset(function()
    for handle in pairs(watches) do
        handle:disconnect()
    end
end)
function obm.world.set_prop(ref, property, value)
    local journal = activeJournal()
    if journal then
        local old, err = readProp(ref, property)
        if not err then journal[#journal + 1] = function()
            setProp(ref, property, old)
        end end
    end
    return setProp(ref, property, value)
end
do
    local move, turn = world.set_pos, world.set_yaw
    local function rememberRotation(ref, journal)
        local matrix = readProp(ref, "Matrix")
        if type(matrix) == "table" then
            journal[#journal + 1] = function()
                setProp(ref, "Matrix", matrix)
            end
        end
    end
    world.set_pos = function(ref, x, y, z, yaw)
        local journal = activeJournal()
        if journal then
            local a, b, c = world.get_pos(ref)
            if yaw ~= nil then rememberRotation(ref, journal) end
            if a then journal[#journal + 1] = function()
                move(ref, a, b, c)
            end end
        end
        return move(ref, x, y, z, yaw)
    end
    if turn then
        world.set_yaw = function(ref, yaw)
            local journal = activeJournal()
            if journal then rememberRotation(ref, journal) end
            return turn(ref, yaw)
        end
    end
    local function stage(ns, method, capture)
        if not ns or not ns[method] then return end
        local native = ns[method]
        ns[method] = function(...)
            local journal = activeJournal()
            if not journal then return native(...) end
            local undo = capture(native, ...)
            local result = table.pack(native(...))
            if undo and result[1] ~= false then journal[#journal + 1] = undo end
            return table.unpack(result, 1, result.n)
        end
    end
    local function actorField(field)
        return function(set, ref)
            local row = world.actor(ref)
            if row and row[field] ~= nil then
                return function()
                    set(ref, row[field])
                end
            end
        end
    end
    local function rememberHealth()
        local before = api.player.get_health()
        local restoreHealth = api.player.set_health
        return function()
            restoreHealth(before)
        end
    end
    stage(api.player, "heal", rememberHealth)
    stage(api.player, "set_health", rememberHealth)
    stage(api.player, "set_disguise", function(set)
        local before = api.player.outfit()
        if before then
            return function()
                set(before.ref)
            end
        end
    end)
    stage(world, "set_actor_outfit", actorField("outfit"))
    stage(world, "set_door", function(set, ref)
        local before = world.door(ref)
        if before then
            return function()
                set(ref, "unlock")
                set(ref, before.open and "open" or "close")
                if before.locked then set(ref, "lock") end
            end
        end
    end)
    local function rememberSetting(key)
        return function(set)
            local before = api.time.local_settings()[key]
            return function()
                set(before)
            end
        end
    end
    stage(api.time, "pause", rememberSetting("paused"))
    stage(api.input, "set_look_scale", rememberSetting("look_scale"))
    stage(api.time, "set_scale_cap", rememberSetting("cap"))
    stage(api.time, "set_scale", function(set)
        local before = api.time.local_settings()
        return function()
            set(before.scale, before.follow_pitch)
        end
    end)
    stage(api.ui, "set_visible", function(set)
        local before = api.ui.is_visible(owner)
        return function()
            set(before)
        end
    end)
    stage(world, "set_trespassing", function(set)
        local row = world.player()
        if row then
            return function()
                set(row.trespassing)
            end
        end
    end)
    stage(world, "set_camera_disabled", function(set, ref)
        for _, camera in ipairs(world.cameras()) do
            if camera.ref == ref then
                return function()
                    set(ref, not camera.online)
                end
            end
        end
    end)
    stage(world, "set_actor_role", actorField("role"))
    stage(world, "set_actor_hp", actorField("health"))
    stage(api.ai, "set_suspicion", function(set, ref)
        local before = api.ai.get_suspicion(ref)
        if before then
            return function()
                set(ref, before)
            end
        end
    end)
    stage(api.save, "set_data", function(set)
        local before = api.save.get_data()
        return function()
            set(before)
        end
    end)
    stage(world, "reparent", function(set, ref)
        local row = world.object(ref)
        if row then
            return function()
                set(ref, row.parent)
            end
        end
    end)
    stage(world, "rigid_motion", function(set, ref, v)
        if v == nil then return end
        local x, y, z = set(ref)
        if x then
            return function()
                set(ref, x, y, z)
            end
        end
    end)
end
function obm.world.watch(ref, property, fn)
    assert(type(fn) == "function", "expected a callback")
    local last, err = world.get_prop(ref, property)
    if err then return nil, err end
    local native = observe and world.get_prop == readProp
    local handle = {}
    local sub, removed
    function handle:disconnect()
        if not watches[self] then return false end
        watches[self] = nil
        if native then observe(ref, property, false) end
        if removed then removed:disconnect() end
        sub:disconnect()
        return true
    end
    local function sample()
        local value, reason = world.get_prop(ref, property)
        if reason then
            handle:disconnect()
            return
        end
        if not equal(value, last) then
            local old = last
            last = type(value) == "table" and copy(value) or value
            fn(value, old, ref)
        end
    end
    if native then
        local key = observe(ref, property, true)
        if not key then return nil, "cannot observe property" end
        key = key:lower()
        sub = api.on("property_changed", function(id, name)
            if id == ref and name:lower() == key then sample() end
        end, { scope = "scene" })
        removed = api.on("entity_removed", function(id)
            if id == ref then handle:disconnect() end
        end, { scope = "scene" })
    else
        sub = api.on("frame", sample, { scope = "scene" })
    end
    watches[handle] = true
    return handle
end

function obm.mission.set_target(ref, slot)
    assert(math.type(slot) == "integer" and slot >= 1 and slot <= 6, "expected a target slot from 1 to 6")
    if not world.actor(ref) then return false, "no such actor" end
    local set = api.api.Silevelcontrol__Settargetnum
    if not set then return false, "interface unavailable" end
    set(ref, slot)
    return true
end
