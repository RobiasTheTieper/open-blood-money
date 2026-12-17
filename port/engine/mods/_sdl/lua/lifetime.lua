-- Capture the public handle, leaving implementation details (shared event
-- pumps, caches and nested constructors) under its disposer's control.
do
    local function capture(ns, key, name)
        if not ns or not ns[key] then return end
        local create = ns[key]
        ns[key] = function(...)
            local ctx = currentContext()
            if not ctx or ctx.creating then return create(...) end
            assert(not ctx.scope.closed, "closed scope")
            ctx.creating = true
            local out = table.pack(pcall(create, ...))
            ctx.creating = nil
            if not out[1] then error(out[2], 2) end
            local v = out[2]
            local h
            if type(v) == "table" or type(v) == "userdata" then
                if v.disconnect or v.stop or v.destroy or v.remove or v.cancel then h = ctx.scope:own(v) end
            elseif ns == task and type(v) == "number" then
                h = ctx.scope:own(v)
            elseif ns == api.audio and v == true and out[3] then
                h = ctx.scope:own(out[3], api.audio.stop_emitter)
            end
            if h then h.kind = name end
            return table.unpack(out, 2, out.n)
        end
    end
    for name in
        ([[
        scope on once intercept scripts.on_message scripts.hook_api timeline events.on commands.register world.watch
        task.run task.after task.every task.operation actions.context
        entity.create entity.component entity.prefab entity.spawner
        trigger.sphere trigger.box objectives.create mission.scenario mission.director
        ai.schedule ai.group ai.behaviour cutscene.sequence
        ui.widget ui.panel hud.notify audio.play audio.play_3d audio.stream audio.start audio.playlist
        camera.path camera.sequence camera.track animation.play animation.attach animation.bone
        physics.body physics.on_collision physics.constraint navigation.obstacle navigation.link navigation.gate
        effects.fade effects.emitter effects.decal effects.particles effects.grade lights.transition
    ]]):gmatch("%S+")
    do
        local group, key = name:match("^(%w+)%.(.+)$")
        if group then
            capture(api[group], key, name)
        else
            capture(api, name, name)
        end
    end
end

-- Native ID-based setters reuse slots. Keep one current request per scope
-- and replay the previous live request when a temporary override ends.
do
    local function named(ns, label, methods, remove)
        if not ns or not ns[remove] then return end
        local slots = {}
        local clear = ns[remove]
        ns[remove] = function(id, ...)
            local out = table.pack(clear(id, ...))
            if out[1] ~= false then slots[id] = nil end
            return table.unpack(out, 1, out.n)
        end
        for key in methods:gmatch("%S+") do
            local set = ns[key]
            if set then
                ns[key] = function(id, ...)
                    local ctx = currentContext()
                    if ctx then assert(not ctx.scope.closed, "closed scope") end
                    local out = table.pack(set(id, ...))
                    if out[1] then
                        if not ctx or ctx.creating then
                            slots[id] = nil
                        else
                            local list = slots[id] or {}
                            slots[id] = list
                            local scope = ctx.scope
                            local request
                            for i, row in ipairs(list) do
                                if row.scope == scope then
                                    request = table.remove(list, i)
                                    break
                                end
                            end
                            if not request then
                                request = { scope = scope }
                                scope:own(request, function(entry)
                                    if slots[id] ~= list then return end
                                    local top = list[#list]
                                    for i, row in ipairs(list) do
                                        if row == entry then
                                            table.remove(list, i)
                                            break
                                        end
                                    end
                                    if top ~= entry then return end
                                    local prev = list[#list]
                                    if prev then
                                        prev.set(id, table.unpack(prev.args, 1, prev.args.n))
                                    else
                                        slots[id] = nil
                                        clear(id)
                                    end
                                end).kind = label
                                    .. "."
                                    .. id
                            end
                            request.set, request.args = set, table.pack(...)
                            list[#list + 1] = request
                        end
                    end
                    return table.unpack(out, 1, out.n)
                end
            end
        end
    end
    named(api.lights, "light", "add_point add_spot", "remove")
    named(api.props, "prop", "spawn", "remove")
    named(api.ghost, "ghost", "play set_pose", "remove")
    named(api.map, "map", "add_label add_icon", "remove")
    named(api.actions, "action", "register", "unregister")
end
