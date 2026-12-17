do
    local camera = api.camera
    local active
    local easing = {
        linear = function(t)
            return t
        end,
        smooth = api.math.smoothstep,
        ease_in = function(t)
            return t * t
        end,
        ease_out = function(t)
            return t * (2 - t)
        end,
    }
    local applyPose, clearPose = camera.set_override, camera.clear_override
    local function retire()
        local old = active
        active = nil
        if old then old.sub:disconnect() end
    end
    function obm.camera.set_override(...)
        applyPose(...)
        retire()
    end
    function obm.camera.clear_override()
        retire()
        clearPose()
    end
    function obm.camera.stop()
        if active then return active:disconnect() end
        camera.clear_override()
    end
    local function run(update)
        camera.stop()
        local handle = {}
        function handle:disconnect()
            if active ~= self then return false end
            active = nil
            self.sub:disconnect()
            camera.clear_override()
            return true
        end
        handle.sub = listen("frame", function(dt)
            if active ~= handle then return end
            local ok, err = pcall(update, dt, handle)
            if not ok then
                handle:disconnect()
                error(err, 0)
            end
        end)
        active = handle
        return handle
    end
    local function sample(keys, i, field, t, spline)
        local a, b = position(keys[i - 1][field]), position(keys[i][field])
        if not a or not b then return end
        if not spline then return a:lerp(b, t) end
        local c = i > 2 and position(keys[i - 2][field]) or a
        local d = i < #keys and position(keys[i + 1][field]) or b
        return a + ((b - c) + ((c * 2 - a * 5 + b * 4 - d) + (a * 3 - c - b * 3 + d) * t) * t) * (t * 0.5)
    end
    local function avoid(p, target, margin)
        if margin then
            local hit = api.physics.raycast(target, p)
            if hit then
                local distance = target:distance(hit)
                if distance > 0 then
                    return target:lerp(hit, math.max(0.01, 1 - (margin == true and 8 or margin) / distance))
                end
            end
        end
        return p
    end
    function obm.camera.path(points, opts)
        assert(#points >= 2, "expected at least two keyframes")
        opts = opts or {}
        for i, k in ipairs(points) do
            assert(position(k.position) and position(k.target), "missing camera position or target")
            if k.fov then finite(k.fov) end
            local curve = k.ease or opts.ease
            assert(not curve or type(curve) == "function" or easing[curve], "unknown easing curve")
            if i > 1 then assert(finite(k.duration or 1) > 0, "invalid segment duration") end
        end
        if type(opts.collision) == "number" then assert(finite(opts.collision) >= 0) end
        local index, elapsed = 2, 0
        return run(function(dt, handle)
            elapsed = elapsed + dt
            while elapsed > (points[index].duration or 1) and index < #points do
                elapsed = elapsed - (points[index].duration or 1)
                index = index + 1
            end
            local a, b = points[index - 1], points[index]
            local t = math.min(1, elapsed / (b.duration or 1))
            local finished = t == 1 and index == #points
            local ease = b.ease or opts.ease or (opts.smooth == false and "linear" or "smooth")
            if not finished then t = finite((easing[ease] or ease)(t)) end
            local p = sample(points, index, "position", t, opts.spline)
            local target = sample(points, index, "target", t, opts.spline)
            if not p or not target then
                handle:disconnect()
                return
            end
            p = avoid(p, target, opts.collision)
            applyPose(p.x, p.y, p.z, target.x, target.y, target.z, api.math.lerp(a.fov or 1, b.fov or 1, t))
            if finished then
                if opts.hold then
                    handle.sub:disconnect()
                else
                    handle:disconnect()
                end
                if opts.on_complete then opts.on_complete() end
            end
        end)
    end
    function obm.camera.sequence(shots, onComplete)
        assert(#shots > 0, "empty sequence")
        local seq, i = {}, 0
        function seq:disconnect()
            self.stopped = true
            return self.path:disconnect()
        end
        local function advance()
            i = i + 1
            if seq.stopped then return end
            local shot = shots[i]
            if not shot then
                if onComplete then onComplete() end
                return
            end
            local opts = copy(shot)
            opts.on_complete = function()
                if shot.on_complete then shot.on_complete() end
                advance()
            end
            seq.path = camera.path(shot.points, opts)
            if shot.on_start then shot.on_start() end
        end
        advance()
        return seq
    end
    function obm.camera.track(ref, offset, fov, collision)
        local shift = position(offset)
        assert(shift and shift:length() > 0, "expected camera offset")
        if fov then finite(fov) end
        return run(function()
            local p = position(ref)
            if not p then
                camera.stop()
                return
            end
            local eye = avoid(p + shift, p, collision)
            applyPose(eye.x, eye.y, eye.z, p.x, p.y, p.z, fov)
        end)
    end
    onReset(function()
        active = nil
    end)
end

do
    local audio = api.audio
    local groups, voices = {}, {}
    local function busGain(group)
        local gain = groups.master or 1
        if group ~= "master" then
            local prefix = ""
            for part in group:gmatch("[^.]+") do
                prefix = prefix == "" and part or prefix .. "." .. part
                gain = gain * (groups[prefix] or 1)
            end
        end
        return gain
    end
    local Voice = {}
    Voice.__index = Voice
    function Voice:time(seek)
        if voices[self.id] ~= self then return nil end
        return audio.playback(self.id, seek)
    end
    function Voice:fade(volume, seconds)
        if voices[self.id] ~= self then return false end
        local gain = finite(volume) * busGain(self.group)
        if not audio.emitter_gain(self.id, gain, seconds) then return false end
        self.volume = volume
        return true
    end
    function Voice:stop(seconds)
        if voices[self.id] ~= self then return false end
        return audio.stop_emitter(self.id, seconds)
    end
    function obm.audio.group(name, volume, seconds)
        groups[name] = finite(volume)
        for _, voice in pairs(voices) do
            if name == "master" or voice.group == name or voice.group:sub(1, #name + 1) == name .. "." then
                voice:fade(voice.volume, seconds)
            end
        end
    end
    local play, spatial, stream = audio.play, audio.play_3d, audio.stream
    local emitters, aliases, fading = {}, {}, {}
    local playing, detach, stop = audio.playing, audio.detach, audio.stop_emitter
    -- Give every environment its own native names, including while staging a
    -- replacement. A returned native name remains usable from any mod.
    for _, method in ipairs({ "playback", "playing", "attach", "detach", "emitter_gain" }) do
        local fn = audio[method]
        audio[method] = function(id, ...)
            return fn(emitters[id] or id, ...)
        end
    end
    local completion
    local function forget(id)
        local alias = aliases[id]
        if not alias then return end
        local voice = voices[id]
        aliases[id], emitters[alias], voices[id] = nil, nil, nil
        detach(id)
        return voice
    end
    function obm.audio.stop_emitter(alias, seconds)
        local id = emitters[alias] or alias
        local ok = stop(id, seconds)
        if ok then
            if seconds and seconds > 0 and playing(id) then fading[id] = true end
            forget(id)
        end
        return ok
    end
    local stopAll = audio.stop_all
    function obm.audio.stop_all()
        for id in pairs(aliases) do
            forget(id)
        end
        fading = {}
        return stopAll()
    end
    local function onComplete(id)
        fading[id] = nil
        if aliases[id] and not playing(id) then
            local voice = forget(id)
            if voice and voice.on_complete then voice.on_complete(voice) end
        end
    end
    local function emit(fn, args)
        local index = fn == stream and 4 or args.n
        local alias = args[index]
        shared.voice = (shared.voice or 0) + 1
        local id = emitters[alias] or ("@voice." .. shared.voice)
        args[index] = id
        if not fn(table.unpack(args, 1, args.n)) then return false end
        if not completion then completion = listen("audio_complete", onComplete) end
        emitters[alias or id], aliases[id] = id, alias or id
        return true, id
    end
    function obm.audio.stream(path, volume, loop, emitter)
        return emit(stream, table.pack(path, volume, loop, emitter))
    end
    function obm.audio.play(path, volume, loop, emitter)
        return emit(play, table.pack(path, volume, loop, emitter))
    end
    function obm.audio.play_3d(path, x, y, z, range, volume, loop, emitter)
        return emit(spatial, table.pack(path, x, y, z, range, volume, loop, emitter))
    end
    function obm.audio.start(path, opts)
        opts = opts or {}
        local volume, group = finite(opts.volume or 1), opts.group or "default"
        local gain = volume * busGain(group)
        local p = position(opts.position or opts.attach)
        local ok, id
        if opts.stream then
            if p then
                ok, id = emit(stream, table.pack(path, gain, opts.loop, nil, p.x, p.y, p.z, opts.range))
            else
                ok, id = audio.stream(path, gain, opts.loop)
            end
        elseif p then
            ok, id = audio.play_3d(path, p.x, p.y, p.z, opts.range, gain, opts.loop)
        else
            ok, id = audio.play(path, gain, opts.loop)
        end
        if not ok then return nil, "playback failed" end
        local voice =
            setmetatable({ id = id, group = group, volume = volume, on_complete = opts.on_complete }, Voice)
        voices[id] = voice
        if opts.attach then audio.attach(id, opts.attach) end
        return voice
    end
    function obm.audio.playlist(tracks, loop)
        assert(#tracks > 0, "empty playlist")
        for _, track in ipairs(tracks) do
            assert(type(track.path) == "string", "missing track path")
            if track.seconds then assert(finite(track.seconds) > 0, "invalid track length") end
        end
        local list = {}
        function list:stop()
            if self.task then
                task.cancel(self.task)
                self.task = nil
            end
            if self.voice then self.voice:stop() end
        end
        list.task = task.run(function()
            repeat
                for _, track in ipairs(tracks) do
                    list.voice = audio.start(track.path, track)
                    local duration = track.seconds
                    if not duration and list.voice then
                        local _, length = list.voice:time()
                        duration = length
                    end
                    task.wait_real(duration or 0)
                    if list.voice then list.voice:stop(track.fade) end
                end
            until not loop
            list.task = nil
        end)
        return list
    end
    onReset(function()
        for id in pairs(fading) do
            stop(id)
        end
        fading = {}
        for _, id in pairs(emitters) do
            detach(id)
            stop(id)
        end
        voices, emitters, aliases, groups, completion = {}, {}, {}, {}, nil
    end)
end

do
    local hud = api.hud
    obm.effects = {}
    local function effect(seconds, fn, event)
        assert(finite(seconds) > 0, "expected a positive lifetime")
        local elapsed = 0
        local sub
        sub = listen(event or "hud_draw", function()
            elapsed = elapsed + api.time.real_dt()
            fn(math.min(1, elapsed / seconds), elapsed)
            if elapsed >= seconds then sub:disconnect() end
        end)
        return sub
    end
    function obm.effects.fade(seconds, from, to, color)
        return effect(seconds, function(t)
            local size = hud.size()
            hud.rect(0, 0, size.w, size.h, color or 0, api.math.lerp(from, to, t))
        end)
    end
    function obm.effects.decal(image, p, size, seconds, normal)
        if not normal and type(p) == "table" and p.nx then normal = vec(p.nx, p.ny, p.nz) end
        p = assert(position(p), "missing decal position")
        if normal then
            local n = position(normal)
            assert(n:length() > 0 and finite(size) > 0, "invalid decal")
            n = n:normalized()
            p = p + n * 0.25
            local across = n:cross(math.abs(n.y) < 0.9 and vec(0, 1, 0) or vec(1, 0, 0)):normalized()
            local v = n:cross(across) * (size / 2)
            local u = across * (size / 2)
            p = p + n * 0.1
            local a, b, c, d = p - u - v, p + u - v, p + u + v, p - u + v
            return effect(seconds, function(t)
                hud.surface(image.id, a.x, a.y, a.z, b.x, b.y, b.z, c.x, c.y, c.z, d.x, d.y, d.z, 1 - t)
            end, "frame")
        end
        return effect(seconds, function(t)
            local x, y, visible = hud.world_to_screen(p.x, p.y, p.z)
            if visible then hud.image(image.id, x - size / 2, y - size / 2, size, size, 1 - t) end
        end)
    end
    function obm.effects.particles(origin, velocities, opts)
        opts = opts or {}
        local start = position(origin)
        local draw = hud.burst(start.x, start.y, start.z, velocities, opts.size, opts.gravity, opts.color)
        return effect(opts.lifetime or 1, function(t, elapsed)
            draw(elapsed, 1 - t)
        end)
    end
    function obm.effects.emitter(origin, velocities, opts)
        opts = opts or {}
        local start = assert(position(origin), "missing emitter position")
        local cycle = finite(opts.lifetime or 1)
        assert(cycle > 0, "invalid particle lifetime")
        local draw = hud.burst(start.x, start.y, start.z, velocities, opts.size, opts.gravity, opts.color)
        local elapsed = 0
        local sub
        sub = listen("hud_draw", function()
            elapsed = elapsed + api.time.real_dt()
            if opts.duration and elapsed >= opts.duration then
                sub:disconnect()
                return
            end
            draw(elapsed, 1, cycle)
        end)
        return sub
    end
    function obm.effects.environment(opts)
        if opts.weather then api.fx.set_weather(opts.weather, opts.intensity or 1) end
        if opts.light then api.lights.set_global(table.unpack(opts.light)) end
        if opts.grade then api.atmosphere.set(opts.grade) end
    end
    function obm.ui.row(items)
        for i, fn in ipairs(items) do
            if i > 1 then api.ui.same_line() end
            fn()
        end
    end
    function obm.ui.navigate(index, count, columns)
        if count <= 0 then return nil, false end
        local pressed = api.input.pad_pressed
        local stride = columns or 1
        assert(math.type(stride) == "integer" and stride > 0, "invalid column count")
        local step = pressed("dpdown") and stride
            or pressed("dpup") and -stride
            or pressed("dpright") and 1
            or pressed("dpleft") and -1
            or 0
        return (index + step - 1) % count + 1, pressed("south")
    end
end
