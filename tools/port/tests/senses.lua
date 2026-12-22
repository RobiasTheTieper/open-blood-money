-- What people see between rooms, what things are made of and what breaks, in the scripted example:
--   level.py export tools/port/scene/examples/scripted_level/scene.py build/levels/scripted
--   level.py run build/levels/scripted --lua tools/port/tests/senses.lua
local level = obm.dev.env("openblood.scripted_level").require("story").level
local guard, manager, me = level.actor("Night_Guard"), level.actor("Manager"), obm.player.get().ref
local problems = {}
local function wait(seconds, test)
  local finish = obm.time.now() + seconds
  obm.dev.wait_until(function() return obm.time.now() >= finish or (test and test()) end, 100000)
  return test and test()
end
level.stop("Night_Guard")
level.stop("Manager")
obm.ai.teleport(manager, 550, 0, 450)

-- The guard looks along +z; 47 stands ahead of them. The game looks again at
-- someone already seen after a second.
local function sees(what, expected, x, z)
  obm.ai.teleport(guard, x, 0, -350)
  obm.world.set_yaw(guard, 0)
  obm.world.set_pos(me, x, 0, z, 0)
  wait(1.3)
  local seen = wait(1.2, function() return obm.ai.state(guard).sees_47 end) or false
  if seen ~= expected then problems[#problems + 1] = what .. (seen and ": seen" or ": not seen") end
end
-- What a ray finds is what footsteps and bullets find.
local function surface(expected, x1, y1, z1, x2, y2, z2)
  local hit = obm.world.raycast(x1, y1, z1, x2, y2, z2)
  local found = hit and hit.surface or "nothing"
  if found ~= expected then problems[#problems + 1] = ("expected %s, found %s"):format(expected, found) end
  -- Normals face whoever looks at the surface.
  if hit and hit.nx * (x2 - x1) + hit.ny * (y2 - y1) + hit.nz * (z2 - z1) > 0 then
    problems[#problems + 1] = expected .. " faces away"
  end
end
surface("glass", 410, 150, -250, 410, 150, 100)
surface("plaster", 240, 150, -250, 240, 150, 100)
surface("concrete", 240, 100, -400, 240, -50, -400)
surface("wood", 100, 100, 300, 100, -50, 300)

sees("in the same room", true, 410, -100)
sees("behind the window", true, 410, 100)
sees("behind the wall", false, 240, 100)
sees("behind the shut door", false, 135, 150)
level.door("Office_Door", "open")
wait(1)
sees("behind the open door", true, 135, 150)
-- The pieces of the window fall and leave the way free.
if level.pane("Window").broken then problems[#problems + 1] = "the window was broken" end
level.pane("Window", "break")
wait(.5)
if not level.pane("Window").broken then problems[#problems + 1] = "the window did not break" end
surface("nothing", 410, 150, -250, 410, 150, 100)
if #problems > 0 then error(table.concat(problems, "; ")) end
return "sight, surfaces and glass work"
