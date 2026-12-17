local function identifier(id)
    assert(type(id) == "string" and #id > 0, "expected a non-empty id")
    return id
end
local function listen(event, fn)
    return api.on(event, fn, { scope = "scene" })
end
do
    local Machine = {}
    Machine.__index = Machine
    function Machine:transition(name, ...)
        local target = assert(self.states[name], "unknown state")
        assert(not self.busy, "recursive state transition")
        local previous = self.current
        local old = self.states[previous]
        self.busy = true
        local ok, changed = pcall(function(...)
            if target.guard and not target.guard(previous, ...) then return false end
            if old and old.exit then old.exit(name, ...) end
            self.current = name
            if target.enter then target.enter(previous, ...) end
            return true
        end, ...)
        self.busy = false
        if not ok then
            self.current = previous
            error(changed, 2)
        end
        return changed
    end
    function Machine:dispatch(event, ...)
        local handler = self.states[self.current][event]
        if type(handler) == "string" then return self:transition(handler, ...) end
        if handler then return handler(self, ...) end
        return false
    end
    function obm.state_machine(def)
        local machine = setmetatable({ states = assert(def.states) }, Machine)
        assert(machine:transition(def.initial), "initial state refused")
        return machine
    end

    local Timeline = {}
    Timeline.__index = Timeline
    function Timeline:call(fn, ...)
        assert(type(fn) == "function", "expected a callback")
        self[#self + 1] = { fn = fn, args = table.pack(...) }
        return self
    end
    function Timeline:wait(seconds)
        assert(finite(seconds) >= 0, "negative delay")
        self[#self + 1] = { delay = seconds }
        self.duration = self.duration + seconds
        return self
    end
    function Timeline:stop()
        if not self.id or self.scene ~= epoch then return false end
        local id = self.id
        self.id = nil
        self.generation = nil
        if self.thread == coroutine.running() then return true end
        return task.cancel(id)
    end
    function Timeline:pause(value)
        self.paused = value ~= false
        return self
    end
    function Timeline:seek(seconds)
        self.elapsed = math.max(0, math.min(finite(seconds), self.duration))
        local t = 0
        self.cursor = #self + 1
        for i, step in ipairs(self) do
            if step.delay then
                t = t + step.delay
            elseif t >= self.elapsed then
                self.cursor = i
                break
            end
        end
        self.seekSerial = (self.seekSerial or 0) + 1
        self.nextAt = t
        return self
    end
    function Timeline:skip()
        self:stop()
        self.elapsed, self.cursor = self.duration, #self + 1
        return self
    end
    function Timeline:play(from)
        if self.id and self.scene == epoch then self:stop() end
        self.scene = epoch
        local generation = {}
        self.generation = generation
        self.elapsed, self.cursor, self.nextAt, self.paused = 0, 1, 0, false
        if from ~= nil then self:seek(from) end
        self.id = true
        local id = task.run(function()
            self.thread = coroutine.running()
            local yieldFrame = false
            while self.generation == generation and self.id do
                if self.paused or yieldFrame or self.nextAt > self.elapsed then
                    local dt = task.wait_event("frame")
                    if self.generation ~= generation then return end
                    yieldFrame = false
                    if not self.paused then self.elapsed = math.min(self.duration, self.elapsed + dt) end
                else
                    local step = self[self.cursor]
                    if not step then break end
                    self.cursor = self.cursor + 1
                    if step.delay then
                        self.nextAt = self.nextAt + step.delay
                        yieldFrame = step.delay == 0
                    else
                        local serial = self.seekSerial
                        step.fn(table.unpack(step.args, 1, step.args.n))
                        -- Seeking to the current cue cannot run it twice on one tick.
                        if serial ~= self.seekSerial then yieldFrame = true end
                    end
                end
            end
            if self.generation == generation then self.id = nil end
        end)
        if self.id and self.generation == generation then self.id = id end
        return self
    end
    function obm.timeline()
        return setmetatable({ duration = 0, elapsed = 0, paused = false }, Timeline)
    end
end

-- Hide only the outgoing scenario's registrations during replacement.
-- Other directors and unrelated scripts still see duplicate-ID checks.
local function suspend(registry, items)
    local saved = {}
    for id, item in pairs(items) do
        if registry[id] == item then
            saved[id], registry[id] = item, nil
        end
    end
    return function()
        for id, item in pairs(saved) do
            if not item.removed then registry[id] = item end
        end
    end
end
local suspendZones, suspendGoals
do
    obm.trigger = {}
    local zones, byId, listener = {}, {}, nil
    suspendZones = function(items)
        return suspend(byId, items)
    end
    local Zone = {}
    Zone.__index = Zone
    function Zone:remove()
        if self.removed then return false end
        self.removed = true
        if byId[self.id] == self then byId[self.id] = nil end
        return true
    end
    function Zone:contains(point)
        local p, c = position(point), position(self.center)
        if not p or not c then return false end
        if self.radius then return c:distance_squared(p) <= self.radius * self.radius end
        local h = self.half
        return math.abs(c.x - p.x) <= h.x and math.abs(c.y - p.y) <= h.y and math.abs(c.z - p.z) <= h.z
    end
    local function step(zone)
        local def, seen = zone.def, {}
        local actors = def.actors
        if type(actors) == "function" then actors = actors() end
        if actors == "all" then actors = world.query() end
        for _, value in ipairs(actors or { world.player() }) do
            local ref = type(value) == "table" and value.ref or value
            if not zone.removed and zone:contains(ref) and (not def.filter or def.filter(ref)) then
                seen[ref] = true
                if not zone.inside[ref] then
                    zone.inside[ref] = true
                    if def.once then zone:remove() end
                    if def.on_enter then def.on_enter(ref, zone) end
                end
            end
        end
        for ref in pairs(zone.inside) do
            if not seen[ref] and not zone.removed then
                zone.inside[ref] = nil
                if def.on_exit then def.on_exit(ref, zone) end
            end
        end
    end
    local function tick()
        for i = 1, #zones do
            local zone = zones[i]
            if not zone.removed then
                local ok, err = pcall(step, zone)
                if not ok then
                    zone:remove()
                    logError(zone.id .. " " .. tostring(err))
                end
            end
        end
        for i = #zones, 1, -1 do
            if zones[i].removed then table.remove(zones, i) end
        end
        if #zones == 0 then
            listener:disconnect()
            listener = nil
        end
    end
    local function add(def, radius, half)
        local id = identifier(def.id)
        assert(not byId[id], "duplicate trigger")
        local z = setmetatable(
            { id = id, def = def, center = assert(def.position), radius = radius, half = half, inside = {} },
            Zone
        )
        listener = listener or listen("frame", tick)
        zones[#zones + 1], byId[id] = z, z
        return z
    end
    function obm.trigger.sphere(def)
        assert(finite(def.radius) >= 0, "negative radius")
        return add(def, def.radius)
    end
    function obm.trigger.box(def)
        local h = position(def.half_extents)
        assert(h and math.min(h.x, h.y, h.z) >= 0, "invalid half extents")
        return add(def, nil, h)
    end
    function obm.trigger.get(id)
        return byId[id]
    end
    onReset(function()
        zones, byId, listener = {}, {}, nil
    end)
end

do
    obm.objectives = {}
    local registry = {}
    suspendGoals = function(items)
        return suspend(registry, items)
    end
    local Goal = {}
    Goal.__index = Goal
    function Goal:available()
        if registry[self.id] ~= self then return false end
        for _, id in ipairs(self.depends) do
            if not registry[id] or not registry[id].complete then return false end
        end
        return true
    end
    function Goal:remove()
        if self.removed then return false end
        self.removed = true
        if registry[self.id] == self then registry[self.id] = nil end
        return true
    end
    function Goal:advance(amount)
        if not self:available() or self.complete then return false end
        amount = amount or 1
        assert(finite(amount) > 0, "expected positive progress")
        self.progress = math.min(self.required, self.progress + amount)
        self.complete = self.progress >= self.required
        if self.index then
            api.mission.set_objective_text(
                self.index,
                self.title .. " (" .. self.progress .. "/" .. self.required .. ")"
            )
            if self.complete then api.mission.complete_objective(self.index, true) end
        end
        if self.on_change then self.on_change(self) end
        if self.complete and self.on_complete then self.on_complete(self) end
        return true
    end
    function obm.objectives.create(def)
        local id = identifier(def.id)
        assert(not registry[id], "duplicate objective")
        local required = finite(def.required or 1)
        assert(required > 0, "expected positive required progress")
        local depends = copy(def.depends or {})
        for _, dep in ipairs(depends) do
            assert(registry[dep], "define prerequisite first")
        end
        local goal = setmetatable({
            id = id,
            title = def.title or id,
            progress = 0,
            required = required,
            optional = not not def.optional,
            depends = depends,
            complete = false,
            on_change = def.on_change,
            on_complete = def.on_complete,
        }, Goal)
        if def.briefing then
            goal.index = api.mission.add_objective(goal.title, false)
            if not goal.index then return nil, "no briefing slot" end
        end
        registry[id] = goal
        return goal
    end
    function obm.objectives.get(id)
        return registry[id]
    end
    function obm.objectives.complete()
        for _, goal in pairs(registry) do
            if not goal.optional and not goal.complete then return false end
        end
        return true
    end
    onReset(function()
        registry = {}
    end)
end
