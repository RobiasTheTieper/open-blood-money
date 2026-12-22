-- Keeps a record of a mission: the way 47 takes, twice a second, and what
-- happens on it. tools/port/level.py report reads it. The files are in
-- mod_saves/openblood.play_recorder, one or more for each time a scene is
-- loaded, and stay on this device.

local STEP = 0.5 -- seconds between two points of the way
local NEAR = 25 -- centimetres he has to move for another point
local WRITE = 30 -- seconds between two writes
local MOST = 5000 -- points or events in one file
local KEEP = 40 -- missions
local PUSHING = 1.5 -- seconds of walking on the spot before it counts
local RUN, CROUCH, TRESPASS, SEEN = 1, 2, 4, 8

local record, clock, due, written, part, name
local last, still, still_from, hurt

local function round(v) return math.floor(v + 0.5) end

local function save()
  if not record then return end
  record.seconds = round(clock)
  record.rating = obm.rating.live()
  if record.rating then record.rating.reasons = nil end
  local ok, why = pcall(obm.storage.write, name .. "-" .. part, record)
  if not ok then obm.log.warn("cannot write the record: " .. tostring(why)) end
  written = clock
end

local function begin(first)
  record = { version = 1, name = name, number = first.number, part = part, mission = first.mission, title = first.title, start = round(clock * 10),
    rooms = first.rooms, people = first.people, difficulty = first.difficulty, way = {}, events = {} }
  last = nil
end

local function add(kind, text, extra)
  if not record then return end
  local p = obm.world.player()
  local e = { t = round(clock * 10), kind = kind, text = text and tostring(text) or nil }
  if p then e.x, e.y, e.z, e.room = round(p.x), round(p.y), round(p.z), p.room end
  for key, value in pairs(extra or {}) do e[key] = type(value) == "number" and round(value) or value end
  record.events[#record.events + 1] = e
end

-- A file that is full goes on in the next.
local function turn_page()
  local count = #record.events
  for _, way in ipairs(record.way) do count = count + #way / 5 end
  if count < MOST then return end
  save()
  part = part + 1
  begin(record)
end

obm.on("mission_ready", function(scene)
  if name then return end
  local info = obm.level.info()
  local p = obm.world.player()
  if not p then return end
  clock, due, part, still, hurt = 0, 0, 1, nil, 0
  local id = info and info.id or tostring(scene):match("[^/\\]+$") or "mission"
  local list = obm.storage.read("list") or { count = 0, names = {} }
  list.count = list.count + 1
  name = (id:gsub("[^%w_-]", "_"):sub(1, 30)) .. "-" .. list.count
  list.names[#list.names + 1] = name
  while #list.names > KEEP do
    local old = table.remove(list.names, 1)
    for _, key in ipairs(obm.storage.keys()) do
      if key:match("^(.*)%-%d+$") == old then obm.storage.delete(key) end
    end
  end
  obm.storage.write("list", list)
  local rooms = {}
  for _, room in ipairs(obm.world.rooms()) do
    if room.openings > 0 and not room.outside then
      local b = room.bounds
      rooms[#rooms + 1] = { room.name, round(b.x), round(b.y), round(b.z), round(b.hx), round(b.hy), round(b.hz) }
    end
  end
  begin({ number = list.count, mission = id, title = info and info.title or id, rooms = rooms, people = #obm.world.actors(), difficulty = p.difficulty })
  add("start")
  save()
end)

local function follow()
  local p, s = obm.world.player(), obm.player.state()
  if not p or not s then return end
  local flags = (s.running and RUN or 0) + (s.crouching and CROUCH or 0) + (p.trespassing and TRESPASS or 0)
      + ((p.tension_level or 0) >= 2 and SEEN or 0)
  local far = last and math.abs(p.x - last.x) + math.abs(p.y - last.y) + math.abs(p.z - last.z)
  if not last or far > NEAR or flags ~= last.flags or clock - last.t > 10 then
    if not last or far > 900 then record.way[#record.way + 1] = {} end
    local way = record.way[#record.way]
    for _, v in ipairs({ round(clock * 10), round(p.x), round(p.y), round(p.z), flags }) do way[#way + 1] = v end
    last = { x = p.x, y = p.y, z = p.z, flags = flags, t = clock }
  end
  -- He walks, but does not get anywhere.
  local pushing = s.moving and s.controls and not s.busy and s.speed < 25
  if not pushing then
    if still and clock - still_from >= PUSHING then add("pushing", nil, { seconds = clock - still_from }) end
    still = nil
  elseif not still then
    still, still_from = true, clock
  end
  if hurt > 0 then
    add("hurt", nil, { amount = hurt, health = p.health })
    hurt = 0
  end
end

obm.on("frame", function(dt)
  if not record or obm.time.is_paused() then return end
  clock = clock + dt
  if clock < due then return end
  due = clock + STEP
  follow()
  turn_page()
  if clock - written >= WRITE then save() end
end)

local function who(a) return type(a) == "table" and a.name or tostring(a) end

local noticed = {}
obm.on("noticed", function(a, what)
  if not record or what.level == "neutral" then return end
  local key = who(a) .. what.reason .. what.level
  if noticed[key] and clock - noticed[key] < 10 then return end
  noticed[key] = clock
  add("noticed", who(a), { reason = what.reason, level = what.level, distance = what.distance, sense = what.sense,
    ax = type(a) == "table" and a.x or nil, ay = type(a) == "table" and a.y or nil, az = type(a) == "table" and a.z or nil })
end)
obm.on("alert_changed", function(level, before) add("alert", level, { before = before }) end)
obm.on("trespass_changed", function(on) add("trespass", on and "enters" or "leaves") end)
obm.on("disguise_changed", function(outfit) add("disguise", outfit.name) end)
obm.on("item_picked_up", function(item) if clock and clock > 2 then add("item", item.name) end end)
obm.on("action_performed", function(action) add("action", action) end)
obm.on("actor_killed", function(a, kill)
  if type(a) ~= "table" then return end
  add("death", a.name, { cause = kill and kill.cause, by_47 = kill and kill.by_47, accident = kill and kill.accident, role = a.role })
end)
obm.on("actor_knocked_out", function(a) add("knocked_out", who(a)) end)
obm.on("body_found", function(a) add("body_found", who(a)) end)
obm.on("frisk_ended", function(a, found) add("frisk", who(a), { found = found }) end)
obm.on("recorded_changed", function(on) if on then add("on_tape") end end)
obm.on("objective_changed", function(number, state) add("objective", state, { number = number }) end)
obm.on("player_damaged", function(damage) hurt = (hurt or 0) + damage end)
obm.on("player_killed", function() add("killed") end)
obm.on("explosion", function() add("explosion") end)
obm.on("game_saved", function(slot) add("saved", slot) save() end)
obm.on("game_loaded", function(slot)
  if not record then return end
  last = nil
  add("loaded", slot)
end)
obm.on("mission_outcome", function(outcome, why)
  if not record then return end
  add("end", outcome, { why = why })
  record.outcome = outcome
  save()
end)

local function finish(reason)
  if not record then return end
  if not record.outcome then add("left", type(reason) == "string" and reason or nil) end
  save()
  record, name = nil, nil
end
obm.on("mission_restarting", function() finish("restart") end)
obm.on("mission_leaving", finish)
obm.on("shutdown", finish)
