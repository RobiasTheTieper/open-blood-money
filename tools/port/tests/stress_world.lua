-- Run in the level stress_world.py writes: level.py run <level> --lua <this file>.
local STRESS = obm.dev.env("openblood.stress").STRESS
local problems = {}
local function expect(ok, text) if not ok then problems[#problems + 1] = text end end
local function wait(seconds)
  local finish = obm.time.now() + seconds
  obm.dev.wait_until(function() return obm.time.now() >= finish end, 100000)
end
local function draws() return obm.dev.stats().last.draw_calls end

-- Doors open and close, and an opaque one that is shut hides the room behind it.
local tried = {}
for _, door in ipairs(STRESS.doors) do
  local kind = door.hinged and "hinged" or "sliding"
  tried[kind] = (tried[kind] or 0) + 1
  if tried[kind] <= 2 then
    local outside = door.z < 1450 and 1550 or 1350
    obm.world.set_door(door.ref, "close")
    wait(1.2)
    obm.camera.set_override(door.x, door.y + 160, outside, door.x, door.y + 120, door.z, 1, { render_only = true })
    wait(.2)
    local shut, hidden = math.abs(obm.world.door(door.ref).openness), draws()
    expect(obm.world.set_door(door.ref, "open"), kind .. " door refused to open")
    wait(1.2)
    local open, shown = math.abs(obm.world.door(door.ref).openness), draws()
    expect(open > .9, ("%s door opened to %.2f"):format(kind, open))
    expect(shut < .05, ("%s door closed to %.2f"):format(kind, shut))
    expect(shown > hidden + 5, ("%s door: %d draws open and %d shut"):format(kind, shown, hidden))
  end
end
obm.camera.clear_override()

-- People walk between rooms, through doors and up the stairs.
-- They started with the level, so this only waits for what is still missing.
local function floors_reached()
  local count = 0
  for _ in pairs(STRESS.floors) do count = count + 1 end
  return count
end
local finish = obm.time.now() + 40
obm.dev.wait_until(function()
  return obm.time.now() > finish or (STRESS.trips >= 15 and floors_reached() == 3)
end, 100000)
local floors = floors_reached()
expect(STRESS.trips >= 15, "only " .. STRESS.trips .. " trips between rooms")
expect(floors == 3, "people reached " .. floors .. " of 3 floors")
if #problems > 0 then error(table.concat(problems, "; ")) end
return { trips = STRESS.trips, doors = #STRESS.doors }
