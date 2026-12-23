-- A player without a plan: random places, prompts, pushes, shots and deaths. It
-- fails when the level's scripts do, when 47 falls out of the world or when the
-- game ends. SEED picks the evening and SECONDS how long it lasts.
local W, P = obm.world, obm.player
SEED, SECONDS = SEED or 1, SECONDS or 240
math.randomseed(SEED)
play.quiet = true
play.speed(4)
local rooms = play.rooms()
table.sort(rooms, function(a, b) return a.name < b.name end)
local sx, sy, sz = play.here()
local low, high = sy, sy
for _, room in ipairs(rooms) do
  low, high = math.min(low, room.bounds.y - room.bounds.hy), math.max(high, room.bounds.y + room.bounds.hy)
end

local function anywhere()
  local room = rooms[math.random(#rooms)]
  if not room then return end
  local b = room.bounds
  local x, z = b.x + b.hx * (math.random() * 1.6 - .8), b.z + b.hz * (math.random() * 1.6 - .8)
  local y = W.ground_height(x, z, b.y + b.hy * .6)
  if y and W.path(sx, sy, sz, x, y, z) then play.put(x, y, z, math.random(0, 359)) end
end

local gun
local function shoot()
  gun = gun or P.grant_item("Gun_HKusp_01")
  if not gun then return end
  P.equip(gun)
  play.wait(.5)
  P.set_ammo(12, 60)
  for _ = 1, 4 do P.fire() play.wait(.3) end
  P.holster()
end

local done, steps, stop = {}, 0, play.time() + SECONDS
while play.time() < stop do
  steps = steps + 1
  if not obm.dev.status().gameplay then play.log("the mission ended") break end
  -- The game's clock stops with the menu that follows.
  if (P.state() or {}).dead then play.log("47 died") break end
  if (P.get_health() or 0) < 60 then P.set_health(100) end
  local part = 1 - (stop - play.time()) / SECONDS
  local r = math.random()
  if r < .35 then anywhere()
  elseif r < .5 then
    local all = W.actors()
    local a = all[math.random(math.max(#all, 1))]
    -- The campaign keeps people it needs later in places without a floor.
    local y = a and a.x and W.ground_height(a.x + 90, a.z, a.y + 100)
    if y and math.abs(y - a.y) < 100 and W.path(sx, sy, sz, a.x + 90, y, a.z) then play.put(a.x + 90, y, a.z) end
  elseif r < .6 then
    local x, y, z = play.here()
    P.walk_to(x + math.random(-600, 600), y, z + math.random(-600, 600), math.random() < .5)
  end
  play.wait(math.random() * 2.5 + .5)
  local offers = play.offers()
  local offer = #offers > 0 and offers[math.random(#offers)]
  if offer and math.random() < .5 then
    P.stop()
    done[offer.action] = (done[offer.action] or 0) + 1
    play.log("does", offer.action, offer.text)
    obm.dev.press(offer.key or offer.pad or "E", offer.hold and 60 or 18)
    play.wait(.6)
  end
  r = math.random()
  -- The later, the rougher.
  if part > .3 and r < .05 then
    local near = P.front_actor()
    if near then play.log("push", P.push(near)) end
  elseif part > .6 and r < .08 then
    play.log("shoots")
    shoot()
  elseif part > .5 and r < .1 then
    local all = W.actors()
    local a = all[math.random(math.max(#all, 1))]
    if a and a.alive then play.log("dies", a.name) obm.api.Zhm3Actor__Die(a.ref) end
  end
  local x, y, z = play.here()
  if y < low - 500 or y > high + 1500 then
    play.check(false, ("47 left the world at %.0f %.0f %.0f"):format(x, y, z))
    play.put(sx, sy, sz)
  end
end
local list = {}
for name, count in pairs(done) do list[#list + 1] = name .. "=" .. count end
table.sort(list)
play.log("random:", steps, "steps,", table.concat(list, " "))
if obm.dev.status().gameplay and not (P.state() or {}).dead then play.speed(1) P.set_health(100) end
play.done()
return steps
