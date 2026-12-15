R"OBM(
-- One scheduler per mod. The public ticket stays readable after the job ends.
local I = {}
obm.interactions = I
local objects, jobs = {}, {}
local listening = false
local phases = {"enter", "idle", "exit"}

local function number(v, default, min, max)
    if v == nil then return default end
    assert(type(v) == "number" and v >= min and v <= max, "invalid interaction parameter")
    return v
end

local function position(o)
    if type(o.approach) == "string" then
        local ref = obm.world.ref(o.approach)
        if ref then return obm.world.get_pos(ref) end
    else
        return o.approach.x, o.approach.y, o.approach.z
    end
end

local function release(job)
    if job.clip then
        obm.ai.release(job.actor, job.clip)
        job.clip = nil
    end
end

local function finish(job, reason)
    local o = job.object
    release(job)
    if job.reserved then
        o.users = o.users - 1
    else
        for i, queued in ipairs(o.queue) do
            if queued == job then table.remove(o.queue, i) break end
        end
    end
    jobs[job.actor] = nil
    local t = job.ticket
    t.phase, t.done, t.reason = reason and "cancelled" or "done", true, reason
end

local function cancel(job, reason)
    -- Avoid stopping an unrelated route that has taken over the actor.
    if job.walking then
        local s = obm.ai.state(job.actor)
        if s and s.moving and s.dest_x and (s.dest_x-job.walkX)^2 + (s.dest_z-job.walkZ)^2 < 30^2 then
            obm.ai.stop(job.actor)
        end
    end
    finish(job, reason)
end

local function walk(job, x, y, z, run)
    job.walkX, job.walkZ = x, z
    job.walking = obm.ai.go_to(job.actor, x, y, z, run)
end

local function advance(job)
    release(job)
    repeat
        job.index = job.index + 1
        local phase = phases[job.index]
        if not phase then
            -- The pathfinder keeps a reservation at the last destination.
            -- Vacate the approach before handing it to the next visitor.
            if job.object.exclusive and #job.object.queue > 0 then
                local yaw = math.rad(job.object.yaw)
                walk(job, job.backX or job.x-130*math.sin(yaw), job.backY or job.y,
                    job.backZ or job.z-130*math.cos(yaw), false)
                if job.walking then
                    job.ticket.phase, job.leaving = "leaving", 5
                    return
                end
            end
            return finish(job)
        end
        local clip = job.object[phase]
        if clip then
            local info = job.clips[phase]
            local ok, err = obm.ai.play_anim(job.actor, clip, {
                upper_body=info.upper_body, lock=true, anchor=true, loop=phase=="idle"
            })
            if not ok then
                obm.warn(job.ticket.id .. ": " .. tostring(err))
                return finish(job, err or "animation failed")
            end
            job.clip = clip
            job.remaining = info.duration
        end
        if phase == "idle" then job.remaining = job.duration end
        job.ticket.phase = phase
    until clip or phase == "idle"
end

local function update(job, dt)
    local actor, o = job.actor, job.object
    local s = obm.ai.state(actor)
    if not s or s.state ~= "awake" then return finish(job, "unavailable") end
    if job.interrupt and (s.routine_ready == false or s.scared or s.searching or (s.awareness or 0) >= 30) then
        return cancel(job, "interrupted")
    end
    if job.leaving then
        job.leaving = job.leaving - dt
        if not s.moving or job.leaving <= 0 then finish(job) end
        return
    end
    if job.index > 0 then
        job.remaining = job.remaining - dt
        if job.remaining <= 0 then advance(job) end
        return
    end
    job.timeout = job.timeout - dt
    if job.timeout <= 0 then return cancel(job, "timeout") end
    if not job.reserved then
        if o.queue[1] ~= job or (o.exclusive and o.users > 0) then return end
        table.remove(o.queue, 1)
        o.users = o.users + 1
        job.reserved, job.ticket.phase = true, "approach"
    end
    local x,y,z = obm.world.get_pos(actor)
    if not x then return finish(job, "unavailable") end
    local dist = (x-job.x)^2 + (z-job.z)^2
    if dist >= 130^2 and dist <= 180^2 then
        job.backX, job.backY, job.backZ = x, y, z
    end
    if math.abs(y-job.y) <= 35 and dist <= o.radius^2 then
        if s.moving then obm.ai.stop(actor) return end
        job.walking = false
        if o.align then obm.world.set_pos(actor, job.x,job.y,job.z) end
        obm.world.set_yaw(actor, o.yaw)
        advance(job)
    elseif not s.moving then
        job.retry = job.retry - dt
        if job.retry <= 0 then
            walk(job, job.x, job.y, job.z, job.run)
            job.retry = 1
        end
    end
