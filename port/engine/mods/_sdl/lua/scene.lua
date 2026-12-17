do
    obm.entity = {}
    local owned, parents, created, moved = {}, {}, {}, {}
    local Entity = {}
    Entity.__index = Entity
    function obm.entity.get(value)
        if type(value) == "string" then value = world.ref(value) end
        local row = value and world.object(value)
        if not row then return nil, "unknown entity" end
        return setmetatable({ ref = value, scene = epoch, path = row.path, identity = row.identity }, Entity)
    end
    function Entity:info()
        if self.scene ~= epoch then return end
        local row = world.object(self.ref)
        if row and row.identity == self.identity then return row end
    end
    function Entity:valid()
        return self:info() ~= nil
    end
    function Entity:position()
        return position(self:info())
    end
    function Entity:move(p, yaw)
        if not self:valid() then return false, "invalid entity" end
        return world.set_pos(self.ref, finite(p.x), finite(p.y), finite(p.z), yaw)
    end
    function Entity:parent()
        local row = self:info()
        if row and row.parent ~= 0 then return api.entity.get(row.parent) end
    end
    function Entity:children()
        local result = {}
        if self:valid() then
            for _, ref in ipairs(world.children(self.ref) or {}) do
                result[#result + 1] = api.entity.get(ref)
            end
        end
        return result
    end
    function Entity:on_removed(fn)
        assert(type(fn) == "function" and self:valid(), "expected live entity and callback")
        local sub
        sub = listen("entity_removed", function(ref)
            if ref == self.ref and not self:valid() then
                sub:disconnect()
                fn(self)
            end
        end)
        return sub
    end
    function Entity:components()
        if self:valid() then return world.components(self.ref) end
    end
    function Entity:set_parent(parent)
        if not self:valid() then return false, "invalid entity" end
        local before = self:info().parent
        if not world.reparent(self.ref, parent) then return false, "invalid parent" end
        if not owned[self.ref] and not parents[self.ref] then
            parents[self.ref] = { ref = before, entity = self }
            moved[#moved + 1] = self.ref
        end
        self.path = self:info().path
        return true
    end
    function Entity:destroy()
        if not self:valid() or not world.destroy_node(self.ref) then return false, "cannot destroy entity" end
        if owned[self.ref] then
            for i = #created, 1, -1 do
                if created[i] == self.ref then
                    table.remove(created, i)
                    break
                end
            end
        end
        owned[self.ref], parents[self.ref] = nil, nil
        self.scene = -1
        return true
    end
    function obm.entity.create(name, opts)
        opts = opts or {}
        local point = position(opts.position)
        local ref = world.create_node(name, opts.parent, opts.clone, opts.recursive)
        if not ref then return nil, "creation failed" end
        local entity = api.entity.get(ref)
        owned[ref] = entity
        created[#created + 1] = ref
        if point and not entity:move(point, opts.yaw) then
            entity:destroy()
            return nil, "placement failed"
        end
        return entity
    end
    function Entity:clone(name, parent, recursive)
        if not self:valid() then return nil, "invalid entity" end
        return api.entity.create(name, {
            clone = self.ref,
            parent = parent or self:info().parent,
            position = self:position(),
            recursive = recursive,
        })
    end
    onReset(function(closing)
        if closing then
            for i = #moved, 1, -1 do
                local ref = moved[i]
                if parents[ref] and parents[ref].entity:valid() then world.reparent(ref, parents[ref].ref) end
            end
            for i = #created, 1, -1 do
                local ref = created[i]
                if owned[ref] and owned[ref]:valid() then world.destroy_node(ref) end
            end
        end
        owned, parents, created, moved = {}, {}, {}, {}
    end)
end

do
    local motions = {}
    local physics = api.physics
    function obm.physics.raycast(from, to)
        local a, b = position(from), position(to)
        if not a or not b then return nil, "missing endpoint" end
        return world.raycast(a.x, a.y, a.z, b.x, b.y, b.z)
    end
    function obm.physics.overlap(center, radius, kind)
        return world.query({ origin = center, radius = finite(radius), type = kind, sort = "distance" })
    end
    function obm.physics.cast(from, to, radius)
        local a, b = position(from), position(to)
        if not a or not b then return nil, "missing endpoint" end
        if type(radius) == "table" then
            local d = assert(position(radius))
            return world.sphere_cast(a.x, a.y, a.z, b.x, b.y, b.z, d.x, d.y, d.z)
        end
        return world.sphere_cast(a.x, a.y, a.z, b.x, b.y, b.z, finite(radius))
    end
    function obm.physics.on_collision(ref, fn)
        assert(type(fn) == "function", "expected callback")
        return listen("collision", function(id, other, x, y, z)
            if id == ref or other == ref then fn({ ref = id == ref and other or id, x = x, y = y, z = z }, ref) end
        end)
    end
    function obm.physics.impulse(ref, force)
        local f = assert(position(force), "missing impulse")
        if not world.rigid_motion(ref, f.x, f.y, f.z, true) then return false, "no active rigid body" end
        return true
    end
    function obm.physics.constraint(ref, target, opts)
        assert(math.type(ref) == "integer" and ref ~= target, "expected distinct endpoints")
        opts = opts or {}
        local other = type(target) == "number"
        local a, b = position(ref), position(target)
        if not a or not b or not world.rigid_motion(ref) or (other and not world.rigid_motion(target)) then
            return nil, "expected live rigid bodies or a fixed anchor"
        end
        local length = finite(opts.length or a:distance(b))
        local k, d = finite(opts.stiffness or 10), finite(opts.damping or 1)
        local limit = opts.break_force and finite(opts.break_force) or math.huge
        assert(length >= 0 and k >= 0 and d >= 0 and limit >= 0, "expected non-negative spring parameters")
        local sub
        sub = listen("frame", function(dt)
            if dt <= 0 then return end
            local p, q = position(ref), position(target)
            local v = physics.velocity(ref)
            local w = other and physics.velocity(target)
            if not p or not q or not v or (other and not w) then
                sub:disconnect()
                return
            end
            local delta = q - p
            local distance = delta:length()
            if distance < 1e-6 then return end
            local axis = delta * (1 / distance)
            local force = (distance - length) * k + ((w or vec(0, 0, 0)) - v):dot(axis) * d
            if math.abs(force) > limit then
                sub:disconnect()
                if opts.on_break then opts.on_break(force) end
                return
            end
            local impulse = axis * (force * math.min(dt, 0.05))
            if not physics.impulse(ref, impulse) or (other and not physics.impulse(target, impulse * -1)) then
                sub:disconnect()
            end
        end)
        return sub
    end
    function obm.physics.velocity(ref)
        if world.rigid_motion then
            local x, y, z, mass = world.rigid_motion(ref)
            if x then return vec(x, y, z), mass end
        end
        local body = motions[ref]
        if body then return position(body.velocity) end
    end
    function obm.physics.set_velocity(ref, velocity, opts)
        opts = opts or {}
        local entity = api.entity.get(ref)
        if not entity then return false, "unknown entity" end
        local v = assert(position(velocity), "missing velocity")
        if opts.on_hit then assert(type(opts.on_hit) == "function", "expected callback") end
        if world.rigid_motion and world.rigid_motion(ref, v.x, v.y, v.z) then
            if motions[ref] then
                motions[ref].sub:disconnect()
                motions[ref] = nil
            end
            if opts.on_hit then return true, physics.on_collision(ref, opts.on_hit) end
            return true
        end
        local body = motions[ref]
        if not body then
            body = {}
            body.sub = listen("frame", function(dt)
                local p = entity:position()
                if not p then
                    body.sub:disconnect()
                    motions[ref] = nil
                    return
                end
                if dt <= 0 then return end
                local nextPos = p + body.velocity * dt
                local hit = body.collide and physics.raycast(p, nextPos)
                if hit and hit.ref ~= ref then
                    entity:move(hit)
                    body.sub:disconnect()
                    motions[ref] = nil
                    if body.on_hit then body.on_hit(hit, ref) end
                elseif not entity:move(nextPos) or body.velocity:dot(body.velocity) == 0 then
                    body.sub:disconnect()
                    motions[ref] = nil
                end
            end)
            motions[ref] = body
        end
        body.velocity = v
        body.on_hit = opts.on_hit or body.on_hit
        body.collide = opts.collide ~= false
        return true
    end
    function obm.physics.apply_force(ref, force, seconds, mass, opts)
        assert(finite(mass or 1) > 0 and finite(seconds) >= 0, "invalid mass or duration")
        if not mass and world.rigid_motion and world.rigid_motion(ref) then
            if opts and opts.on_hit then assert(type(opts.on_hit) == "function", "expected callback") end
            local ok, err = physics.impulse(ref, position(force) * seconds)
            if ok and opts and opts.on_hit then return true, physics.on_collision(ref, opts.on_hit) end
            return ok, err
        end
        return physics.set_velocity(
            ref,
            (physics.velocity(ref) or vec(0, 0, 0)) + position(force) * (seconds / (mass or 1)),
            opts
        )
    end
    onReset(function()
        motions = {}
    end)
end

do
    obm.navigation = {}
    function obm.navigation.reachable(from, to, maxCost, opts)
        local path, cost = api.navigation.path(from, to, opts)
        return path ~= nil and (not maxCost or cost <= maxCost), cost
    end
    function obm.navigation.draw(path, color)
        for i = 2, #path do
            local a, b = path[i - 1], path[i]
            api.draw3d.line(a.x, a.y, a.z, b.x, b.y, b.z, color or 0x66ee99, 1, true)
        end
    end
end

do
    obm.animation = {}
    local ai = api.ai
    local layers, attachments = {}, {}
    -- Keep only tokens shared. Holding the clip here would retain the mod environment.
    shared.activeClips = shared.activeClips or {}
    local activeClips = shared.activeClips
    local function needsUnlock(clip)
        local other = activeClips[clip.other]
        return clip.token.locked and not (other and other.locked)
    end
    local Clip = {}
    Clip.__index = Clip
    function Clip:blend(seconds)
        if self.scene ~= epoch or self.done or activeClips[self.key] ~= self.token then return false end
        local _, _, id = ai.clip(self.ref, self.sequence or self.name)
        if id == nil or id ~= self.sequence then return false end
        return ai.clip(self.ref, self.sequence or self.name, seconds) ~= nil
    end
    function Clip:mix(weight, mask, pose)
        if self.scene ~= epoch or self.done or activeClips[self.key] ~= self.token then return false end
        local _, _, id = ai.clip(self.ref, self.sequence or self.name)
        if not id or id ~= self.sequence then return false end
        return ai.clip(self.ref, self.sequence or self.name, nil, weight, mask, pose) ~= nil
    end
    local function finish(clip, reason)
        if clip.done then return end
        clip.done = true
        if clip.sub then clip.sub:disconnect() end
        if clip.pending then clip.pending:disconnect() end
        if layers[clip.key] == clip then layers[clip.key] = nil end
        if activeClips[clip.key] == clip.token then activeClips[clip.key] = nil end
        local callback = reason and clip.opts.on_interrupt or nil
        if not reason then callback = clip.opts.on_complete end
        if callback then callback(clip, reason) end
    end
    function Clip:stop()
        if self.scene ~= epoch or self.done then return false end
        local _, _, id = ai.clip(self.ref, self.sequence or self.name)
        if activeClips[self.key] == self.token then
            if id and (not self.sequence or self.sequence == id) then
                ai.release(self.ref, self.name, id, needsUnlock(self))
            elseif not id and needsUnlock(self) then
                ai.release(self.ref, nil, nil, true)
            end
        end
        finish(self, "stopped")
        return true
    end
    function obm.animation.play(ref, name, opts)
        opts = copy(opts or {})
        local fade = finite(opts.fade or 0)
        assert(fade >= 0, "invalid fade")
        if opts.layer then
            assert(opts.layer == "upper" or opts.layer == "body", "unknown layer")
            opts.upper_body = opts.layer == "upper"
        end
        if opts.lock == nil then opts.lock = not opts.upper_body end
        local key = tostring(ref) .. (opts.upper_body and ".upper" or ".body")
        if opts.weight ~= nil then
            assert(finite(opts.weight) >= 0 and opts.weight <= 1, "invalid layer weight")
        end
        if opts.mask ~= nil then
            assert(math.type(opts.mask) == "integer" and opts.mask >= 0 and opts.mask <= 511, "invalid state mask")
        end
        for index, value in pairs(opts.pose or {}) do
            assert(math.type(index) == "integer" and index >= 1 and index <= 64, "invalid pose channel")
            finite(value)
        end
        local previous = layers[key]
        local ok, err, sequence = ai.play_anim(ref, name, opts)
        if not ok then return nil, err end
        local id = sequence or select(3, ai.clip(ref, name))
        local clip = setmetatable(
            { key = key, opts = opts, ref = ref, name = name, sequence = id, scene = epoch, done = false },
            Clip
        )
        clip.other = tostring(ref) .. (opts.upper_body and ".body" or ".upper")
        local displaced = activeClips[key]
        clip.token = { locked = opts.lock }
        activeClips[key] = clip.token
        if displaced and displaced.locked and not opts.lock and not (activeClips[clip.other] or {}).locked then
            ai.release(ref, nil, nil, true)
        end
        layers[key] = clip
        local function started()
            -- The engine blends from the outgoing pose in 25 Hz frames.
            if opts.fade ~= nil then clip:blend(fade) end
            if opts.weight or opts.mask or opts.pose then clip:mix(opts.weight or 1, opts.mask, opts.pose) end
            clip.sub = listen("animation_ended", function(sequence, interrupted)
                if sequence ~= clip.sequence then return end
                local _, _, current = ai.clip(ref, name)
                if needsUnlock(clip) and not current and activeClips[key] == clip.token then
                    ai.release(ref, nil, nil, true)
                end
                local reason
                if not world.exists(ref) then
                    reason = "removed"
                elseif interrupted or current or opts.loop then
                    reason = "interrupted"
                end
                finish(clip, reason)
            end)
        end
        if id then
            started()
        else
            local frames = 0
            clip.pending = listen("frame", function()
                local _, _, current = ai.clip(ref, name)
                if activeClips[key] ~= clip.token then return finish(clip, "replaced") end
                frames = frames + 1
                if current then
                    clip.sequence = current
                    clip.pending:disconnect()
                    clip.pending = nil
                    started()
                elseif frames > 3 then
                    if needsUnlock(clip) and activeClips[key] == clip.token then
                        ai.release(ref, nil, nil, true)
                    end
                    finish(clip, "failed")
                end
            end)
        end
        if previous then finish(previous, "replaced") end
        return clip
    end
    function obm.animation.bone(child, parent, bone, offset)
        local p = position(offset) or vec(0, 0, 0)
        if attachments[child] then attachments[child]:disconnect() end
        if not world.bone_link(child, parent, bone, p.x, p.y, p.z) then return nil, "invalid attachment" end
        local handle = {}
        attachments[child] = handle
        function handle:disconnect()
            if attachments[child] ~= self then return false end
            attachments[child] = nil
            return world.bone_link(child, parent, bone)
        end
        return handle
    end
    onReset(function(closing)
        if closing then
            for _, h in pairs(attachments) do
                h:disconnect()
            end
        end
        for key, clip in pairs(layers) do
            if activeClips[key] == clip.token then
                if closing then
                    clip.opts.on_interrupt = nil
                    clip:stop()
                else
                    activeClips[key] = nil
                end
            end
        end
        layers, attachments = {}, {}
    end)
    function obm.animation.attach(child, parent, offset)
        local a, b = api.entity.get(child), api.entity.get(parent)
        if not a or not b or child == parent then return nil, "invalid attachment" end
        local shift = position(offset) or vec(0, 0, 0)
        local attachment = api.scope("attachment")
        local function move()
            local p = b:position()
            if not p or not a:move(p + shift) then attachment:disconnect() end
        end
        local watch, err = world.watch(parent, "$position", move)
        if not watch then
            attachment:disconnect()
            return nil, err
        end
        attachment:add(watch)
        attachment:add(a:on_removed(function()
            attachment:disconnect()
        end))
        attachment:add(b:on_removed(function()
            attachment:disconnect()
        end))
        move()
        return attachment
    end
end
