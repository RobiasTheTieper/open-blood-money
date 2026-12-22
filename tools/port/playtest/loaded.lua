-- After save.lua: the same people are alive, 47 stands where he stood and the
-- level's scripts still run.
if not SAVED then return "nothing was saved" end
play.wait(2)
local x, y, z = play.here()
local at = SAVED.at
play.log("loaded", play.where())
play.check((x - at[1]) ^ 2 + (z - at[3]) ^ 2 < 90000 and math.abs(y - at[2]) < 150,
  ("47 stood at %.0f %.0f %.0f and is at %.0f %.0f %.0f"):format(at[1], at[2], at[3], x, y, z))
for _, a in ipairs(obm.world.actors()) do
  if SAVED.people[a.name] ~= nil then
    play.check(a.alive == SAVED.people[a.name], a.name .. (a.alive and " is alive again" or " died with the load"))
  end
end
play.check(math.abs(play.time() - SAVED.time) < 10, ("the game's clock went from %.0f to %.0f"):format(SAVED.time, play.time()))
SAVED = nil
play.done()
