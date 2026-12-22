-- Watches everybody for a few minutes of the game while nobody sees 47, to find
-- people who want to walk somewhere and do not get there: held up by a locked
-- door, by furniture or by each other. SECONDS says how long.
local W = obm.world
SECONDS = SECONDS or 240
play.quiet = true
play.ghost(true)
play.speed(4)
-- How long somebody may stand still with somewhere to go. They wait for doors and for each other.
local PATIENCE = 20
local seen, stuck, walked, fell = {}, {}, {}, {}
local low = math.huge
for _, room in ipairs(play.rooms()) do low = math.min(low, room.bounds.y - room.bounds.hy) end

local function reason(a)
  local best, near = nil, 160
  for _, door in ipairs(W.doors()) do
    local far = math.sqrt((door.x - a.x) ^ 2 + (door.z - a.z) ^ 2)
    if far < near and math.abs(door.y - a.y) < 150 then best, near = door, far end
  end
  if best and best.locked then return "at a locked door, " .. tostring(best.name) end
  for _, b in ipairs(W.actors()) do
    if b.ref ~= a.ref and b.alive and (b.x - a.x) ^ 2 + (b.z - a.z) ^ 2 < 8100 and math.abs(b.y - a.y) < 100 then
      return "beside " .. b.name
    end
  end
  if best then return "at a door, " .. tostring(best.name) end
  return "with nobody and no door near"
end

local stop, step = play.time() + SECONDS, .5
while play.time() < stop and obm.dev.status().gameplay do
  play.wait(step)
  local now = play.time()
  for _, a in ipairs(W.actors()) do
    local state = a.alive and not a.sedated and a.x and obm.ai.state(a.ref)
    local last = seen[a.ref]
    if not state or not state.moving or state.locked then
      seen[a.ref] = nil
    elseif not last or (a.x - last.x) ^ 2 + (a.y - last.y) ^ 2 + (a.z - last.z) ^ 2 > 400 then
      if last then walked[a.ref] = true end
      seen[a.ref] = { x = a.x, y = a.y, z = a.z, since = now }
    elseif now - last.since > PATIENCE then
      local s = stuck[a.ref]
      if not s then
        s = { name = a.name, room = a.room, from = last.since, why = reason(a), at = ("%.0f %.0f %.0f"):format(a.x, a.y, a.z),
          to = ("%.0f %.0f %.0f"):format(state.dest_x, state.dest_y, state.dest_z) }
        stuck[a.ref] = s
      end
      s.seconds = now - s.from
    end
    if a.y and a.y < low - 500 and not fell[a.ref] and play.rooms()[1] then
      fell[a.ref] = true
      play.check(false, a.name, "fell out of the world")
    end
  end
end
local count, still = 0, 0
for _ in pairs(walked) do count = count + 1 end
for _, s in pairs(stuck) do
  still = still + 1
  play.check(false, ("%s stands in %s at %s for %.0f s and wants to go to %s, %s"):format(s.name, s.room, s.at, s.seconds, s.to, s.why))
end
if obm.dev.status().gameplay then play.ghost(false) end
play.log("people:", count, "walked,", still, "did not get on")
play.done()
return count
