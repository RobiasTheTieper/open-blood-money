do
    local pending = {}
    local function notify(fn, ...)
        local ok, err = pcall(fn, ...)
        if not ok then logError(tostring(err)) end
    end
    function obm.task.operation(fn, ...)
        assert(type(fn) == "function", "expected a callback")
        local op = { status = "pending" }
        local listeners, thread = {}
        local function finish(status, ...)
            if not pending[op] then return false end
            pending[op] = nil
            op.status, op.results = status, table.pack(...)
            local callbacks = listeners
            listeners = nil
            for _, cb in ipairs(callbacks) do
                notify(cb, status, ...)
            end
            return true
        end
        function op:cancel(reason)
            if not pending[self] then return false end
            if self.id and thread ~= coroutine.running() then task.cancel(self.id) end
            return finish("cancelled", reason or "cancelled")
        end
        op.disconnect = op.cancel
        function op:on_complete(cb)
            assert(type(cb) == "function", "expected a callback")
            if listeners then
                listeners[#listeners + 1] = cb
            else
                notify(cb, self.status, table.unpack(self.results, 1, self.results.n))
            end
            return self
        end
        function op:await()
            assert(thread ~= coroutine.running(), "operation cannot await itself")
            while pending[self] do
                task.wait_frames(1)
            end
            return self.status, table.unpack(self.results, 1, self.results.n)
        end
        pending[op] = true
        local ok, id = pcall(task.run, function(...)
            thread = coroutine.running()
            local out = table.pack(pcall(fn, ...))
            thread = nil
            if out[1] then
                finish("completed", table.unpack(out, 2, out.n))
            else
                finish("failed", tostring(out[2]))
            end
        end, ...)
        if ok and id then
            op.id = id
        elseif pending[op] then
            finish("failed", tostring(id or "task rejected"))
        end
        return op
    end
    onReset(function()
        local jobs = {}
        for job in pairs(pending) do
            jobs[#jobs + 1] = job
        end
        for _, job in ipairs(jobs) do
            job:cancel("scene ended")
        end
    end)
end

function obm.ai.action(def)
    assert(type(def) == "table" and type(def.tick) == "function", "expected action tick")
    for _, key in ipairs({ "start", "finish", "cancel", "when" }) do
        assert(def[key] == nil or type(def[key]) == "function", "expected action " .. key .. " callback")
    end
    return { action = def }
end

-- All members see the same group clock, role map and shared data.
function obm.ai.group(members, entries, clock)
    assert(type(members) == "table" and #members > 0 and type(entries) == "table", "expected members and schedule")
    local group = api.scope("group")
    group.data, group.members = {}, copy(members)
    local ok, err = pcall(function()
        local assigned = {}
        for _, member in ipairs(group.members) do
            local ref = member.ref
            assert(math.type(ref) == "integer" and not assigned[ref], "expected distinct actors")
            assigned[ref] = true
            local schedule = {}
            for _, step in ipairs(entries) do
                assert(type(step.run) == "function", "expected group callback")
                schedule[#schedule + 1] = {
                    at = step.at,
                    run = function()
                        step.run(ref, member.role, group)
                    end,
                    leave = step.leave and function()
                        step.leave(ref, member.role, group)
                    end,
                }
            end
            group:add(api.ai.schedule(ref, schedule, clock))
        end
    end)
    if not ok then
        group:disconnect()
        error(err, 2)
    end
    return group
end

function obm.mission.generate(seed, def)
    local rng = api.random(seed)
    local goals, points = copy(def.goals), copy(def.points)
    local count = def.count or math.min(#goals, #points)
    assert(
        math.type(count) == "integer" and count > 0 and count <= #goals and count <= #points,
        "invalid mission size"
    )
    local ids = {}
    for _, g in ipairs(goals) do
        assert(not ids[identifier(g.id)] and not g.depends, "expected independent goals with distinct ids")
        ids[g.id] = true
    end
    rng:shuffle(goals)
    rng:shuffle(points)
    local result = { goals = {}, zones = {} }
    for i = 1, count do
        local g = goals[i]
        result.goals[i] = g
        local radius = finite(def.radius or 2)
        assert(radius > 0 and position(points[i]), "invalid destination")
        result.zones[i] = {
            id = "visit." .. g.id,
            position = points[i],
            radius = radius,
            once = true,
            on_enter = function()
                local goal = api.objectives.get(g.id)
                if goal then goal:advance(g.required or 1) end
            end,
        }
    end
    return result
end

-- Persist the destination before loading. A fresh environment can restore
-- its state even when the previous Lua VM no longer exists.
api.scene = api.scene or {}
function obm.scene.journey(key)
    identifier(key)
    local saved = storage.read(key)
    local journey = { data = saved and saved.data or {}, path = saved and saved.path }
    function journey:save()
        return storage.write(key, { path = self.path, data = self.data })
    end
    function journey:visit(path)
        assert(#identifier(path) < 260 and not path:find("%z"), "invalid scene path")
        local previous = self.path
        self.path = path
        local ok, err = self:save()
        if not ok then
            self.path = previous
            return false, err
        end
        api.scene.load(path)
        return true
    end
    function journey:resume()
        if not self.path then return false, "no saved destination" end
        return self:visit(self.path)
    end
    return journey
end
