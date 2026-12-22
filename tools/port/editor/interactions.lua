-- Shared by the generated prompts, mission triggers and object text blocks.
local panels, switches, journeys, hooks, movers = {}, {}, {}, {}, {}
local arrivals = {}
local function used(item, player, action)
    if not onUse[item.id] then return true end
    hooks[item.id] = hooks[item.id] or {}
    return onUse[item.id](item, player, action, hooks[item.id]) ~= false
end

-- What a save can hold of the table a script was given: no functions and such.
local function plain(value, depth)
    local kind = type(value)
    depth = depth or 0
    if depth > 16 then return nil end
    if kind ~= "table" then return (kind == "number" or kind == "string" or kind == "boolean") and value or nil end
    local result, dense = {}, true
    for i in ipairs(value) do result[i] = plain(value[i], depth+1) end
    for key in pairs(value) do dense = dense and math.type(key) == "integer" and key >= 1 and key <= #value end
    if dense then return result end
    result = {}
    for key, item in pairs(value) do result[tostring(key)] = plain(item, depth+1) end
    return result
end

local offsets, editing, nextEdit = {}, {}, 0

local function movePanel(id, x, y, z)
    local refs = movers[id]
    if not refs then
        refs = {}
        for i = 1, 2048 do
            local ref = obm.world.ref("Panel_" .. id .. "_" .. i)
            if not ref or ref == 0 then break end
            refs[i] = ref
        end
        movers[id] = refs
        if #refs == 0 then obm.log("No moving mesh for " .. id) end
    end
    local offset = offsets[id]
    if offset then
        offset.travel = {x, y, z}
        x, y, z = x+offset[1], y+offset[2], z+offset[3]
    end
    for _, ref in ipairs(refs) do obm.world.set_pos(ref, x, y, z) end
end

local function resetInteractions()
    panels, switches, journeys, hooks, movers = {}, {}, {}, {}, {}
    offsets, editing, nextEdit = {}, {}, 0
    if editorSandbox.anchors then
        for _, name in ipairs({"panels","switches","containers","elevators","devices","cameras","climbables","accidents","disguises"}) do
            for _, item in ipairs(editorSandbox[name]) do
                local base = editorSandbox.anchors[item.id]
                local ref = base and obm.world.ref("Edit_"..item.id)
                if ref and ref ~= 0 then
                    editing[item.id] = {ref=ref, item=item, base=base}
                end
            end
        end
    end
    for _, p in ipairs(editorSandbox.panels) do
        panels[p.id] = {spec=p, locked=p.locked, opened=p.opened, f=p.opened and 1 or 0, timer=p.delay}
        -- An authored On Use hook may veto interaction before the door moves.
        if editorSandbox.nativeInteractions and (p.hinge or not onUse[p.id]) then
            local ref = obm.world.ref("Door_" .. p.id)
            local bind = p.hinge and obm.world.bind_hinged_door or obm.world.bind_sliding_door
            if ref and bind(ref, p.locked, p.opened, onUse[p.id] ~= nil, p.side) then
                panels[p.id].door = ref
            else
                obm.log("Cannot bind door " .. p.name)
            end
        end
    end
end

local function panelCommand(id, action, actor)
    local p = panels[id]
    if not p then return false end
    if action == "toggle" and not p.locked then action = p.opened and "close" or "open" end
    if p.door and not obm.world.set_door(p.door, action, actor) then return false end
    if action == "unlock" then p.locked = false
    elseif action == "lock" then p.locked, p.opened = true, false
    elseif action == "close" then p.opened = false
    elseif action == "open" then p.opened, p.locked = true, false
    else return false end
    p.timer = p.spec.delay
    return true
end

-- rider: 47 as he stands in the cab.
local function liftTravel(el, from, to, rider)
    if journeys[el.id] then return end
    local start, finish = el.floors[from], el.floors[to]
    journeys[el.id] = {el=el, from=start, to=finish, index=to, rider=rider and rider.ref, above=rider and math.max(rider.y-start, 0),
                       duration=math.max(.15, math.abs(finish-start)/math.max(el.speed, 1)), time=0}
end

