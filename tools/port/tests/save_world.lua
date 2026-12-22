-- Run twice on save_world.py: the first run uses everything, saves, changes it
-- all and loads the save. The second compares the mission with the save.
local env
local function wait(seconds)
    local stop = obm.time.now() + seconds
    obm.dev.wait_until(function() return obm.time.now() >= stop end, 100000)
end
local function goto_(x, z, yaw)
    obm.world.set_pos(obm.player.get().ref, x, 0, z, yaw or 0)
    wait(.6)
end
local function use(x, z)
    goto_(x, z)
    obm.dev.press("E", 6)
    wait(.6)
end

local function state()
    local save, level = env.SAVE, env.SAVE.level
    local m, s = level.mission(), save.state()
    s.time, s.starts, s.early, s.late, s.timed = m.time, m.counters.starts, m.counters.early, m.counters.late, m.counters.timed
    s.waiting = m.data.tasks[1] and m.data.tasks[1].left
    s.papers, s.exits, s.note = m.objectives_done[2] == true, m.exits_shown, save.note
    s.killed = m.targets[1].dead
    s.coins, s.clothes = 0, 0
    for _, item in ipairs(obm.world.items()) do
        if item.name == "Item_Coin_01" and math.abs(item.x) + math.abs(item.z) > 1 then s.coins = s.coins + 1 end
    end
    for _, person in ipairs(obm.world.actors()) do
        if person.name:find("Night_Guard") then s.guard_x, s.guard_z = person.x, person.z end
    end
    s.x, s.z = obm.player.get().x, obm.player.get().z
    return s
end

local function show(name, s)
    local keys, parts = {}, {}
    for key in pairs(s) do keys[#keys+1] = key end
    table.sort(keys)
    for _, key in ipairs(keys) do
        parts[#parts+1] = key .. "=" .. (math.type(s[key]) == "float" and ("%.2f"):format(s[key]) or tostring(s[key]))
    end
    obm.log.info(name .. " " .. table.concat(parts, " "))
end

SAVE_RUN = (SAVE_RUN or 0) + 1
if SAVE_RUN == 1 then
    env = obm.dev.env("openblood.save_test")
    local level = env.SAVE.level
    wait(2.5)
    use(240, 60)     -- the light switch, once
    use(60, 420)     -- the bell
    use(60, 420)
    goto_(300, 120)  -- the papers
    obm.api.Zhm3Actor__Die(level.actor("Manager"))
    wait(2)
    obm.world.set_pos(level.actor("Manager"), 500, 0, 300, 0)
    use(500, 180)    -- the crate, for the body
    level.door("Office_Door", "open")
    level.signal("ready")
    level.routine("Night_Guard", {
        {kind = "wait", seconds = .5}, {kind = "await", key = "never"}, {kind = "wait", seconds = 1},
    })
    env.SAVE.note = "saved"
    wait(1)
    use(300, -550)   -- the lift, saved on its way up
    SAVED = state()
    show("saved ", SAVED)
    assert(obm.save.quick_save(), "cannot save here")
    wait(.5)
    env.SAVE.note = "changed"
    level.signal("ready")
    level.door("Office_Door", "close")
    use(60, 420)
    wait(1)
    show("change", state())
    assert(obm.save.quick_load(), "cannot load")
    return "saved and loading"
end

obm.dev.wait_until(function() return obm.scene.loading() end, 2000)
obm.dev.wait_until(function() return not obm.scene.loading() and obm.player.get() end, 40000)
env = obm.dev.env("openblood.save_test")
obm.dev.wait_until(function() return env.SAVE.loads == 1 end, 2000)
local now = state()
show("loaded", now)
for _, key in ipairs {"signals", "lamp", "used", "presses", "bodies", "floor", "starts", "early", "late", "timed", "papers", "exits", "note", "killed", "coins", "riding", "guard", "step"} do
    assert(now[key] == SAVED[key], ("%s is %s and was saved as %s"):format(key, tostring(now[key]), tostring(SAVED[key])))
end
assert(SAVED.used and SAVED.lamp and SAVED.presses == 2 and SAVED.papers and SAVED.killed and SAVED.exits and
    SAVED.bodies == 1 and SAVED.riding and SAVED.guard == "routine" and SAVED.step == 2, "the test did not use everything before the save")
assert(env.SAVE.door == true, "the door is not open")
for _, key in ipairs {"time", "clock", "elapsed"} do
    assert(now[key] >= SAVED[key] and now[key] < SAVED[key] + 1, key .. " did not go on from the save")
end
assert(now.waiting <= SAVED.waiting and now.waiting > SAVED.waiting - 1, "the event chain did not go on")
assert((now.x - SAVED.x)^2 + (now.z - SAVED.z)^2 < 100, "47 is somewhere else")
obm.dev.wait_until(function() return state().late == 1 and state().floor == 2 end, 20000)
show("after ", state())
assert(math.abs(obm.player.get().y - 120) < 15, "the lift left 47 behind")
assert(state().starts == 1 and state().early == 1 and state().late == 1, "the event chain ran twice")
local x, _, z = obm.world.get_pos(env.obm.mission.object("Exit_Side_Gate"))
goto_(x + 210, z)
assert(#obm.player.actions() == 0, "the exit reaches too far")
goto_(x + 170, z)
assert(#obm.player.actions() == 1, "the exit does not offer the escape")
use(x + 60, z)
assert(env.SAVE.exit == "Exit_Side_Gate" and env.SAVE.level.mission().state == "complete", "47 did not leave by the side gate")
return "saves keep the mission"
