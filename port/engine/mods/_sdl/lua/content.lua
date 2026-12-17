obm.actions = api.actions or {}
obm.cutscene = api.cutscene or {}
-- Declarative scene content. A failed constructor tears down its partial tree.
do
    local components = {}
    function obm.entity.component(ref, name, def)
        identifier(name)
        assert(type(def) == "table", "expected component definition")
        local entity, err = api.entity.get(ref)
        if not entity then return nil, err end
        ref = entity.ref
        local row = components[ref] or {}
        if row[name] then return nil, "duplicate component" end
        local valid, data = pcall(copy, def.data or {})
        if not valid then return nil, tostring(data) end
        local part = api.scope("component." .. name)
        part.entity, part.data = entity, data
        components[ref], row[name] = row, part
        part:add(function()
            row[name] = nil
            if not next(row) then components[ref] = nil end
            if def.remove then def.remove(part) end
        end)
        local ok, reason = pcall(function()
            part:add(entity:on_removed(function()
                part:disconnect()
            end))
            if def.init then part:run(def.init, part) end
            assert(not part.closed, "component disconnected during init")
            for event, fn in pairs(def.events or {}) do
                part:add(listen(event, function(...)
                    fn(part, ...)
                end))
            end
        end)
        if not ok then
            part:disconnect()
            return nil, tostring(reason)
        end
        return part
    end
    function obm.entity.components(ref)
        assert(math.type(ref) == "integer", "expected entity reference")
        local result = {}
        for name, part in pairs(components[ref] or {}) do
            result[name] = part
        end
        return result
    end
    function obm.physics.body(ref)
        assert(math.type(ref) == "integer", "expected a prop reference")
        return api.entity.component(ref, "rigid_body", {
            init = function(part)
                part.event =
                    assert(world.rigid_component(ref), "expected a dynamic prop with geometry and no rigid body")
            end,
            remove = function(part)
                if part.event and part.entity:valid() then world.rigid_component(ref, part.event) end
            end,
        })
    end
    function obm.entity.prefab(def, origin, parent)
        if type(def) == "string" then def = assert(api.files.json(def)) end
        assert(type(def) == "table", "expected prefab")
        local base = position(origin) or vec(0, 0, 0)
        local tree = api.scope("prefab")
        tree.nodes = {}
        local function spawn(row, at, under)
            local id = identifier(row.id or row.name)
            assert(not tree.nodes[id], "duplicate prefab id")
            local p = at + (position(row.offset) or vec(0, 0, 0))
            local source = row.clone
            if type(source) == "string" then source = assert(world.ref(source), "missing clone source") end
            local node = assert(
                api.entity.create(
                    row.name or id,
                    { position = p, parent = under, clone = source, recursive = row.recursive, yaw = row.yaw }
                )
            )
            tree.nodes[id] = tree:add(node)
            if row.rigid_body then tree:add(assert(api.physics.body(node.ref))) end
            for key, value in pairs(row.properties or {}) do
                assert(world.set_prop(node.ref, key, value))
            end
            for name, part in pairs(row.components or {}) do
                tree:add(assert(api.entity.component(node.ref, name, part)))
            end
            for _, child in ipairs(row.children or {}) do
                spawn(child, p, node.ref)
            end
            return node
        end
        local ok, result = pcall(spawn, def, base, parent)
        if not ok then
            tree:disconnect()
            return nil, tostring(result)
        end
        tree.root = result
        return tree
    end
end

do
    local current = {}
    function obm.actions.context(id, opts, fn)
        identifier(id)
        assert(type(opts) == "table" and type(fn) == "function", "expected options and action")
        local scope = api.scope("action." .. id)
        local function refresh()
            if current[id] ~= scope then return false end
            local enabled = not opts.when or not not opts.when()
            return api.actions.set_enabled(id, enabled)
        end
        local ok, reason = pcall(function()
            if opts.event then scope:add(listen(opts.event, refresh)) end
            local enabled = not opts.when or not not opts.when()
            assert(
                api.actions.register(id, opts, function()
                    if current[id] == scope and (not opts.when or opts.when()) then fn(id, scope) end
                end),
                "action unavailable"
            )
            local previous = current[id]
            current[id] = scope
            if previous then previous:disconnect() end
            scope:add(function()
                if current[id] == scope then
                    current[id] = nil
                    api.actions.unregister(id)
                end
            end)
            api.actions.set_enabled(id, enabled)
        end)
        if not ok then
            scope:disconnect()
            return nil, tostring(reason)
        end
        scope.refresh = refresh
        return scope
    end
end

