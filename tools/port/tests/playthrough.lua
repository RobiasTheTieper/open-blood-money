-- Plays the level of save_world.py the way a player does: 47 is put next to
-- things, and everything else happens through his own actions and weapon.
local env = obm.dev.env("openblood.save_test")
local level, mission = env.SAVE.level, env.SAVE.level.mission()
local me = obm.player.get().ref
local function wait(seconds)
    local stop = obm.time.now() + seconds
    obm.dev.wait_until(function() return obm.time.now() >= stop end, 100000)
end
local function go(x, z, tx, tz)
    obm.world.set_pos(me, x, 0, z, tx and math.deg(math.atan(tx - x, tz - z)))
    wait(1)
end
local function act(wanted)
    local seen = {}
    for _, action in ipairs(obm.player.actions()) do
        seen[#seen+1] = action.text
        if action.text:find(wanted, 1, true) then
            assert(obm.player.do_action(action.index))
            wait(2.5)
            return
        end
    end
    error("no " .. wanted .. " here, only: " .. table.concat(seen, ", "))
end

wait(1)
-- As the Blender exporter places a pickup.
obm.world.spawn_item("Gun_HKusp_01", 100, 0, 200, 0)
go(100, 170, 100, 200)
act("PISTOL")
local gun
for _, item in ipairs(obm.player.inventory()) do
    if item.name:find("Gun_HKusp") then gun = item.ref end
end
assert(gun, "47 did not pick the pistol up")
assert(obm.player.equip(gun))
wait(1.5)

local manager = level.actor("Manager")
local x, _, z = obm.world.get_pos(manager)
go(x - 150, z, x, z)
for _ = 1, 6 do
    if mission.targets[1].dead then break end
    obm.player.aim_at(manager)
    wait(.3)
    obm.player.fire()
    wait(.6)
end
assert(mission.targets[1].dead, "six shots did not kill the target")
obm.dev.screenshot("shot.png", true)

go(530, 160, 530, 120)
act("SUIT WORKER")
assert(obm.dev.wait_until(function() return obm.player.outfit().name:find("DrugLabWorker", 1, true) end), "47 did not change")
wait(2)
obm.dev.screenshot("clothes.png", true)

go(300, 60, 300, 120) -- the papers, which the exit needs
local ex, _, ez = obm.world.get_pos(obm.dev.env("openblood.save_test").obm.mission.object("Exit_Side_Gate"))
go(ex + 60, ez, ex, ez)
act("ESCAPE")
assert(mission.state == "complete" and env.SAVE.exit == "Exit_Side_Gate", "the mission did not end")
return "armed, shot the target, changed and left"
