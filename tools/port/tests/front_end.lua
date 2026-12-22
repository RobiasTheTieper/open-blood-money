-- The game's own briefing, results and newspaper in a standalone level. Export the
-- scripted example and run this six times, since every part is a scene of its own:
--   python tools/port/level.py run <level> --briefing --lua tools/port/tests/front_end.lua (x6)
FRONT_RUN = (FRONT_RUN or 0) + 1
local env, level, mission

local function check(what, ok)
    if not ok then error("run " .. FRONT_RUN .. ": " .. what, 2) end
end
local function wait(seconds)
    local stop = obm.time.now() + seconds
    obm.dev.wait_until(function() return obm.time.now() >= stop end, 100000)
end
local function at(scene)
    check("the scene " .. scene, obm.dev.wait_until(function()
        return obm.scene.name():lower() == scene:lower() and not obm.scene.loading()
    end, 6000))
    wait(1)
    -- Every scene runs the level's Lua anew. There is a mission in the level itself only.
    env = obm.dev.env("openblood.scripted_level")
    if scene == "OBM_Main" then
        level = env.require("story").level
        mission = level.mission()
    end
end
local function button(name)
    for _, b in ipairs((obm.menu.current() or { buttons = {} }).buttons) do
        if b.label:find(name, 1, true) then return b.label end
    end
end
local function choose(name)
    local label = button(name)
    check("a button " .. name, label and obm.menu.select(label))
    wait(.6)
end
local function picture(name)
    obm.dev.screenshot(name, true)
    wait(.3) -- It is taken with the next frame.
end
local function window(name)
    local menu = obm.menu.current()
    check("the window " .. name .. ", not " .. tostring(menu and menu.window), menu and menu.window == name)
end

if FRONT_RUN == 1 then
    at("OBM_Premission")
    window("BriefingStandalone")
    check("no drawn page", not env.obm.mission.screen_open())
    picture("briefing.png")
    choose("OBJECTIVES")
    window("ObjectiveDetailsStandalone")
    picture("target.png")
    obm.menu.back()
    wait(.6)
    choose("REPLAY MISSION BRIEFING")
    picture("words.png")
    obm.menu.back()
    wait(.6)
    window("BriefingStandalone")
    check("a way back", button("BACK"))
    choose("SELECT WEAPONS")
    local start = button("START MISSION")
    check("the loadout", start)
    obm.menu.select(start)
    return "briefing"
elseif FRONT_RUN == 2 then
    at("OBM_Main")
    check("the mission starts at once", mission and mission.started and not env.obm.mission.screen_open() and not obm.time.is_paused())
    obm.dev.press("select", 3)
    wait(1)
    window("MissionBriefing")
    obm.menu.back()
    wait(.6)
    mission:fail("The guard raised the alarm.")
    check("the mission fails", obm.dev.wait_until(function() return obm.scene.menu_open() end, 1200))
    window("MissionFailedMenu")
    wait(1)
    picture("failed.png")
    choose("RESTART")
    obm.menu.select("YES")
    return "the level, its briefing and a failure"
elseif FRONT_RUN == 3 then
    at("OBM_Main")
    check("the mission restarts", mission.state == "active" and not mission.targets[1].dead)
    obm.api.Zhm3Actor__Die(level.actor("Manager"))
    check("the target is down", obm.dev.wait_until(function() return mission.targets[1].dead end, 300))
    local x, y, z = obm.world.get_pos(env.obm.mission.object("Exit"))
    obm.world.set_pos(obm.player.get().ref, x, y, z + 60, 180)
    wait(1)
    local action = obm.player.actions()[1]
    check("the exit offers the escape", action and action.text == "ESCAPE")
    obm.player.do_action(action.index)
    return "restart, exit"
elseif FRONT_RUN == 4 then
    at("OBM_postmission")
    window("LevelPerformance")
    -- 75,000 to begin with, and what the campaign pays for a target.
    local money = obm.player.give_money(0)
    check("the target pays: " .. money, money >= 275000)
    picture("results1.png")
    choose("CONTINUE")
    window("LevelPerformance2")
    picture("results2.png")
    choose("CONTINUE")
    window("MissionBreakdown")
    picture("results3.png")
    obm.menu.select("CONTINUE")
    return "results"
elseif FRONT_RUN == 5 then
    at("OBM_News")
    wait(3)
    picture("newspaper.png")
    return "newspaper"
end
at("OBM_News")
obm.dev.press("Return", 3)
return "back to the launcher"
