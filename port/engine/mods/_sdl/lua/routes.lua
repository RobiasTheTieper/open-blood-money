-- Route overlays use the engine pathfinder for every ordinary leg. Explicit
-- links can cross otherwise disconnected islands. Obstacles move with refs.
do
    local obstacles, links = {}, {}
    local function register(set, entry)
        set[#set + 1] = entry
        function entry:disconnect()
            for i, v in ipairs(set) do
                if v == self then
                    table.remove(set, i)
                    if self.watch then self.watch:disconnect() end
                    if self.removed then self.removed:disconnect() end
                    if self.native then world.nav_obstacle(self.native) end
                    return true
                end
            end
            return false
        end
        return entry
    end
    function obm.navigation.obstacle(center, radius)
        assert(position(center) and finite(radius) > 0, "invalid obstacle")
        local entry = register(obstacles, { center = center, radius = radius })
        if world.nav_obstacle then
            local function move()
                local p = position(center)
                if p then
                    local id = world.nav_obstacle(entry.native, p.x, p.y, p.z, radius)
                    if not id and entry.native then world.nav_obstacle(entry.native) end
                    entry.native = id
                end
            end
            move()
            if type(center) == "number" then
                entry.watch = world.watch(center, "$position", move)
                entry.removed = listen("entity_removed", function(ref)
                    if ref == center then entry:disconnect() end
                end)
            end
        end
        return entry
    end
    function obm.navigation.gate(lower, upper, open, mask)
        local a, b = assert(position(lower)), assert(position(upper))
        local id = world.nav_gate(nil, a.x, a.y, a.z, b.x, b.y, b.z, open, mask, api.resources.priority())
        if not id then return nil, "no pathfinder or too many gates" end
        return {
            disconnect = function()
                return world.nav_gate(id) or false
            end,
        }
    end
    function obm.navigation.link(from, to, opts)
        opts = opts or {}
        local a, b = position(from), position(to)
        assert(a and b, "missing endpoint")
        local cost = finite(opts.cost or a:distance(b))
        assert(cost >= 0, "negative link cost")
        return register(links, { from = from, to = to, cost = cost, both = opts.both, tag = opts.tag })
    end
    local function clear(a, b, blocked)
        local d = b - a
        local len = d:dot(d)
        for _, o in ipairs(blocked) do
            local t = len > 0 and math.max(0, math.min(1, (o.p - a):dot(d) / len)) or 0
            if o.p:distance_squared(a + d * t) < o.r * o.r then return false end
        end
        return true
    end
    function obm.navigation.path(from, to, opts)
        local a, b = position(from), position(to)
        if not a or not b then return nil, "missing endpoint" end
        if not opts and not next(links) and not next(obstacles) then
            return world.path(a.x, a.y, a.z, b.x, b.y, b.z)
        end
        opts = opts or {}
        local margin = finite(opts.clearance or 0)
        assert(margin >= 0, "negative clearance")
        local nodes, blocked, edges = { a, b }, {}, {}
        for _, o in ipairs(obstacles) do
            local p = position(o.center)
            if p then
                local r = o.radius + margin
                blocked[#blocked + 1] = { p = p, r = r }
                for _, x in ipairs({ -1, 1 }) do
                    for _, z in ipairs({ -1, 1 }) do
                        nodes[#nodes + 1] = p + vec(x * r, 0, z * r)
                    end
                end
            end
        end
        for _, link in ipairs(links) do
            local p, q = position(link.from), position(link.to)
            if p and q and (not opts.allow_link or opts.allow_link(link)) then
                local i = #nodes + 1
                nodes[i], nodes[i + 1] = p, q
                edges[i] = { dest = i + 1, link = link }
                if link.both then edges[i + 1] = { dest = i, link = link } end
            end
        end
        local function leg(i, j)
            local p, q = nodes[i], nodes[j]
            if p:distance_squared(q) < 0.000001 then return {}, 0 end
            local route, cost = world.path(p.x, p.y, p.z, q.x, q.y, q.z, opts)
            if route then
                local prev = p
                for _, point in ipairs(route) do
                    local here = position(point)
                    if not clear(prev, here, blocked) or (opts.accept and not opts.accept(point)) then
                        route = nil
                        break
                    end
                    prev = here
                end
                if route and not clear(prev, q, blocked) then route = nil end
            end
            local e = edges[i]
            if
                e
                and e.dest == j
                and (not route or e.link.cost < cost)
                and clear(p, q, blocked)
                and (not opts.accept or opts.accept(q))
            then
                return { { x = q.x, y = q.y, z = q.z, link = e.link.tag or true } }, e.link.cost
            end
            return route, cost
        end
        local dist, done, via, paths = { [1] = 0 }, {}, {}, {}
        while true do
            local i
            for j = 1, #nodes do
                if dist[j] and not done[j] and (not i or dist[j] < dist[i]) then i = j end
            end
            if not i or (opts.max_cost and dist[i] > opts.max_cost) then return nil, "no admissible route" end
            if i == 2 then break end
            done[i] = true
            for j = 2, #nodes do
                if not done[j] then
                    local path, cost = leg(i, j)
                    if path and (not dist[j] or dist[i] + cost < dist[j]) then
                        dist[j], via[j], paths[j] = dist[i] + cost, i, path
                    end
                end
            end
        end
        local legs, result, i = {}, {}, 2
        while i ~= 1 do
            legs[#legs + 1] = paths[i]
            i = via[i]
        end
        for n = #legs, 1, -1 do
            for _, p in ipairs(legs[n]) do
                result[#result + 1] = p
            end
        end
        return result, dist[2]
    end
    onReset(function()
        for i = #obstacles, 1, -1 do
            obstacles[i]:disconnect()
        end
        for i = #links, 1, -1 do
            links[i]:disconnect()
        end
    end)
end