do
    -- Stable string keys keep the social graph independent of scene references.
    function obm.ai.relations(initial)
        assert(initial == nil or type(initial) == "table", "expected relationship data")
        local data = copy(initial or {})
        local members, scores = data.members or {}, data.scores or {}
        local graph = {}
        function graph:join(person, faction)
            members[identifier(person)] = identifier(faction)
        end
        function graph:score(a, b)
            identifier(a)
            identifier(b)
            local function get(x, y)
                return (scores[x] or {})[y]
            end
            return get(a, b) or get(a, members[b]) or get(members[a], b) or get(members[a], members[b]) or 0
        end
        function graph:change(a, b, delta, mutual)
            local value = math.max(-100, math.min(100, self:score(a, b) + finite(delta)))
            scores[a] = scores[a] or {}
            scores[a][b] = value
            if mutual and a ~= b then self:change(b, a, delta) end
            return value
        end
        function graph:snapshot()
            return copy({ members = members, scores = scores })
        end
        return graph
    end
    function obm.mission.campaign(key, def)
        identifier(key)
        assert(type(def) == "table" and def.stages[def.start], "unknown first stage")
        local doc = api.storage.open(
            key,
            { scope = def.scope or "profile", default = { stage = def.start, completed = {}, data = {} } }
        )
        local campaign = {}
        function campaign:read()
            return doc:read()
        end
        function campaign:advance(event, update)
            local before, err = doc:read()
            if not before then return false, err end
            local stage = def.stages[before.stage]
            local nextId = stage and stage[event]
            if not nextId or (nextId ~= true and not def.stages[nextId]) then
                return false, "unknown transition"
            end
            return doc:update(function(row)
                if row.stage ~= before.stage or row.finished then return nil end
                if update then update(row.data) end
                row.completed[row.stage] = true
                if nextId == true then
                    row.finished = true
                else
                    row.stage = nextId
                end
                return row
            end)
        end
        return campaign
    end

    -- Each encounter belongs to the director, even if a transition was
    -- dispatched from inside the previous encounter's scope.
    local newEncounter = api.scope
    function obm.mission.director(def)
        assert(type(def) == "table" and def.encounters[def.start], "unknown starting encounter")
        local initial = copy(def.data or {})
        local director = api.scope("director")
        director.data = initial
        local closed, busy = false, false
        director:add(function()
            closed = true
            if director.active then director.active:disconnect() end
        end)
        function director:enter(id)
            local row = def.encounters[id]
            if closed or busy or not row then return false, "unavailable encounter" end
            local valid, draft = pcall(copy, self.data)
            if not valid then return false, tostring(draft) end
            busy = true
            local previous, original = self.active, self.data
            local scenario = previous and previous.scenario
            local encounter = newEncounter("encounter." .. id)
            local restoreGoals, restoreZones
            self.data = draft
            local ok, reason = scoped(encounter, true, function()
                if row.when then assert(row.when(draft), "guard refused") end
                assert(not closed, "director closed")
                if scenario then
                    restoreGoals = suspendGoals(scenario.goals)
                    restoreZones = suspendZones(scenario.zones)
                end
                if row.scenario then
                    encounter.scenario = encounter:add(assert(api.mission.scenario(row.scenario)))
                end
                for _, obj in ipairs(row.objects or {}) do
                    encounter:add(assert(api.entity.prefab(obj, obj.position)))
                end
                if row.enter then row.enter(draft, encounter, self) end
                assert(not closed and not encounter.closed, "encounter cancelled")
                if row.leave then
                    encounter:add(function()
                        row.leave(draft)
                    end)
                end
            end)
            if ok then
                self.id, self.active = id, encounter
                if previous then previous:disconnect() end
            else
                self.data = original
                encounter:disconnect()
                if not closed and restoreGoals then
                    restoreGoals()
                    restoreZones()
                end
                reason = tostring(reason)
            end
            busy = false
            return ok, reason
        end
        function director:dispatch(event)
            local row = def.encounters[self.id]
            return self:enter((row.transitions or {})[event])
        end
        local ok, err = director:enter(def.start)
        if not ok then
            director:disconnect()
            return nil, err
        end
        return director
    end
end

do
    -- Cues share one clock. Equal timestamps preserve author order.
    function obm.cutscene.sequence(cues, opts)
        assert(type(cues) == "table" and #cues > 0, "expected cues")
        opts = opts or {}
        local last = 0
        for _, cue in ipairs(cues) do
            assert(finite(cue.at) >= last, "expected sorted nonnegative cue times")
            last = cue.at
        end
        local duration = finite(opts.duration or last)
        assert(duration >= last, "duration before last cue")
        local scope = api.scope("cutscene")
        local elapsed, i, closed = 0, 1, false
        local tracks = api.scope("tracks")
        scope.elapsed, scope.duration = 0, duration
        function scope:pause(value)
            self.paused = value ~= false
            return self
        end
        function scope:seek(t)
            assert(not closed, "closed cutscene")
            elapsed = math.max(0, math.min(duration, finite(t)))
            self.elapsed = elapsed
            tracks:disconnect()
            tracks = api.scope("tracks")
            i = 1
            while cues[i] and cues[i].at < elapsed do
                i = i + 1
            end
            return self
        end
        function scope:skip()
            if closed then return false end
            scope:disconnect()
            if opts.on_complete then opts.on_complete() end
            return true
        end
        scope:add(function()
            closed = true
            tracks:disconnect()
        end)
        local function update(dt)
            if closed or scope.paused then return end
            elapsed = math.min(duration, elapsed + dt)
            scope.elapsed = elapsed
            while not closed and not scope.paused and cues[i] and cues[i].at <= elapsed do
                local cue = cues[i]
                i = i + 1
                if cue.camera then tracks:add(api.camera.path(cue.camera.points, cue.camera)) end
                if cue.audio then tracks:add(assert(api.audio.start(cue.audio.path, cue.audio))) end
                if cue.clip then tracks:add(assert(api.animation.play(cue.clip.ref, cue.clip.name, cue.clip))) end
                if cue.line then
                    api.dialogue.say(cue.line.speaker, cue.line.text, cue.line.wav, cue.line.seconds)
                end
                if cue.run then
                    local prior = tracks
                    cue.run(scope, elapsed - cue.at)
                    if tracks ~= prior then return end
                end
            end
            if elapsed >= duration and not closed and not scope.paused then
                scope:disconnect()
                if opts.on_complete then opts.on_complete() end
            end
        end
        local function tick(dt)
            local ok, err = pcall(update, dt)
            if not ok then
                scope:disconnect()
                error(err, 0)
            end
        end
        scope:add(listen("frame", tick))
        tick(0)
        return scope
    end
end