-- In a live playtest world-space mesh vertices stay relative to the original
-- export. Keep the panel's own travel independent of the editor translation.
local function syncAnchors()
    for id, entry in pairs(editing) do
        local x,y,z = obm.world.get_pos(entry.ref)
        local item,base = entry.item,entry.base
        if x and (not offsets[id] or item.x ~= x or item.y ~= y or item.z ~= z) and not journeys[id] then
            local dx,dy,dz = x-base[1], y-base[2], z-base[3]
            local old = offsets[id]
            offsets[id] = {dx,dy,dz}
            if item.floors then
                for i,h in ipairs(item.floors) do item.floors[i] = h + y-item.y end
                movePanel(id:reverse(),dx,dy,dz)
            end
            item.x,item.y,item.z = x,y,z
            if item.hinge then
                -- Hinges have distinct world-space pivots. A live translation
                -- changes the pivots while the engine owns their rotations.
                for i = 1, 2048 do
                    local ref = obm.world.ref("Leaf_" .. id .. "_" .. i)
                    if not ref or ref == 0 then break end
                    local a,b,c = obm.world.get_pos(ref)
                    obm.world.set_pos(ref, a+dx-(old and old[1] or 0),
                        b+dy-(old and old[2] or 0), c+dz-(old and old[3] or 0))
                end
            elseif item.outfit then
                if item.bundle and old then obm.world.set_pos(item.bundle,x,y,z) end
            elseif old and old.travel then movePanel(id,table.unpack(old.travel))
            else movePanel(id,0,0,0) end
            if panels[id] then
                if panels[id].door then obm.world.set_pos(panels[id].door, x,y+item.height/2,z) end
                if not item.hinge then
                    local f = panels[id].f
                    local t = f*f*(3-2*f)
                    movePanel(id,item.delta[1]*t,item.delta[2]*t,item.delta[3]*t)
                end
            end
        end
    end
end

