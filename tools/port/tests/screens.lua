-- The briefing, the objectives and the results of a mission. Export the scripted
-- example and run this four times, since three of the choices load the scene again:
--   python tools/port/level.py run <level> --briefing --lua tools/port/tests/screens.lua (x4)
SCREENS_RUN = (SCREENS_RUN or 0) + 1
local env = obm.dev.env("openblood.scripted_level")
local level = env.require("story").level
local screens, mission = env.obm.mission, level.mission() -- nil until the mission starts

local function wait(seconds)
    local stop = obm.time.now() + seconds
    obm.dev.wait_until(function() return obm.time.now() >= stop end, 100000)
end
local function press(key)
    obm.dev.press(key, 3)
    wait(1)
end
local function check(what, ok)
    if not ok then error("run " .. SCREENS_RUN .. ": " .. what, 2) end
end
local function shown(seconds)
    local stop = obm.time.now() + seconds
    obm.dev.wait_until(function() return screens.screen_open() or obm.time.now() >= stop end, 100000)
    wait(.6)
    return screens.screen_open()
end

if SCREENS_RUN == 1 then
    check("the briefing opens", shown(3))
    wait(1.5)
    check("the game stands still", obm.time.is_paused() and not mission)
    local time = obm.mission.game_time()
    press("Return")
    check("the second page", screens.screen_open())
    press("Escape")
    check("the game's menu opens", obm.scene.menu_open())
    press("Tab")
    check("the menu keeps the keys", screens.screen_open())
    press("Escape")
    check("the briefing goes on", screens.screen_open() and not obm.scene.menu_open() and obm.time.is_paused())
    check("the clock stands still", obm.mission.game_time() - time < .1)
    press("Return")
    mission = level.mission()
    check("the mission starts", mission and not screens.screen_open() and mission.started and not obm.time.is_paused())
    press("select")
    check("the Briefing button shows it again", screens.screen_open())
    press("Tab")
    check("Tab closes it", not screens.screen_open() and mission.state == "active")

    obm.save.quick_save()
    wait(1.5)
    check("the quick save is the last save", (obm.save.last() or {}).slot == "quick")
    -- A long fall. Escape skips the game's own scene of 47's death.
    local player = obm.world.player()
    obm.world.set_pos(player.ref, player.x + 100, player.y + 1800, player.z)
    obm.dev.wait_until(function() return not obm.world.player().alive end, 1500)
    wait(1)
    press("Escape")
    check("the mission fails", mission.state == "failed")
    check("the results open", shown(4))
    press("Return") -- Load last save.
    return "briefing, menu, objectives, death"
elseif SCREENS_RUN == 2 then
    wait(1)
    check("the save is loaded, without a briefing", mission.state == "active" and mission.started and not screens.screen_open())
    check("47 is alive", obm.world.player().alive)
    mission:fail("The guard raised the alarm.")
    check("the results open", shown(5))
    press("D")
    press("Return") -- Restart.
    return "load, failure"
elseif SCREENS_RUN == 3 then
    wait(1)
    check("the mission restarts, without a briefing", mission.state == "active" and mission.started and not screens.screen_open())
    obm.api.Zhm3Actor__Die(level.actor("Manager"))
    wait(1.5)
    check("the target is down", mission.targets[1].dead)
    local me, x, y, z = obm.player.get().ref, obm.world.get_pos(screens.object("Exit"))
    obm.world.set_pos(me, x, y, z + 90, 180)
    wait(1)
    obm.world.set_pos(me, x, y, z + 60)
    wait(1)
    local _, _, there = obm.world.get_pos(me)
    check("47 can be moved by less than a metre", math.abs(there - z - 60) < 2)
    local action = obm.player.actions()[1]
    check("the exit offers the escape", action and action.text == "ESCAPE")
    press("E")
    check("the results open", shown(5))
    press("Return") -- The newspaper, then the results.
    check("the results follow the newspaper", screens.screen_open())
    press("D")
    press("Return") -- Play again.
    return "restart, newspaper, results"
end
wait(1.5)
check("the mission starts over", mission.state == "active" and not mission.targets[1].dead)
return "play again"
