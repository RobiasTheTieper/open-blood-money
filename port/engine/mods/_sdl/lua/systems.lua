-- Common result convention for code that composes commands, lookups and
-- callbacks. Preserve multiple results (including nil holes) on success.
local function matches(value, kind, path, depth)
    if depth > 40 then return false, path .. " exceeds maximum nesting" end
    if kind == "any" then return true end
    local schema = shared.schemas[kind]
    local reason = "expected " .. kind .. " for " .. path
    if not schema then
        local arity = tonumber(kind:match("^callback(%d+)$"))
        if arity then
            return type(value) == "function" and (not callbackArity or callbackArity(value) <= arity),
                "expected callback accepting up to " .. arity .. " parameters for " .. path
        end
        if kind == "number" then
            return type(value) == "number" and value > -math.huge and value < math.huge, reason
        end
        return type(value) == kind or kind == "integer" and math.type(value) == "integer", reason
    end
    if schema.literal then return schema.literal == value, reason end
    if schema.union then
        for _, variant in ipairs(schema.union) do
            if matches(value, variant, path, depth + 1) then return true end
        end
        return false, reason
    end
    if type(value) ~= "table" then return false, reason end
    if schema.fields then
        for field, child in pairs(schema.fields) do
            local key, optional = field:match("^(.-)(%??)$")
            if optional == "" or value[key] ~= nil then
                local ok, err = matches(value[key], child, path .. "." .. key, depth + 1)
                if not ok then return false, err end
            end
        end
    elseif schema.array or schema.map then
        local n = 0
        for key, item in pairs(value) do
            local label = path .. "[" .. tostring(key) .. "]"
            if schema.array then
                if math.type(key) ~= "integer" or key < 1 or key > #value then
                    return false, "invalid index " .. label
                end
            else
                local ok, err = matches(key, schema.map[1], label, depth + 1)
                if not ok then return false, err end
            end
            local ok, err = matches(item, schema.array or schema.map[2] or "any", label, depth + 1)
            if not ok then return false, err end
            n = n + 1
        end
        if schema.array and n ~= #value then return false, "sparse array " .. path end
    end
    return true
end
local function resolve(name, ...)
    assert(type(name) == "string", "expected API path")
    name = name:gsub("^obm%.", "")
    local spec = assert(shared.contract[name], "unknown API function")
    if spec:find(";", 1, true) then
        local count = select("#", ...)
        for variant in spec:gmatch("[^;]+") do
            local _, n = variant:gsub(":", "")
            if n == count then
                spec = variant
                break
            end
        end
        spec = spec:match("^[^;]+")
    end
    local fn = api
    for part in name:gmatch("[^.]+") do
        fn = fn[part]
    end
    local i = 0
    for rule in spec:gmatch("%S+") do
        if rule == "*" then return fn end
        i = i + 1
        local key, optional, kind = rule:match("^([%w_]+)(%??):(.+)$")
        local value = select(i, ...)
        if i == 2 and (name == "on" or name == "once") then
            local arity = shared.arities[(...)]
            if arity then kind = "callback" .. arity end
        end
        if value ~= nil or optional ~= "?" then
            assert(i <= select("#", ...), "missing " .. key)
            local ok, err = matches(value, kind, key, 0)
            assert(ok, err)
        end
    end
    assert(select("#", ...) <= i, "too many arguments")
    return fn
end
function obm.validate(name, ...)
    local ok, fn = pcall(resolve, name, ...)
    if not ok then return false, tostring(fn) end
    return true
end
local function checked(name, ...)
    local fn = resolve(name, ...)
    return fn(...)
end
function obm.call(name, ...)
    local result = table.pack(pcall(checked, name, ...))
    if not result[1] then return false, tostring(result[2]) end
    if not result[2] and type(result[3]) == "string" then return false, result[3] end
    return table.unpack(result, 1, result.n)
