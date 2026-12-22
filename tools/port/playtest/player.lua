-- The player of level.py test: walks, looks at the prompts and presses the same
-- buttons a person does, in game seconds, so tests hold at any frame rate.
-- docs/modding/levels/testing.md lists the functions.
play = { wrong = {}, pictures = 0 }
local W, P = obm.world, obm.player

function play.time() return obm.api.Engine__Gettime() end

function play.log(...)
  local words = { ... }
  for i = 1, select("#", ...) do words[i] = tostring(words[i]) end
  obm.log(("TEST %7.1f  %s"):format(play.time(), table.concat(words, " ")))
end

-- Notes a failure and goes on, so that one run finds them all.
function play.check(ok, ...)
  if not ok then
    local words = { ... }
    for i = 1, select("#", ...) do words[i] = tostring(words[i]) end
    local text = table.concat(words, " ")
    play.wrong[#play.wrong + 1] = text
    play.log("WRONG", text)
  end
  return ok
end

-- Game seconds. A paused game or a menu does not hold a test up forever.
function play.wait(seconds)
  local last, frames = play.time() + seconds, 0
  while play.time() < last and frames < 600 + seconds * 600 do
    obm.dev.wait(1)
    frames = frames + 1
  end
end

function play.wait_until(fn, seconds)
  local last, frames = play.time() + (seconds or 30), 0
  while play.time() < last and frames < 600 + (seconds or 30) * 600 do
    local result = fn()
    if result then return result end
    obm.dev.wait(1)
    frames = frames + 1
  end
end

-- Runs the game faster; 1 is normal.
function play.speed(scale) obm.time.set_scale(scale or 1) end

function play.here()
  local p = W.player()
  return p.x, p.y, p.z
end

function play.room(x, y, z)
  if not x then x, y, z = play.here() end
  local room = W.room_at(x, y + 60, z)
  return room and room.name or ""
end

-- The level's rooms inside its buildings, without the scenes behind the game's menus.
function play.rooms()
  local rooms, any = {}, false
  for _, room in ipairs(W.rooms()) do any = any or (room.openings or 0) > 0 end
  for _, room in ipairs(W.rooms()) do
    if not room.outside and (not any or (room.openings or 0) > 0) then rooms[#rooms + 1] = room end
  end
  return rooms
end

function play.where()
  local x, y, z = play.here()
  return ("%.0f %.0f %.0f %s"):format(x, y, z, play.room())
end

-- Puts 47 somewhere, facing yaw degrees.
function play.put(x, y, z, yaw)
  local ref = W.player().ref
  W.set_pos(ref, x, y + 5, z)
  if yaw then W.set_yaw(ref, yaw) end
  obm.dev.wait(2)
end

function play.look_at(x, y, z)
  P.face(x, y, z)
  play.wait(.5)
end

-- A picture; with from and to ({x, y, z}) from there instead of the game's camera.
function play.shot(name, from, to, fov)
  if from then
    obm.camera.set_override(from[1], from[2], from[3], to[1], to[2], to[3], 1, { render_only = true, horizontal_fov = fov })
    obm.dev.wait(4)
  end
  obm.dev.screenshot(name .. ".png", true)
  obm.dev.wait(3)
  if from then obm.camera.clear_override() end
end

-- What the game offers now: its action list and pickups.
function play.offers() return obm.hud.actions(true) or {} end

-- The first offer whose action is `what` or whose text holds it.
function play.offer(what)
  for _, offer in ipairs(play.offers()) do
    if offer.action == what or tostring(offer.text):upper():find(what:upper(), 1, true) then return offer end
  end
end

-- Presses the button of an offer. True when it was there within `seconds`.
function play.act(what, seconds)
  P.stop()
  local offer = play.wait_until(function() return play.offer(what) end, seconds or 2)
  if not offer then return false end
  obm.dev.press(offer.key or offer.pad or "E", offer.hold and 60 or 18)
  play.wait(.6)
  return offer
end

local round = { { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 }, { .7, .7 }, { -.7, .7 }, { -.7, -.7 }, { .7, -.7 } }

-- Walks to a point as a player would: opens the doors on the way and goes round
-- what is in it. False and the reason when he does not get there.
-- options: run, limit (seconds, default 90), near (default 45), picture (false for none when stuck),
-- stuck (a function to call whenever he stands still)
function play.go(x, y, z, options)
  options = options or {}
  local near, last, still, tries = options.near or 45, nil, 0, 0
  local until_time = play.time() + (options.limit or 90)
  local ok, why = P.walk_to(x, y, z, options.run or false)
  if not ok then return false, why or "no way" end
  while play.time() < until_time do
    play.wait(.25)
    local a, b, c = play.here()
    if math.abs(a - x) < near and math.abs(c - z) < near and math.abs(b - y) < 100 then P.stop() return true end
    if not obm.dev.status().gameplay or P.get_health() <= 0 then return false, "dead" end
    if last and math.abs(a - last[1]) + math.abs(b - last[2]) + math.abs(c - last[3]) < 6 then still = still + 1 else still = 0 end
    last = { a, b, c }
    if still >= 2 then
      tries, still = tries + 1, 0
      if tries > 16 then break end
      if options.stuck then options.stuck() end
      local door = play.offer("door")
      if door and not tostring(door.text):upper():find("CLOSE") then
        play.act("door", .2)
        play.wait(.8)
      else
        local d = round[(tries - 1) % #round + 1]
        P.walk_to(a + d[1] * 130, b, c + d[2] * 130, false)
        play.wait(1.2)
      end
      P.walk_to(x, y, z, options.run or false)
    end
  end
  P.stop()
  if options.picture ~= false and play.pictures < 12 then
    play.pictures = play.pictures + 1
    play.shot("stuck_" .. play.pictures)
  end
  return false, "stuck at " .. play.where()
end

-- Nobody sees or hurts him, for tests of the building alone.
function play.ghost(on) obm.cheats.set({ god_mode = on ~= false, invisible = on ~= false }) end

function play.person(name)
  for _, actor in ipairs(W.actors()) do
    if actor.name == name or tostring(actor.name):match("[^!]*$") == name then return actor end
  end
end

-- The game's own screens. The briefing, the results and the newspaper are scenes of their own.
local scenes = { briefing = "premission", level = "main", results = "postmission", newspaper = "news" }

-- Waits up to `seconds` for "briefing", "level", "results" or "newspaper". Real seconds: menus stop the game's time.
function play.scene(which, seconds)
  local last = obm.time.now() + (seconds or 60)
  repeat
    if obm.scene.name():lower():find(scenes[which] or which:lower(), 1, true) and not obm.scene.loading() then
      obm.dev.wait(60)
      return true
    end
    obm.dev.wait(1)
  until obm.time.now() > last
  return false
end

-- The name of the menu that is open.
function play.menu() return (obm.menu.current() or {}).window end

-- Chooses the button of a menu that holds this text, as soon as there is one.
function play.choose(text, seconds)
  local last = obm.time.now() + (seconds or 10)
  repeat
    for _, button in ipairs((obm.menu.current() or { buttons = {} }).buttons) do
      if button.label:upper():find(text:upper(), 1, true) then
        obm.menu.select(button.label)
        local next_page = obm.time.now() + .6
        while obm.time.now() < next_page do obm.dev.wait(1) end
        return true
      end
    end
    obm.dev.wait(1)
  until obm.time.now() > last
  return false
end

-- The end of a test: fails when a check did.
function play.done()
  play.speed(1)
  local wrong = play.wrong
  play.wrong = {}
  if #wrong > 0 then error(#wrong .. " wrong: " .. table.concat(wrong, "; ", 1, math.min(#wrong, 12)), 0) end
end

obm.on("noticed", function(who, what)
  if play.quiet then return end
  play.log("noticed:", type(who) == "table" and who.name or who, what.reason, what.level, ("%.0f cm"):format(what.distance))
end)
