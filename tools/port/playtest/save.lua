-- Saves the mission, SAVES times a second apart, and loads it; loaded.lua looks
-- at what came back.
if not obm.dev.status().gameplay or (obm.player.state() or {}).dead then return "the mission is over" end
play.speed(1)
play.wait(.5)
for _ = 2, SAVES or 1 do
  if not play.check(play.wait_until(obm.save.can_quick_save, 10), "the game does not allow a save") then play.done() end
  obm.save.quick_save()
  play.wait(1)
end
local people = {}
for _, a in ipairs(obm.world.actors()) do people[a.name] = a.alive end
SAVED = { at = { play.here() }, people = people, time = play.time() }
if not play.check(play.wait_until(obm.save.can_quick_save, 10), "the game does not allow a save") then play.done() end
play.log("save", obm.save.quick_save())
play.wait(1.5)
obm.save.quick_load()
