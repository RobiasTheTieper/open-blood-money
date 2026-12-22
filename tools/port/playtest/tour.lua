-- Walks through every room with nobody looking, to find rooms and doorways a
-- player cannot use. It opens locked doors, also those that the level's scripts
-- lock again, because it tests the building and not the mission.
local W = obm.world
play.quiet = true
play.ghost(true)
play.speed(3)
local sx, sy, sz = play.here()
local freed = {}

local function unlock(near)
  local x, y, z = play.here()
  for _, door in ipairs(W.doors()) do
    if door.locked and (not near or (door.x - x) ^ 2 + (door.y - y) ^ 2 + (door.z - z) ^ 2 < near * near) then
      freed[door.name or door.ref] = true
      W.set_door(door.ref, "unlock")
      if near then W.set_door(door.ref, "open") end
    end
  end
end

-- A place to stand in the room: the point nearest its middle with a way from the start. The bounds of a room can
-- reach into its neighbours and above its ceiling, so the point must be in the room itself.
local tries = {}
for i = -6, 6 do for k = -6, 6 do tries[#tries + 1] = { i, k } end end
table.sort(tries, function(a, b) return a[1] ^ 2 + a[2] ^ 2 < b[1] ^ 2 + b[2] ^ 2 end)
local function spot(room)
  local b = room.bounds
  for _, t in ipairs(tries) do
    local x, z = b.x + b.hx * t[1] * .15, b.z + b.hz * t[2] * .15
    -- From above and from below, for a stairwell or a shaft has several floors.
    for _, from in ipairs({ .6, 0, -.6 }) do
      local y = W.ground_height(x, z, b.y + b.hy * from)
      if y and y >= b.y - b.hy - 30 and y <= b.y + b.hy and play.room(x, y, z) == room.name then
        local way = W.path(sx, sy, sz, x, y, z)
        local last = way and way[#way]
        if last and (last.x - x) ^ 2 + (last.z - z) ^ 2 < 900 and math.abs(last.y - y) < 100 then return { x, y, z } end
        obm.dev.wait(1) -- a way that does not exist takes the longest to look for
      end
    end
  end
end

unlock()
local left, reached, closed = {}, 0, {}
for _, room in ipairs(play.rooms()) do
  local open_air = room.bounds.hx > 10000 -- what is left round a standalone level's rooms, roofs and all
  local at = not open_air and spot(room)
  if open_air then
    -- He starts there or comes through it.
  elseif at then left[#left + 1] = { name = room.name, at = at } else closed[#closed + 1] = room.name end
end
if #closed > 0 then play.log("no floor that is connected to the start:", table.concat(closed, ", ")) end

while #left > 0 do
  -- The nearest first, and floors one after the other.
  local x, y, z = play.here()
  local best, least = 1, math.huge
  for i, room in ipairs(left) do
    local far = math.abs(room.at[1] - x) + math.abs(room.at[3] - z) + 8 * math.abs(room.at[2] - y)
    if far < least then best, least = i, far end
  end
  local room = table.remove(left, best)
  local began = play.time()
  local options = { run = true, limit = 150, stuck = function() unlock(300) end }
  local function go()
    local ok, why = play.go(room.at[1], room.at[2], room.at[3], options)
    if not ok and play.room() == room.name then
      play.log("room", room.name, "has a place he does not get to:", ("%.0f %.0f %.0f,"):format(table.unpack(room.at)), why)
      ok = true
    end
    return ok, why
  end
  local ok, why = go()
  if not ok then
    -- What is in the way of one room must not fail all that come after it.
    play.put(sx, sy, sz)
    local again, reason = go()
    if again then play.log("room", room.name, "reached from the start only:", why) ok = true else why = reason end
  end
  play.log("room", room.name, ok and ("reached in %.0f s"):format(play.time() - began) or why)
  if ok then reached = reached + 1 else play.put(sx, sy, sz) end
  play.check(ok, "47 does not get to " .. room.name .. ": " .. tostring(why))
end
play.ghost(false)
local names = {}
for name in pairs(freed) do names[#names + 1] = tostring(name) end
table.sort(names)
play.log("tour:", reached, "rooms reached;", #names > 0 and "unlocked for it: " .. table.concat(names, ", ") or "no door was locked")
play.done()
return reached
