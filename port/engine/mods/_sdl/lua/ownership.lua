-- Each environment (including a candidate reload) owns a distinct layer.
-- Keep native functions and data here, never a foreign environment's callbacks.
do
    obm.resources = {}
    local token, priority = {}, 0
    local function layerId()
        local ctx = currentContext()
        return ctx and ctx.scope.layerId or token
    end
    shared.slots = shared.slots or {}
    local slots = shared.slots
    local function apply(layer)
        return layer.fn(table.unpack(layer.args, 1, layer.args.n))
    end
    local function winner(slot)
        if selectWinner then return selectWinner(slot.layers) end
        local best
        for _, layer in pairs(slot.layers) do
            if
                not best
                or layer.priority > best.priority
                or (layer.priority == best.priority and layer.order > best.order)
            then
                best = layer
            end
        end
        return best
    end
    local function remove(key, target, ...)
        local slot = slots[key]
        if not slot then return false end
        local previous, removed = winner(slot), false
        for id, layer in pairs(slot.layers) do
            if target == "*" or target == layer.owner or id == target or (not target and id == layerId()) then
                slot.layers[id] = nil
                removed = true
            end
        end
        local nextLayer = winner(slot)
        if previous == nextLayer then return removed end
        while nextLayer do
            local ok, result = pcall(apply, nextLayer)
            if ok and result ~= false then return true end
            -- A deferred layer can lose its actor or asset before it becomes active.
            for id, layer in pairs(slot.layers) do
                if layer == nextLayer then
                    slot.layers[id] = nil
                    break
                end
            end
            nextLayer = winner(slot)
        end
        slots[key] = nil
        if select("#", ...) > 0 then
            slot.reset.fn(...)
        else
            apply(slot.reset)
        end
        return true
    end
    local function numbers(args, required, last)
        for i = 1, last do
            if i <= required or args[i] ~= nil then
                assert(math.abs(finite(args[i])) <= 3.40282346e38, "number outside engine range")
            end
        end
    end
    local flags = {
        ["lights.blackout"] = true,
        ["lights.flashlight"] = true,
        ["mission.rules"] = true,
        ["music.action"] = true,
        ["hud.osd"] = true,
    }
    local function validate(key, a)
        if flags[key] then assert(type(a[1]) == "boolean", "expected boolean") end
        if key:sub(1, 3) == "ai." then
            assert(
                math.type(a[1]) == "integer" and type(a[2]) == "boolean",
                "expected actor reference and boolean"
            )
        end
        if key == "camera.pose" then
            numbers(a, 6, 7)
            if a[8] ~= nil then
                assert(type(a[8]) == "table", "expected camera options")
                if a[8].horizontal_fov ~= nil then
                    local fov = finite(a[8].horizontal_fov)
                    assert(fov >= 5 and fov <= 150, "expected horizontal FOV from 5 to 150")
                end
            end
        elseif key == "camera.fov" or key == "audio.high" then
            numbers(a, 1, 1)
        elseif key == "audio.pitch" then
            numbers(a, 0, 1)
        elseif key == "lights.flashlight" and a[2] ~= nil then
            finite(a[2])
        elseif key == "audio.duck" then
            numbers(a, 0, 2)
        elseif key == "lights.tint" and a.n > 0 then
            numbers(a, 3, 3)
        elseif key == "weather" then
            assert(
                type(a[1]) == "string" and ({ rain = true, snow = true, ash = true, none = true })[a[1]:lower()],
                "unknown weather"
            )
            if a[2] ~= nil then finite(a[2]) end
        elseif key == "mission.hold" and a[1] ~= nil then
            assert(type(a[1]) == "table", "expected hold options")
            if a[1].timeout ~= nil then finite(a[1].timeout) end
        elseif key == "music.track" then
            assert(type(a[1]) == "string" or math.tointeger(a[1]), "expected track name or number")
        elseif key:sub(1, 12) == "music.layer." then
            assert(type(a[2]) == "string", "expected music path")
            if a[3] ~= nil then finite(a[3]) end
            if a[4] ~= nil then finite(a[4]) end
        elseif key == "difficulty" or key == "atmosphere" then
            for k, v in pairs(a[1]) do
                if k == "headshots_against_hitman" then
                    assert(type(v) == "boolean", "expected boolean")
                elseif k:match("_hp$") then
                    assert(math.tointeger(v), "expected integer")
                else
                    finite(v)
                end
            end
            local fog = a[2]
            if fog and fog[1] ~= nil then
                assert(
                    finite(fog[1]) >= 0 and finite(fog[2]) >= fog[1] + 1 and math.tointeger(fog[3]),
                    "invalid fog"
                )
            end
        elseif key:sub(1, 7) == "patrol." then
            assert(math.tointeger(a[1]) and type(a[2]) == "table" and #a[2] > 0, "expected patrol points")
            for _, p in ipairs(a[2]) do
                finite(p.x)
                finite(p.y)
                finite(p.z)
                if p.wait then finite(p.wait) end
            end
            if a[3] ~= nil then finite(a[3]) end
        end
    end
    local function claim(key, fn, args, reset, initial, persistent)
        validate(key, args)
        local slot = slots[key] or { layers = {}, reset = { fn = reset, args = initial }, persistent = persistent }
        shared.order = (shared.order or 0) + 1
        local layer = {
            source = origin and origin(),
            owner = owner,
            priority = priority,
            order = shared.order,
            fn = fn,
            args = args,
        }
        local token = layerId()
        local old = winner(slot)
        if token ~= nil and currentContext() and not slot.layers[token] then
            currentContext().scope:add(function()
                if slots[key] == slot then remove(key, token) end
            end)
        end
        if old and old.priority > priority and old ~= slot.layers[token] then
            slot.layers[token] = layer
            return true
        end
        local result = table.pack(apply(layer))
        if result[1] == false then return table.unpack(result, 1, result.n) end
        slot.layers[token], slots[key] = layer, slot
        local top = winner(slot)
        if top ~= layer then apply(top) end
        return table.unpack(result, 1, result.n)
    end
    function obm.resources.priority(value)
        if value ~= nil then
            local prior, undo = priority, activeJournal()
            priority = finite(value)
            if undo then undo[#undo + 1] = function()
                priority = prior
            end end
        end
        return priority
    end
    function obm.resources.handle(key)
        local token = layerId()
        local slot = slots[key]
        local current = slot and slot.layers[token]
        if not current then return nil, "no request for this resource" end
        return {
            disconnect = function()
                if slots[key] ~= slot or slot.layers[token] ~= current then return false end
                return remove(key, token)
            end,
        }
    end
    function obm.resources.clear(key, mod)
        return remove(key, mod)
    end
    function obm.resources.list(conflicts)
        local rows = {}
        for key, slot in pairs(slots) do
            local top = winner(slot)
            local busy = next(slot.layers, next(slot.layers)) ~= nil
            if busy or not conflicts then
                for _, v in pairs(slot.layers) do
                    rows[#rows + 1] = {
                        key = key,
                        owner = v.owner,
                        value = api.debug.inspect(v.args),
                        source = v.source,
                        order = v.order,
                        priority = v.priority,
                        active = v == top,
                        conflict = busy,
                    }
                end
            end
        end
        table.sort(rows, function(a, b)
            if a.key == b.key then return a.owner < b.owner end
            return a.key < b.key
        end)
        return rows
    end
    onReset(function(closing)
        local keys = {}
        for key, slot in pairs(slots) do
            local layer = slot.layers[token]
            if layer and (closing or not slot.persistent) then
                keys[#keys + 1] = { key = key, order = layer.order }
            end
        end
        table.sort(keys, function(a, b)
            return a.order > b.order
        end)
        for _, entry in ipairs(keys) do
            local ok, err = pcall(remove, entry.key)
            if not ok then logError(tostring(err)) end
        end
    end)
    local pack = table.pack
    function obm.world.override(ref, name, value)
        assert(math.type(ref) == "integer" and type(name) == "string", "expected reference and property name")
        local initial, err = readProp(ref, name)
        if err then return nil, err end
        assert(type(initial) == type(value), "property type mismatch")
        if type(value) == "number" then finite(value) end
        local key = "property." .. ref .. "." .. name:lower()
        local ok, why = claim(
            key,
            setProp,
            pack(ref, name, type(value) == "table" and copy(value) or value),
            setProp,
            pack(ref, name, initial)
        )
        if not ok then return nil, why end
        return api.resources.handle(key)
    end
    function obm.physics.material(ref, opts)
        assert(math.type(ref) == "integer" and type(opts) == "table", "expected reference and material")
        local friction, restitution = finite(opts.friction or 0.5), finite(opts.restitution or 0)
        assert(
            friction >= 0 and friction <= 1 and restitution >= 0 and restitution <= 1,
            "expected coefficients in [0,1]"
        )
        local key = "material." .. ref
        if
            not claim(
                key,
                world.contact_response,
                pack(ref, friction, restitution),
                world.contact_response,
                pack(ref)
            )
        then
            return nil, "no active rigid body"
        end
        return api.resources.handle(key)
    end
    local function bind(ns, method, key, clear, initial, persistent)
        local t = api[ns]
        local fn = t[method]
        local reset = clear and t[clear] or fn
        t[method] = function(...)
            local args = pack(...)
            for i = 1, args.n do
                if type(args[i]) == "table" then args[i] = copy(args[i]) end
            end
            return claim(key, fn, args, reset, initial, persistent)
        end
        if clear then t[clear] = function(...)
            remove(key, nil, ...)
        end end
    end
    local hud, lights, ai, audio, music = api.hud, api.lights, api.ai, api.audio, api.music
    local vanilla, osd = hud.set_vanilla_visible, hud.set_osd_visible
    function obm.hud.set_vanilla_visible(element, visible)
        assert(type(visible) == "boolean", "expected visibility flag")
        element = element:lower()
        if element == "all" then
            for _, name in ipairs({ "health", "weapon", "compass", "crosshair", "info", "actions", "rating" }) do
                hud.set_vanilla_visible(name, visible)
            end
        elseif visible then
            remove("hud." .. element)
        else
            claim(
                "hud." .. element,
                vanilla,
                pack(element, false),
                vanilla,
                pack(element, hud.vanilla_visible(element)),
                true
            )
        end
    end
    function obm.hud.set_osd_visible(on)
        claim("hud.osd", osd, pack(on), osd, pack(hud.osd_visible()))
    end
    bind("camera", "set_override", "camera.pose", "clear_override", pack())
    bind("camera", "set_fov", "camera.fov", nil, pack(1))
    bind("fx", "set_weather", "weather", nil, pack("none", 0))
    bind("lights", "set_global", "lights.tint", nil, pack())
    bind("lights", "set_blackout", "lights.blackout", nil, pack(false))
    bind("lights", "set_flashlight", "lights.flashlight", nil, pack(false))
    function obm.lights.reset()
        remove("lights.tint")
        remove("lights.blackout")
        remove("lights.flashlight")
    end
    bind("mission", "set_custom_rules", "mission.rules", nil, pack(false))
    bind("mission", "hold", "mission.hold", "release", pack(0), true)
    bind("audio", "set_high_gain", "audio.high", nil, pack(1))
    bind("audio", "duck_music", "audio.duck", nil, pack(1, 1))
    bind("audio", "set_pitch", "audio.pitch", nil, pack())
    bind("music", "prevent_action", "music.action", nil, pack(false))
    local play, stop = music.play, music.stop
    function obm.music.play(track)
        local ok, reason = music.available(track)
        if not ok then return false, reason end
        local state = music.state()
        local resume = state and state.playing and state.track
        return claim("music.track", play, pack(track), resume and play or stop, pack(resume or 0))
    end
    function obm.music.stop(fade)
        if fade ~= nil then finite(fade) end
        local slot = slots["music.track"]
        if slot and slot.reset.fn == stop then return remove("music.track", nil, fade) end
        if slot then return remove("music.track") end
        return stop(fade)
    end
    local layer = audio.set_music_layer
    function obm.audio.set_music_layer(name, path, volume, fade)
        assert(type(name) == "string" and name ~= "" and #name < 32, "expected layer name")
        name = name:lower()
        if fade ~= nil then finite(fade) end
        local key = "music.layer." .. name
        if path == nil or path == "" then return remove(key, nil, name, "", 0, fade) end
        return claim(key, layer, pack(name, path, volume, fade), layer, pack(name, "", 0, 0))
    end
    local clear = api.shader.clear
    for _, method in ipairs({ "set_preset", "load_custom" }) do
        local fn = api.shader[method]
        api.shader[method] = function(...)
            local a, b, c = ...
            if method == "set_preset" then
                assert(type(a) == "string" and ({
                    thermal = true,
                    nightvision = true,
                    nvg = true,
                    sincity = true,
                    crt = true,
                    sonar = true,
                    comic = true,
                    none = true,
                })[a:lower()], "unknown shader preset")
            else
                assert(
                    (a == nil or type(a) == "string") and (b == nil or type(b) == "string"),
                    "expected shader paths"
                )
            end
            local params = c
            if method == "set_preset" then params = b end
            if params ~= nil then
                assert(type(params) == "table", "expected shader parameters")
                numbers(params, 0, 4)
            end
            return claim("shader", fn, copy(pack(...)), clear, pack())
        end
    end
    local chain = api.shader.chain
    function obm.shader.chain(passes)
        assert(type(passes) == "table" and #passes >= 1 and #passes <= 8, "expected one to eight passes")
        for _, pass in ipairs(passes) do
            assert(type(pass) == "table" and (pass.spv or pass.msl), "missing shader path")
            for _, key in ipairs({ "spv", "msl" }) do
                local value = pass[key]
                if value ~= nil then
                    assert(type(value) == "string" and #value > 0 and #value < 192, "invalid shader path")
                end
            end
            if pass.params then
                assert(type(pass.params) == "table")
                numbers(pass.params, 0, 4)
            end
        end
        return claim("shader", chain, pack(copy(passes)), clear, pack())
    end
    function obm.shader.clear()
        remove("shader")
    end
    for _, ns in ipairs({ "difficulty", "atmosphere" }) do
        local t = api[ns]
        local set, reset, fog = t.set, t.reset, t.fog
        local function applyPatch(patch, range)
            reset()
            set(patch)
            if range then fog(table.unpack(range, 1, range.n)) end
        end
        local function change(changes, range)
            assert(type(changes) == "table", "expected resource fields")
            local current = slots[ns] and slots[ns].layers[layerId()]
            local patch = current and copy(current.args[1]) or {}
            for k, v in pairs(changes) do
                patch[k] = v
            end
            local ok, err = pcall(
                claim,
                ns,
                applyPatch,
                pack(patch, range or (current and current.args[2])),
                reset,
                pack(),
                ns == "difficulty"
            )
            if not ok then
                if slots[ns] and slots[ns].layers[layerId()] == winner(slots[ns]) then apply(winner(slots[ns])) end
                error(err, 2)
            end
        end
        t.set = function(patch)
            change(patch)
        end
        if fog then t.fog = function(...)
            change({}, copy(pack(...)))
        end end
        t.reset = function()
            remove(ns)
        end
    end
    local patrol, stopPatrol = ai.set_patrol, ai.clear_patrol
    function obm.ai.set_patrol(ref, ...)
        return claim("patrol." .. ref, patrol, copy(pack(ref, ...)), stopPatrol, pack(ref))
    end
    function obm.ai.clear_patrol(ref)
        return remove("patrol." .. ref)
    end
    for _, pair in ipairs({
        { "set_invulnerable", "is_invulnerable" },
        { "set_enforcer", "is_enforcer" },
        { "make_ally", "is_ally" },
    }) do
        local set, get = ai[pair[1]], ai[pair[2]]
        ai[pair[1]] = function(ref, value)
            return claim("ai." .. pair[1] .. "." .. ref, set, pack(ref, value), set, pack(ref, get(ref)))
        end
    end
end
