
-- What the custom Lua of this level builds on: the level's things by the names
-- they have in Blender. Hand it to a script of the mod with
-- require("story").start(level). See docs/modding/levels/mission-script.md.
local level = {}
do
    local function person(name)
        return obm.mission.actor(name) or error("the level has no person named " .. tostring(name), 3)
    end

    -- A door, switch, container, lift, camera or other gadget: id, name, x, y, z, yaw.
    function level.object(name)
        for _, kind in ipairs({"panels", "switches", "containers", "elevators", "devices", "cameras", "climbables",
                               "accidents", "disguises"}) do
            for _, item in ipairs(editorSandbox[kind]) do
                if item.name == name then return item end
            end
        end
        error("the level has no object named " .. tostring(name), 2)
    end

    -- fn(item, player, action, state) runs when 47 uses the object. Return false
    -- to keep it from doing anything. Call this while the script loads.
    function level.on_use(name, fn)
        local id = level.object(name).id
        local first = onUse[id]
        onUse[id] = function(...)
            if first and first(...) == false then return false end
            return fn(...)
        end
    end

    -- action: "open", "close", "toggle", "lock" or "unlock". Without one, the
    -- door's state: locked, opened and ref.
    function level.door(name, action, actor)
        local id = level.object(name).id
        if action then return panelCommand(id, action, actor) end
        local door = panels[id]
        return door and {ref = door.door, locked = door.locked, opened = door.opened}
    end

    -- Sends a lift to a floor, counted from 1. Without one: its floor, and
    -- whether it is moving.
    function level.lift(name, floor)
        local lift = level.object(name)
        if floor then
            if not lift.floors[floor] then error(name .. " has no floor " .. tostring(floor), 2) end
            liftTravel(lift, sbElevatorFloor[lift.id] or 1, floor)
        end
        return {floor = sbElevatorFloor[lift.id] or 1, moving = journeys[lift.id] ~= nil}
    end
    -- fn(floor, ridden) runs when the lift arrives, in place of the message:
    -- open the doors of that floor here. Call this while the script loads.
    function level.on_arrive(name, fn) arrivals[level.object(name).id] = fn end

    -- Switches a security camera off or on.
    function level.camera(name, on)
        local state = sbCamState[level.object(name).id]
        if state then state.disabled, state.seen = not on, 0 end
        return state ~= nil
    end

    -- A breakable window or other object: its ref and whether it is broken.
    -- action: "break".
    function level.pane(name, action)
        -- As the exporter writes the name.
        local clean = tostring(name):gsub("[^%w_]+", "_"):gsub("^_+", ""):gsub("_+$", "")
        local ref = obm.world.ref(clean) or error("the level has nothing breakable named " .. tostring(name), 2)
        if action == "break" then obm.scripts.send(ref, "Activate") end
        return {ref = ref, broken = not obm.world.object(ref).active}
    end

    -- Keeps something of your own in every save: save() returns it, and load(value)
    -- gets it back when that save is loaded, once the doors and people are in
    -- place. The mission's progress, doors, routines and signals keep themselves.
    -- Call this while the script loads. Values: numbers, strings, booleans and
    -- tables of them; people and objects by name.
    function level.keep(key, save, load) sbKeepers[key] = {save = save, load = load} end

    -- Adds to the mission what obm.mission.define takes: briefing, results,
    -- objectives, optional, targets, fail and on. Handlers in on join the level's
    -- own, and a target adds its fields to the scene's target of that name.
    -- Call this while the script loads.
    function level.define(fields)
        for key, value in pairs(fields) do
            if key == "on" then
                local events = editorContract.def.on
                for name, handler in pairs(value) do
                    local own = events[name]
                    -- One handler can be a function, a table of actions or a list of both.
                    if type(own) ~= "table" or own[1] == nil then own = {own} end
                    if type(handler) ~= "table" or handler[1] == nil then handler = {handler} end
                    events[name] = table.move(handler, 1, #handler, #own + 1, table.move(own, 1, #own, 1, {}))
                end
            elseif key == "optional" and editorContract.def.optional then
                for _, goal in ipairs(value) do table.insert(editorContract.def.optional, goal) end
            elseif key == "targets" and editorContract.def.targets then
                local targets = editorContract.def.targets
                for _, more in ipairs(value) do
                    if type(more) ~= "table" then more = {name = more} end
                    local at = #targets + 1
                    for i, own in ipairs(targets) do
                        if (type(own) == "table" and own.name or own) == more.name then at = i end
                    end
                    local target = type(targets[at]) == "table" and targets[at] or {}
                    for k, v in pairs(more) do target[k] = v end
                    targets[at] = target
                end
            elseif type(value) == "table" and type(editorContract.def[key]) == "table" and key ~= "briefing" then
                for k, v in pairs(value) do editorContract.def[key][k] = v end
            else
                editorContract.def[key] = value
            end
        end
        return editorContract
    end

    -- The mission that obm.mission.define returned, once it has started.
    function level.mission() return activeMission end
    function level.actor(name) return person(name) end

    -- Signals start the routines of people who wait for them.
    function level.signal(name) signals[name] = (signals[name] or 0) + 1 end
    function level.signals(name) return signals[name] or 0 end

    -- Gives a person something else to do: steps as the exporter writes them,
    -- such as {kind = "visit", x =, y =, z =, yaw =, radius = 60, seconds = 4, animation =}.
    function level.routine(name, steps, loop, interrupt)
        local actor = person(name)
        stopRoutine(actor)
        updates[actor] = routine(steps, loop, interrupt)
    end
    -- mode: "loop" or "return". Points: {x =, y =, z =, wait =}.
    function level.patrol(name, points, mode, run)
        local actor = person(name)
        stopRoutine(actor)
        updates[actor] = patrol(points, mode or "loop", run)
    end
    function level.stop(name) stopRoutine(person(name)) end
end