end

local function frame(dt)
    if dt <= 0 or not next(jobs) or obm.scene.menu_open() then return end
    for _, job in pairs(jobs) do update(job, dt) end
end

local function reset()
    for _, job in pairs(jobs) do cancel(job, "reset") end
    objects = {}
    obm.off("frame", frame)
    obm.off("scene_unload", reset)
    obm.off("shutdown", reset)
    listening = false
end

function I.define(id, spec)
    assert(type(id) == "string" and id ~= "" and type(spec) == "table", "expected an interaction ID and table")
    local old = objects[id]
    assert(not old or (old.users == 0 and #old.queue == 0), "interaction in use: " .. id)
    local a = spec.approach
    if type(a) == "table" then
        local pos = {}
        for _, k in ipairs({"x","y","z"}) do
            pos[k] = assert(number(a[k], nil, -1e8, 1e8), "missing approach coordinate " .. k)
        end
        a = pos
    else
        assert(type(a) == "string" and a ~= "", "expected approach coordinates or a marker name")
    end
    local o = {approach=a, yaw=number(spec.yaw, 0, -3600, 3600),
        radius=number(spec.radius, 20, 1, 150), duration=number(spec.duration, 5, 0, 86400),
        exclusive=spec.exclusive ~= false, enabled=spec.enabled ~= false, align=spec.align ~= false,
        users=0, queue={}}
    for _, phase in ipairs(phases) do
        local name = spec[phase]
        if name and name ~= "" then
            assert(type(name) == "string", "expected animation name for " .. phase)
            o[phase] = name
        end
    end
    if not listening then
        obm.on("frame", frame)
        obm.on("scene_unload", reset)
        obm.on("shutdown", reset)
        listening = true
    end
    objects[id] = o
end

function I.use(actor, id, opts)
    local o = objects[id]
    if not o then return nil, "unknown interaction" end
    if not o.enabled then return nil, "disabled" end
    if jobs[actor] then return nil, "actor busy" end
    local s = obm.ai.state(actor)
    if not s or s.state ~= "awake" then return nil, "unavailable" end
    if s.locked then return nil, "actor busy" end
    opts = opts or {}
    if opts.wait == false and o.exclusive and (o.users > 0 or #o.queue > 0) then return nil, "occupied" end
    local x,y,z = position(o)
    if not x then return nil, "missing approach marker" end
    local clips = {}
    for _, phase in ipairs(phases) do
        local name = o[phase]
        if name then
            clips[phase] = obm.ai.anim_info(actor, name)
            if not clips[phase] then return nil, "missing animation " .. name end
        end
    end
    local ticket = {id=id, phase="queued", done=false}
    local job = {actor=actor, object=o, ticket=ticket, x=x,y=y,z=z, clips=clips, retry=0, index=0,
        duration=number(opts.duration, o.duration, 0, 86400), timeout=number(opts.timeout, 45, 0.1, 86400),
        run=opts.run, interrupt=opts.interrupt ~= false}
    jobs[actor] = job
    o.queue[#o.queue+1] = job
    return ticket
end

function I.current(actor)
    return jobs[actor] and jobs[actor].ticket
end

function I.cancel(actor)
    local job = jobs[actor]
    if not job then return false end
    cancel(job, "cancelled")
    return true
end

function I.status(id)
    local o = objects[id]
    if not o then return nil end
    return {enabled=o.enabled, users=o.users, waiting=#o.queue, exclusive=o.exclusive,
        available=o.enabled and (not o.exclusive or (o.users==0 and #o.queue==0))}
end

function I.set_enabled(id, enabled)
    local o = objects[id]
    if not o then return false end
    o.enabled = not not enabled
    if not o.enabled then
        for _, job in pairs(jobs) do
            if job.object == o then cancel(job, "disabled") end
        end
    end
    return true
end
)OBM"
