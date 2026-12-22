-- Plays through the level's story, so a change can be tried without playing:
--   python tools/port/level.py run build/levels/scripted --lua tools/port/scene/examples/scripted_level/check.lua
-- The debug server runs this inside the level. An error makes level.py fail.
local story = obm.dev.env("openblood.scripted_level").require("story")
local level = story.level
local manager = level.actor("Manager")

local function distance(ref, x, z)
  local ax, _, az = obm.world.get_pos(ref)
  return math.sqrt((ax - x) ^ 2 + (az - z) ^ 2)
end
local function expect(what, test)
  obm.dev.wait_until(test, 1200)
  if not test() then error(what .. " did not happen") end
end

-- 47 stands before the door in the yard and uses it, as the player would with E.
assert(not level.door("Office_Door").opened, "the door starts open")
obm.world.set_pos(obm.player.get().ref, 135, 0, -110, 0)
obm.dev.wait(10)
obm.dev.press("E", 3)
expect("the door opening", function() return level.door("Office_Door").opened end)
expect("the manager hearing it", function() return story.visits == 1 end)
expect("the manager's walk to the window", function() return distance(manager, 410, 60) < 90 end)
return "the door opened and the manager looked out of the window"