local function keepInteractions()
    local kept = {panels={}, used={}, hooks=plain(hooks), lifts={}}
    for id, p in pairs(panels) do
        kept.panels[id] = {locked=p.locked, opened=p.opened, auto=p.auto, timer=p.timer}
    end
    for id in pairs(switches) do kept.used[#kept.used+1] = id end
    for id, j in pairs(journeys) do
        kept.lifts[id] = {from=j.from, to=j.to, index=j.index, time=j.time, duration=j.duration, above=j.rider and j.above}
    end
    return kept
end

-- The game restores its own doors. The rest is ours: drawn panels, lift cabs,
-- used switches and what On Use scripts remember.
local function restoreInteractions(kept, player, floors)
    for id, was in pairs(kept.panels) do
        local p = panels[id]
        if p then
            p.locked, p.opened, p.auto, p.timer = was.locked, was.opened, was.auto, was.timer
            p.f = was.opened and 1 or 0
        end
    end
    for _, id in ipairs(kept.used) do switches[id] = true end
    hooks = kept.hooks
    for _, el in ipairs(editorSandbox.elevators) do
        local lift = kept.lifts[el.id]
        if lift then
            lift.el, lift.rider = el, lift.above and player.ref
            journeys[el.id] = lift
        elseif el.movingCab then
            movePanel(el.id, 0, (el.floors[floors[el.id]] or el.y)-el.y, 0)
        end
    end
end

local function updateInteractions(dt, player, floors)
    if editorSandbox.anchors then
        nextEdit = nextEdit-dt
        if nextEdit <= 0 then syncAnchors() nextEdit = .08 end
    end
    for id, p in pairs(panels) do
        local d = p.spec
        local dx, dy, dz = player.x-d.x, player.y-d.y, player.z-d.z
        local occupied = dx*dx+dz*dz < 95^2 and math.abs(dy) < 160
        local state = p.door and obm.world.door(p.door)
        if state then
            local opened = state.open or state.opening
            if opened ~= p.opened then p.timer, p.auto = d.delay, false end
            p.locked, p.opened = state.locked, opened
        end
        -- A closed door that people open by themselves needs nobody looked up.
        local closes = p.opened and (p.auto or d.delay > 0)
        if not p.locked and (closes or not (state and state.npc_path)) then
            for _, actor in ipairs(obm.world.actors_near(d.x, d.y, d.z, 145)) do
                local x,y,z = obm.world.get_pos(actor)
                local ai = obm.ai.state(actor)
                if x and math.abs(y-d.y) < 120 then
                    occupied = occupied or (x-d.x)^2+(z-d.z)^2 < 95^2
                    -- Native path actions handle actual crossings. Retain the
                    -- proximity fallback for scripted panels and older ports.
                    if not (state and state.npc_path) and ai and ai.moving and ai.dest_x and
                       (ai.dest_x-x)*(d.x-x)+(ai.dest_z-z)*(d.z-z) > 0 then
                        if not p.opened then p.auto = panelCommand(id, "open", actor) end
                        p.timer, occupied = math.max(d.delay, 1), true
                    end
                end
            end
        end
        if p.opened and (p.auto or d.delay > 0) and not occupied then
            p.timer = p.timer-dt
            if p.timer <= 0 then panelCommand(id, "close") p.auto = false end
        end
        local f = state and math.abs(state.openness) or
                  (p.opened and math.min(1, p.f+dt*2) or math.max(0, p.f-dt*2))
        if not d.hinge and (f ~= p.f or not movers[id]) then
            p.f = f
            local u = f*f*(3-2*f)
            movePanel(id, d.delta[1]*u, d.delta[2]*u, d.delta[3]*u)
        end
    end
    for _, el in ipairs(editorSandbox.elevators) do
        if el.movingCab and not movers[el.id] then movePanel(el.id, 0, 0, 0) end
    end
    for id, j in pairs(journeys) do
        j.time = j.time+dt
        local t = math.min(1, j.time/j.duration)
        local y = j.from+(j.to-j.from)*t*t*(3-2*t)
        if j.el.movingCab then movePanel(id, 0, y-j.el.y, 0) end
        if j.rider then
            local reach = math.max(j.el.width or 180, j.el.depth or 180)*.75
            if math.max(math.abs(player.x-j.el.x), math.abs(player.z-j.el.z)) > reach then j.rider = nil
            else obm.world.set_pos(j.rider, player.x, y+j.above, player.z) end
        end
        if t >= 1 then
            floors[id], journeys[id] = j.index, nil
            if arrivals[id] then arrivals[id](j.index, j.rider ~= nil)
            else obm.mission.say(j.el.name .. " arrived at floor " .. j.index, "info") end
        end
    end
end

local function offerInteractions(player, consider, floors)
    for id, p in pairs(panels) do
        local d = p.spec
        if not p.door or onUse[id] then
            local label = (p.locked and "Locked: " or p.opened and "Close " or "Open ") ..
                          d.name:gsub("%.%d%d%d$", ""):gsub("_", " ")
            consider("panel." .. id, label, d.x, d.y, d.z, function()
                if used(d, player, p.opened and "close" or "open") then panelCommand(id, "toggle") end
            end, 185, p.locked and -1 or 0)
        end
    end
    for _, s in ipairs(editorSandbox.switches) do
        if not switches[s.id] then
            -- Prompts are tested against the player's feet. A wall switch is
            -- normally placed at hand height.
            consider("switch." .. s.id, s.prompt, s.x, s.y-100, s.z, function()
                if not used(s, player, s.action) then return end
                local ok = s.action == "script"
                if s.action ~= "script" then
                    if s.role == "LIGHT" then
                        ok = setEditorLight(s.target, "light_toggle")
                    elseif s.role == "DOOR" then
                        ok = panelCommand(s.target, s.action == "unlock" and "open" or s.action)
                    elseif s.role == "ELEVATOR" then
                        for _, el in ipairs(editorSandbox.elevators) do
                            if el.id == s.target and not journeys[el.id] then
                                local closest = 1
                                for i, y in ipairs(el.floors) do
                                    if math.abs(y-player.y) < math.abs(el.floors[closest]-player.y) then closest = i end
                                end
                                liftTravel(el, floors[el.id] or 1, closest)
                                ok = true
                            end
                        end
                    end
                end
                if ok and s.once then switches[s.id] = true end
            end, 185)
        end
    end
end