end
function obm.try(fn, ...)
    local result = table.pack(pcall(fn, ...))
    if not result[1] then return false, tostring(result[2]) end
    if result.n > 1 and (result[2] == false or result[2] == nil) then
        return false, result[3] or "operation failed"
    end
    return true, table.unpack(result, 2, result.n)
end

do
    local scopes = {}
    local nextId = 0
    shared.scopeInfo = shared.scopeInfo or {}
    local function release(handle)
        if not handle.active then return false end
        handle.active = false
        if handle.scope.owned[handle.value] == handle then handle.scope.owned[handle.value] = nil end
        local list = handle.parent
        if handle.newer then
            handle.newer.older = handle.older
        else
            list.last = handle.older
        end
        if handle.older then handle.older.newer = handle.newer end
        handle.scope.info.resources = handle.scope.info.resources - 1
        handle.scope, handle.parent, handle.older, handle.newer = nil, nil, nil, nil
        while handle.last do
            release(handle.last)
        end
        local ok, err = pcall(handle.dispose, handle.value)
        handle.value, handle.dispose = nil, nil
        if not ok then logError(tostring(err)) end
        return ok
    end
    local Scope = {}
    Scope.__index = Scope
    function Scope:own(value, dispose, parent)
        assert(scopes[self], "closed scope")
        local inferred = not dispose and not parent and type(value) ~= "function"
        if inferred and self.owned[value] then return self.owned[value] end
        if not dispose then
            if type(value) == "function" then
                dispose = function(f)
                    f()
                end
            elseif type(value) == "number" then
                dispose = task.cancel
            else
                dispose = value.disconnect or value.stop or value.destroy or value.remove or value.cancel
            end
        end
        assert(type(dispose) == "function", "expected a disposer")
        if parent then assert(parent.scope == self and parent.active, "invalid dependency") end
        local list = parent or self
        local handle = {
            value = value,
            dispose = dispose,
            scope = self,
            active = true,
            parent = list,
            older = list.last,
            disconnect = release,
        }
        if list.last then list.last.newer = handle end
        list.last = handle
        if inferred then self.owned[value] = handle end
        self.info.resources = self.info.resources + 1
        return handle
    end
    function Scope:add(value, dispose)
        self:own(value, dispose)
        return value
    end
    function Scope:run(fn, ...)
        assert(scopes[self] and type(fn) == "function", "expected open scope and callback")
        local result = table.pack(scoped(self, false, fn, ...))
        if not result[1] then error(result[2], 2) end
        return table.unpack(result, 2, result.n)
    end
    function Scope:disconnect()
        if not scopes[self] then return false end
        scopes[self] = nil
        self.closed = true
        shared.scopeInfo[self.info] = nil
        while self.last do
            release(self.last)
        end
        return true
    end
    function obm.debug.dependencies(filter)
        assert(filter == nil or type(filter) == "string", "expected owner")
        local rows = {}
        local function walk(info, list, parent)
            local handle = list.last
            while handle do
                local id = #rows + 1
                local child = type(handle.value) == "table" and handle.value.info
                rows[id] = {
                    owner = info.owner,
                    label = info.label,
                    scope = info.id,
                    source = info.source,
                    kind = handle.kind or type(handle.value),
                    parent = parent,
                    child = child and shared.scopeInfo[child] and child.id or nil,
                }
                walk(info, handle, id)
                handle = handle.older
            end
        end
        for info, scope in pairs(shared.scopeInfo) do
            if filter == "*" or info.owner == (filter or owner) then walk(info, scope) end
        end
        return rows
    end
    function obm.debug.scopes(filter)
        assert(filter == nil or type(filter) == "string", "expected owner")
        local rows = {}
        for info in pairs(shared.scopeInfo) do
            if filter == "*" or info.owner == (filter or owner) then rows[#rows + 1] = copy(info) end
        end
        table.sort(rows, function(a, b)
            if a.owner == b.owner then return a.id < b.id end
            return a.owner < b.owner
        end)
        return rows
    end
    -- Retained counts are a diagnostic, not proof of a leak. Keep only data
    -- here so a snapshot never extends a resource's lifetime.
    function obm.debug.retained(baseline)
        assert(baseline == nil or type(baseline) == "table", "expected baseline")
        local counts = {}
        local function collect(kind, row, amount)
            local source = row.source or "script"
            local key = table.concat({ row.owner, source, kind }, "\0")
            local item = counts[key] or { owner = row.owner, source = source, kind = kind, count = 0 }
            item.count = item.count + amount
            counts[key] = item
        end
        for _, info in ipairs(api.debug.scopes("*")) do
            collect("scope", info, 1 + info.resources)
        end
        for _, layer in ipairs(api.resources.list()) do
            collect("layer", layer, 1)
        end
        for _, cb in ipairs(api.debug.listeners("*")) do
            collect("listener", cb, 1)
        end
        local diff = {}
        for key, row in pairs(counts) do
            local added = row.count - (baseline and baseline[key] and baseline[key].count or 0)
            if added > 0 then
                local delta = copy(row)
                delta.added = added
                diff[#diff + 1] = delta
            end
        end
        table.sort(diff, function(a, b)
            if a.added ~= b.added then return a.added > b.added end
            return a.owner .. a.source .. a.kind < b.owner .. b.source .. b.kind
        end)
        return counts, diff
    end
    function obm.scope(label)
        assert(label == nil or type(label) == "string", "expected label")
        nextId = nextId + 1
        local info = {
            id = nextId,
            resources = 0,
            owner = owner,
            source = origin and origin() or "script",
            label = label or "scope",
        }

        local result = setmetatable({ info = info, layerId = {}, closed = false }, Scope)
        result.owned = {}
        shared.scopeInfo[info] = result
        scopes[result] = true
        return result
    end
    onReset(function()
        local pending = {}
        for scope in pairs(scopes) do
            pending[#pending + 1] = scope
        end
        table.sort(pending, function(a, b)
            return a.info.id > b.info.id
        end)
        for _, scope in ipairs(pending) do
            scope:disconnect()
        end
    end)
end

do
    obm.inventory = {}
    function obm.inventory.find(template)
        for _, item in ipairs(api.player.inventory() or {}) do
            if item.template == template or item.ref == template then return item end
        end
    end
    function obm.inventory.loadout(items)
        local result, added, selected = {}, {}, nil
        local function rollback(reason)
            for i = #added, 1, -1 do
                api.player.remove_item(added[i])
            end
            return nil, reason
        end
        for _, entry in ipairs(items) do
            if type(entry) ~= "string" and (type(entry) ~= "table" or type(entry.template) ~= "string") then
                return nil, "expected item template"
            end
        end
        for i, entry in ipairs(items) do
            if type(entry) == "string" then entry = { template = entry } end
            local existing = api.inventory.find(entry.template)
            local ref = existing and existing.ref
            if not ref then
                local ok, item, err = pcall(api.player.grant_item, entry.template, entry.remaining)
                if not ok or not item then return rollback(err or item or "grant failed") end
                ref = item
                added[#added + 1] = ref
            end
            if entry.equip then selected = ref end
            result[i] = ref
        end
        if selected then
            local called, ok, err = pcall(api.player.equip, selected)
            if not called then return rollback(tostring(ok)) end
            if not ok then return rollback(err or "equip failed") end
        end
        return result
    end
end

do
    -- Conversations and quests share a directed graph. A choice can end a
    -- branch, loop back or select a destination based on the current state.
    local Graph = {}
    Graph.__index = Graph
    function Graph:choices()
        local result = {}
        if self.node then
            for _, edge in ipairs(self.node.choices or {}) do
                if not edge.when or edge.when(self.data, self) then result[#result + 1] = edge end
            end
        end
        return result
    end
    local function take(self, edge)
        if not edge then return false, "unavailable choice" end
        local nextId = edge.to
        if type(nextId) == "function" then nextId = nextId(self.data, self) end
        if nextId and not self.def.nodes[nextId] then return false, "unknown destination" end
        if edge.action then edge.action(self.data, self) end
        if self.node.exit then self.node.exit(self.data, self) end
        self.id, self.node = nextId, self.def.nodes[nextId]
        if self.node and self.node.enter then self.node.enter(self.data, self) end
        if not self.node and self.def.complete then self.def.complete(self.data, self) end
        return true
    end
    function Graph:choose(index)
        return take(self, self:choices()[index or 1])
    end
    local function newGraph(def, data, saved)
        local node = assert(def.nodes[def.start], "unknown start")
        for _, row in pairs(def.nodes) do
            for _, edge in ipairs(row.choices or {}) do
                assert(not edge.to or type(edge.to) == "function" or def.nodes[edge.to], "unknown destination")
            end
        end
        local graph = setmetatable({ def = def, data = data or {}, id = def.start, node = node }, Graph)
        if saved then
            graph.data, graph.id = saved.data, saved.id
            graph.node = saved.id and assert(def.nodes[saved.id], "unknown saved node")
        elseif node.enter then
            node.enter(graph.data, graph)
        end
        return graph
    end
    function obm.dialogue.tree(def, data)
        return newGraph(def, data)
    end
    function obm.dialogue.conversation(key, def, data)
        local saved = storage.read(identifier(key))
        local graph = newGraph(def, data, saved)
        local function save()
            return storage.write(key, { data = graph.data, id = graph.id })
        end
        if not saved then assert(save()) end
        function graph:choose(index)
            local before, id, node = self.data, self.id, self.node
            self.data = copy(before)
            local ok, accepted, err = pcall(function()
                local valid, reason = Graph.choose(self, index)
                if not valid then return false, reason end
                return save()
            end)
            if ok and accepted then return true end
            self.data, self.id, self.node = before, id, node
            return false, tostring(ok and err or accepted)
        end
        return graph
    end
    function obm.quest(def, data)
        local graph = api.dialogue.tree(def, data)
        function graph:advance(event)
            for _, edge in ipairs(self:choices()) do
                if edge.event == event then return take(self, edge) end
            end
            return false, "unmatched event"
        end
        return graph
    end
    function obm.mission.scenario(def)
        local scope = api.scope()
        local scenario = { goals = {}, zones = {}, chains = {}, scope = scope }
        local ok, err = pcall(function()
            for _, goal in ipairs(def.goals or {}) do
                local created = assert(api.objectives.create(goal))
                scenario.goals[goal.id] = scope:add(created)
            end
            for id, chain in pairs(def.quests or {}) do
                scenario.chains[id] = api.quest(chain, scenario)
            end
            for _, zone in ipairs(def.zones or {}) do
                local create = zone.radius and api.trigger.sphere or api.trigger.box
                scenario.zones[zone.id] = scope:add(create(zone))
            end
            for event, fn in pairs(def.events or {}) do
                scope:add(listen(event, function(...)
                    fn(scenario, ...)
                end))
            end
            if def.mission then scenario.mission = api.mission.define(def.mission) end
        end)
        if not ok then
            scope:disconnect()
            return nil, tostring(err)
        end
        function scenario:disconnect()
            return scope:disconnect()
        end
        return scenario
    end
end

do
    -- Leaves return true, false or "running". Remember each branch's child
    -- while a running leaf waits for the next update.
    function obm.ai.behaviour(tree, context)
        local current, active = {}
        local function interrupt(reason)
            local previous = active
            current, active = {}, nil
            if previous and previous.cancel then previous.cancel(context, reason) end
            return previous ~= nil
        end
        local function visit(node)
            if type(node) == "function" then return node(context) end
            if node.action then
                local action = node.action
                if action.when and not action.when(context) then
                    if active == action then interrupt("guard") end
                    return false
                end
                if active ~= action then
                    active = action
                    if action.start then action.start(context) end
                end
                local state = action.tick(context)
                if state ~= "running" then
                    active = nil
                    if action.finish then action.finish(context, state) end
                end
                return state
            end
            local children = assert(node.sequence or node.selector, "expected sequence or selector")
            local desired = node.sequence ~= nil
            for i = current[node] or 1, #children do
                local state = visit(children[i])
                if state == "running" then
                    current[node] = i
                    return state
                end
                if state ~= desired then
                    current[node] = nil
                    return not desired
                end
            end
            current[node] = nil
            return desired
        end
        return {
            tick = function()
                return visit(tree)
            end,
            reset = function()
                interrupt("reset")
            end,
            interrupt = function(_, reason)
                return interrupt(reason or "interrupt")
            end,
            disconnect = function()
                return interrupt("disconnect")
            end,
        }
    end
    function obm.ai.schedule(ref, entries, clock)
        local last = -math.huge
        for _, entry in ipairs(entries) do
            assert(finite(entry.at) > last and type(entry.run) == "function", "expected ordered schedule")
            last = entry.at
        end
        local scope = api.scope("schedule")
        local previous
        scope:add(function()
            if previous and previous.leave then previous.leave(ref) end
            previous = nil
        end)
        local function update(t)
            if not world.exists(ref) then
                scope:disconnect()
                return
            end
            local active, upcoming
            for _, entry in ipairs(entries) do
                if t < entry.at then
                    upcoming = entry.at
                    break
                end
                active = entry
            end
            if active ~= previous then
                if previous and previous.leave then previous.leave(ref) end
                previous = active
                if active then active.run(ref) end
            end
            return upcoming
        end
        if clock then
            scope:add(listen("frame", function()
                update(clock())
            end))
        else
            local stopped = false
            scope:add(function()
                stopped = true
            end)
            scope:add(listen("entity_removed", function(id)
                if id == ref then scope:disconnect() end
            end))
            local id = task.run(function()
                task.wait_frames(1)
                while not stopped do
                    local t = api.mission.level_time()
                    local nextAt = update(t)
                    if stopped or not nextAt then return end
                    task.wait(nextAt - t)
                end
            end)
            if id then scope:add(id) end
        end
        return scope
    end
end

do
    function obm.entity.spawner(def)
        identifier(def.name)
        local live, closed = {}, false
        local scope = api.scope()
        function scope:spawn(point)
            if closed then return nil, "closed spawner" end
            if def.limit and #live >= def.limit then return nil, "spawn limit" end
            local obj, err = api.entity.create(
                def.name,
                { clone = def.clone, position = point or def.position, parent = def.parent }
            )
            if not obj then return nil, err end
            live[#live + 1] = obj
            obj:on_removed(function()
                for i, v in ipairs(live) do
                    if v == obj then
                        table.remove(live, i)
                        break
                    end
                end
            end)
            return obj
        end
        function scope:reset()
            for i = #live, 1, -1 do
                live[i]:destroy()
                live[i] = nil
            end
        end
        scope:add(function()
            closed = true
            scope:reset()
        end)
        return scope
    end
    function obm.checkpoint(refs, opts)
        opts = opts or {}
        local rows, scene = {}, epoch
        for _, ref in ipairs(refs) do
            local p = assert(position(ref), "missing checkpoint entity")
            rows[#rows + 1] = { ref = ref, p = p, extra = opts.capture and opts.capture(ref) }
        end
        return {
            reset = function()
                if scene ~= epoch then return false, "expired checkpoint" end
                for _, row in ipairs(rows) do
                    if not world.exists(row.ref) then return false, "missing entity" end
                end
                for _, row in ipairs(rows) do
                    if not world.set_pos(row.ref, row.p:unpack()) then return false, "move failed" end
                    if opts.restore then opts.restore(row.ref, row.extra) end
                end
                if opts.reset then opts.reset() end
                return true
            end,
        }
    end
end

do
    -- Per-peer sequence numbers reject duplicates and delayed snapshots.
    -- The caller chooses the transport, clock, authority and send rate.
    obm.sync = {}
    function obm.sync.channel(name, initial)
        assert(type(name) == "string" and name ~= "", "expected channel")
        local seq, seen, baselines = 0, {}, {}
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
        local function blend(a, b, t)
            if type(a) == "number" and type(b) == "number" then return a + (b - a) * t end
            if type(a) == "table" and type(b) == "table" then
                for k, v in pairs(a) do
                    a[k] = blend(v, b[k], t)
                end
            end
            return a
        end
        local channel = { state = copy(initial or {}) }
        function channel:snapshot()
            seq = seq + 1
            return { channel = name, seq = seq, state = copy(self.state) }
        end
        function channel:interpolate(a, b, t)
            t = math.max(0, math.min(1, finite(t)))
            if t == 1 then return copy(b) end
            return blend(copy(a), b, t)
        end
        function channel:delta(base)
            assert(
                base.channel == name
                    and type(base.state) == "table"
                    and math.tointeger(base.seq)
                    and base.seq > 0
                    and base.seq <= seq,
                "invalid delta base"
            )
            local packet = self:snapshot()
            packet.base, packet.removed = base.seq, {}
            for k, v in pairs(base.state) do
                if packet.state[k] == nil then
                    packet.removed[#packet.removed + 1] = k
                elseif equal(v, packet.state[k]) then
                    packet.state[k] = nil
                end
            end
            return packet
        end
        function channel:receive(peer, packet)
            if
                type(packet) ~= "table"
                or packet.channel ~= name
                or type(packet.state) ~= "table"
                or type(packet.seq) ~= "number"
                or not math.tointeger(packet.seq)
                or packet.seq < 1
                or peer == nil
            then
                return false, "invalid snapshot"
            end
            if packet.seq <= (seen[peer] or 0) then return false, "stale snapshot" end
            local valid, state = pcall(copy, packet.state)
            if not valid then return false, "invalid snapshot state" end
            if packet.base ~= nil then
                if seen[peer] ~= packet.base or type(packet.removed) ~= "table" then
                    return false, "missing delta base"
                end
                local combined = copy(baselines[peer])
                for _, k in ipairs(packet.removed) do
                    if type(k) ~= "string" and math.type(k) ~= "integer" then
                        return false, "invalid removed key"
                    end
                    combined[k] = nil
                end
                for k, v in pairs(state) do
                    combined[k] = v
                end
                state = combined
            end
            self.state = state
            seen[peer], baselines[peer] = packet.seq, copy(state)
            return true
        end
        function channel:send(host, port)
            local data, err = api.json.encode(self:snapshot())
            if not data then return false, err end
            return api.net.send(host, port, data)
        end
        -- Input acknowledgements advance independently of snapshot sequence.
        -- Apply a pure reducer to local predictions and replay unacknowledged
        -- commands on a fresh copy of the authoritative state.
        local pending, issued, accepted = {}, 0, 0
        local authority
        function channel:forget(peer)
            seen[peer], baselines[peer] = nil, nil
            if not authority or authority == peer then
                pending, issued, accepted, authority = {}, 0, 0, nil
            end
        end
        function channel:reconnect(peer, packet)
            if type(packet) ~= "table" or packet.base ~= nil or peer == nil then
                return false, "full snapshot required"
            end
            local old = seen[peer]
            seen[peer] = nil
            local ok, err = self:receive(peer, packet)
            if not ok then
                seen[peer] = old
                return false, err
            end
            pending, issued, accepted, authority = {}, 0, 0, peer
            return true
        end
        function channel:predict(input, reduce)
            assert(type(input) == "table" and type(reduce) == "function", "expected input and reducer")
            local command = copy(input)
            local state = copy(self.state)
            reduce(state, copy(command))
            issued = issued + 1
            pending[#pending + 1] = { id = issued, input = command, apply = reduce }
            self.state = state
            return issued
        end
        function channel:reconcile(peer, packet, ack)
            if math.type(ack) ~= "integer" or ack < accepted or ack > issued then
                return false, "invalid acknowledgement"
            end
            local prior, previous, baseline = self.state, seen[peer], baselines[peer]
            local ok, err = self:receive(peer, packet)
            if not ok then return false, err end
            local remaining = {}
            for _, cmd in ipairs(pending) do
                if cmd.id > ack then
                    local valid, reason = pcall(cmd.apply, self.state, copy(cmd.input))
                    if not valid then
                        self.state, seen[peer], baselines[peer] = prior, previous, baseline
                        return false, tostring(reason)
                    end
                    remaining[#remaining + 1] = cmd
                end
            end
            pending, accepted, authority = remaining, ack, peer
            return true
        end
        return channel
    end
end

do
    local ui = api.ui
    function obm.ui.widget(id, initial, draw)
        assert(type(draw) == "function", "expected renderer")
        local data = storage.read(id)
        if type(data) ~= "table" then data = copy(initial) end
        return listen("ui_draw", function()
            if draw(data) then assert(storage.write(id, data)) end
        end)
    end
    function obm.ui.layout(columns, items, render)
        assert(math.type(columns) == "integer" and columns >= 1, "expected positive column count")
        assert(type(render) == "function", "expected renderer")
        local changed = false
        for n, item in ipairs(items) do
            if (n - 1) % columns ~= 0 then ui.same_line() end
            if render(item, n) then changed = true end
        end
        return changed
    end
    function obm.ui.panel(id, opts, draw)
        assert(
            type(id) == "string" and type(opts) == "table" and type(draw) == "function",
            "expected id, options and draw"
        )
        local title = (opts.title or id) .. "###" .. owner .. "/" .. id
        return ui.widget(id, opts.initial or {}, function(data)
            return ui.styled(opts.style or {}, function()
                local open = ui.begin_window(title, opts.x, opts.y, opts.width, opts.height)
                local ok, changed = true, false
                if open then
                    ok, changed = pcall(draw, data)
                end
                ui.end_window()
                if not ok then error(changed, 0) end
                return changed
            end)
        end)
    end
    function obm.ui.menu(items, selected, columns)
        if #items == 0 then return nil end
        local i, activate = ui.navigate(selected or 1, #items, columns)
        for n, item in ipairs(items) do
            if columns and (n - 1) % columns ~= 0 then ui.same_line() end
            if (selected or 1) ~= i and n == i and ui.focus_next then ui.focus_next() end
            if ui.button(item.label .. "##" .. n) or (n == i and activate) then
                if item.action then item.action(item) end
                return n, true
            end
        end
        return i, false
    end
    function obm.hud.meter(x, y, width, height, fraction, color)
        api.hud.rect(x, y, width, height, 0x111111, 0.7)
        api.hud.rect(x, y, width * math.max(0, math.min(1, finite(fraction))), height, color or 0x66ee99, 1)
    end
    function obm.hud.notify(text, seconds, color)
        local left = finite(seconds or 3)
        local sub
        sub = listen("hud_draw", function()
            left = left - api.time.real_dt()
            if left <= 0 then
                sub:disconnect()
                return
            end
            api.hud.text(32, 48, 20, color or 0xffffff, math.min(1, left * 3), text)
        end)
        return sub
    end
    function obm.lights.transition(from, to, seconds)
        local elapsed = 0
        assert(finite(seconds) > 0, "expected positive duration")
        local a, b = position(from), position(to)
        local sub
        sub = listen("frame", function(dt)
            elapsed = math.min(seconds, elapsed + dt)
            api.lights.set_global(a:lerp(b, elapsed / seconds):unpack())
            if elapsed == seconds then sub:disconnect() end
        end)
        return sub
    end
    function obm.effects.grade(from, to, seconds)
        local elapsed, output = 0, {}
        assert(finite(seconds) > 0, "expected positive duration")
        for k, v in pairs(to) do
            finite(from[k])
            finite(v)
        end
        local sub
        sub = listen("frame", function(dt)
            elapsed = math.min(seconds, elapsed + dt)
            for k, v in pairs(to) do
                output[k] = api.math.lerp(from[k], v, elapsed / seconds)
            end
            api.atmosphere.set(output)
            if elapsed == seconds then sub:disconnect() end
        end)
        return sub
    end
end
