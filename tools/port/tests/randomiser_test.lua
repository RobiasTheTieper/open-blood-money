-- Host test of the Randomiser (port/builtin_mods/randomiser): codes round-trip,
-- and contracts built from a made-up scene on every level, at every difficulty
-- and with every switch, keep the mod's rules. Run with
-- lua5.4 tools/port/tests/randomiser_test.lua from the repository root.

package.path = "port/builtin_mods/contracts/scripts/?.lua;" .. package.path
local Codes = require("codes")
local Generate = require("generate")
local Levels = require("levels")
local Rules = require("rules")

local failures = 0

local function check(cond, msg)
  if not cond then
    failures = failures + 1
    io.stderr:write("FAIL: " .. msg .. "\n")
  end
end

-- Codes.
for _, d in ipairs(Codes.DIFFICULTIES) do
  for flags = 0, 15 do
    local s = Codes.settings(d.id, flags)
    local code = Codes.encode("M05", 0x7F3A9C, s)
    local level, seed, back = Codes.decode(code)
    check(level == "M05" and seed == 0x7F3A9C, "decode " .. code)
    for k, v in pairs(s) do
      if k ~= "off" then check(back[k] == v, code .. " field " .. k) end
    end
    check(Codes.off_mask(back.off) == 0, code .. " no complications off")
  end
end
check(Codes.encode("M05", 0x7F3A9C, Codes.settings("normal", Codes.START + Codes.ITEMS)) == "BM-M05-7F3A9C-N5", "example code")
check(Codes.encode("M05", 0x7F3A9C, Codes.settings("extreme", 15)) == "BM-M05-7F3A9C-XF", "every switch")
check(Codes.decode("bm-m05-7f3a9c-n5") == "M05", "lower case")
check(not Codes.decode("BM-M05-7F3A9C-P"), "old preset code rejected")
check(not Codes.decode("BM-M05-7F3A9C-Z1"), "bad letter rejected")
-- Complications turned off: a part of their bits.
local off_code = Codes.encode("M05", 0x7F3A9C, Codes.settings("hard", 5, { suit_only = true, no_alarms = true }))
check(off_code == "BM-M05-7F3A9C-H5-030", "code with complications off: " .. off_code)
local _, _, off_back = Codes.decode(off_code)
check(off_back and off_back.off.suit_only and off_back.off.no_alarms and not off_back.off.no_shots, "complications off decoded")
check(not Codes.decode("BM-M05-7F3A9C-H5-"), "empty complication part rejected")
check(not Codes.decode("BM-M05-7F3A9C-H5-G1"), "bad complication part rejected")

-- A made-up scene: 30 people in 10 rooms and outfits, some armed, loose items.
local function scene()
  local snap = { actors = {}, items = {}, templates = {}, icons = {}, inventory = {}, cameras = {},
    player = { x = 0, y = 0, z = 0 }, template_set = {} }
  for i = 1, 30 do
    local a = { ref = i, name = string.format("Person_%02d", i), species = "human", alive = true,
      role = i <= 2 and "target" or (i % 3 == 0 and "guard" or "civilian"),
      outfit = "Outfit_" .. (i % 10), room = "Room_" .. (i % 10), weapon_class = i % 3 == 0 and "pistol" or "",
      weapon = i % 3 == 0 and "Gun_HKusp_01" or "", x = i * 900, y = 0, z = (i % 5) * 700 }
    snap.actors[#snap.actors + 1] = a
    snap.icons[#snap.icons + 1] = { ref = i, kind = "person" }
  end
  local loose = { { "CC_FiberWire_01", "fiber_wire" }, { "CC_Knife_Kitchen_01", "melee" }, { "Equip_Bomb_01", "explosive" } }
  for i, it in ipairs(loose) do
    snap.items[#snap.items + 1] = { ref = 100 + i, name = it[1], template = it[1], class = it[2], owned = false,
      state = 1, x = i * 500, y = 0, z = 300 }
  end
  for _, n in ipairs({ "CC_FiberWire_01", "CC_Syringe_Poison_01", "CC_Syringe_Anastetic_01", "Gun_HKusp_01",
    "Equip_Bomb_01", "Equip_BombRemote_01", "Equip_LockPick_01", "CC_Knife_Kitchen_01" }) do
    snap.templates[#snap.templates + 1] = { name = n }
    snap.template_set[n] = true
  end
  return snap
end

local counts = { 0, 0, 0, 0 }
local disguised = 0
local extreme_both, extreme_all = 0, 0
for id, level in pairs(Levels) do
  for di, d in ipairs(Codes.DIFFICULTIES) do
    for flags = 0, 15 do
      for seed = 1, 20 do
        local s = Codes.settings(d.id, flags)
        local c = Generate.build(id, level, scene(), seed * 7919, s, Codes.encode(id, seed, s))
        local c2 = Generate.build(id, level, scene(), seed * 7919, s, Codes.encode(id, seed, s))
        check(#c.targets == d.targets, id .. " targets at " .. d.id)
        check(#c.complications <= d.complications, id .. " complications")
        for i, t in ipairs(c.targets) do
          check(t.ref > 2, "a story target was picked")
          check(t.method and t.disguise and t.disguise.label, "target described")
          check(c2.targets[i].ref == t.ref and c2.targets[i].method == t.method, "deterministic")
          if d.conditions == "off" then check(t.method == "any" and t.disguise.kind == "any", d.id .. " has no conditions") end
          if d.per_target == 1 then
            local n = (t.method ~= "any" and 1 or 0) + (t.disguise.kind ~= "any" and 1 or 0)
            check(n == 1, id .. " one condition per target at " .. d.id)
          end
          if d.per_target == 2 then
            check(t.method ~= "any", id .. " a method for every target at " .. d.id)
            extreme_both = extreme_both + (t.disguise.kind ~= "any" and 1 or 0)
            extreme_all = extreme_all + 1
          end
        end
        local ids = {}
        for _, comp in ipairs(c.complications) do ids[comp.id] = true end
        check(not (ids.silent_assassin and (ids.no_witnesses or ids.no_bodies)), "clashing complications")
        if ids.no_shots then
          for _, t in ipairs(c.targets) do
            check(not ({ firearm = 1, pistol = 1, headshot = 1 })[t.method], "gun method with Silent hands")
          end
        end
        if ids.suit_only then
          for _, t in ipairs(c.targets) do check(t.disguise.kind ~= "outfit", "outfit with Suit only") end
        end
        check(#c.exits >= 1, "an exit")
        if s.random_start then check(c.start ~= nil, "a start") end
        if not s.random_start then check(c.start == nil, "no start without the switch") end
        if s.random_exit and #(level.exits or {}) > 1 then check(#c.exits == 1, "one exit with a random exit") end
        if not s.random_exit then check(#c.exits == math.max(1, #(level.exits or {})), "every exit without the switch") end
        if c.start and c.start.outfit then
          disguised = disguised + 1
          check(c.start.outfit ~= "" and c.start.outfit_label and c.start.area, "start outfit described")
          check(not ids.suit_only, "Suit only after a start in disguise")
          for _, t in ipairs(c.targets) do
            check(t.ref ~= c.start.beside, "start beside a target")
            check(t.disguise.kind ~= "suit", "suit condition after a start in disguise")
            check(t.disguise.outfit ~= c.start.outfit, "condition in the start's own outfit")
            local dx, dz = t.x - c.start.x, t.z - c.start.z
            check(dx * dx + dz * dz >= 1500 * 1500, "start near a target")
          end
          check(c.start.beside > 2, "start beside a story target")
          check(c.start.beside % 3 ~= 0, "start beside an armed guard")
          check(c2.start.beside == c.start.beside and c2.start.angle == c.start.angle, "start deterministic")
        end
        if s.loadout then check(c.loadout and #c.loadout >= 1, "a loadout") else check(c.loadout == nil, "no loadout") end
        check(c.shuffle == s.items, "shuffle follows the switch")
        if not s.items then check(#c.extras == 0, "no extras without items") end
        counts[di] = counts[di] + 1
      end
    end
  end
end
if failures > 0 then
  io.stderr:write(string.format("%d check(s) failed\n", failures))
  os.exit(1)
end
-- Complications turned off never come up.
local only = {}
for _, c in ipairs(Rules.COMPLICATIONS) do
  if c.id ~= "no_alarms" then only[c.id] = true end
end
for id, level in pairs(Levels) do
  for seed = 1, 20 do
    local s = Codes.settings("extreme", 5, only)
    local c = Generate.build(id, level, scene(), seed * 7919, s, Codes.encode(id, seed, s))
    check(#c.complications == 1 and c.complications[1].id == "no_alarms", id .. " only the complication left on")
  end
end

check(disguised > 0, "some starts in disguise")

-- A suit-safe spot can still be dangerous. Screen even off-map actors.
do
  local snap = scene()
  for _, a in ipairs(snap.actors) do a.outfit = "" end
  local spot = { x = -5000, y = 0, z = 0, room = "Outside" }
  local level = { starts = { spot } }
  local function start()
    return Generate.build("M06", level, snap, 42, Codes.settings("normal", 1), "test").start
  end
  check(start() == spot, "safe suit start")
  local hazard = { ref = 99, x = -3600, y = 0, z = 0, alive = true, role = "civilian",
    name = "Targets!AssassinCostumeMale_01!AssassinMale_01" }
  snap.actors[#snap.actors + 1] = hazard
  check(not start(), "reject nearby assassin even without a weapon")
  hazard.name, hazard.x, hazard.role = "Officer", -4400, "police"
  check(not start(), "reject nearby police")
  hazard.role, hazard.weapon_class = "civilian", "pistol"
  check(not start(), "reject nearby firearm")
  hazard.alive = false
  check(start() == spot, "dead actors pose no threat")
  snap.cameras = { { online = true, x = -5000, y = 0, z = 0 } }
  check(not start(), "no unsafe fallback in view of a camera")
  -- The range is in metres: 20 reach 2000 units.
  snap.cameras = { { online = true, x = -3200, y = 0, z = 0, range = 20 } }
  check(not start(), "reject a camera whose range reaches the start")
  snap.cameras[1].range = 10
  check(start() == spot, "a camera out of range poses no threat")
end

-- Exercise the actual start, report and scene callbacks with a small host.
do
  local Apply = require("apply")
  local events, state, moves = {}, nil, {}
  local osd, paused, floor, outfit = true, false, false, false
  local player = { ref = 1, x = 70, y = 0, z = 0, alive = true }
  local function noop() end
  obm = {
    on = function(name, callback) events[name] = callback end,
    log = noop, scripts = { hook_api = noop, on_message = noop }, actions = { clear = noop },
    mission = { set_custom_rules = noop, hold = noop, release = noop, level_time = function() return 1 end },
    world = {
      player = function() return player end,
      raycast = function(_, y, _, _, y2) if floor and y > y2 then return { y = 0 } end end,
      set_pos = function(_, x) moves[#moves + 1] = x return true end,
    },
    player = { set_disguise = function() return outfit end },
    time = { pause = function(value) paused = value end, now = function() return 1 end },
    hud = { osd_visible = function() return osd end, set_osd_visible = function(value) osd = value end },
    camera = { clear_override = noop }, task = { run = noop }, input = { binding_pressed = noop },
    rating = { live = noop },
  }
  local contract = { start = { x = 0, y = 0, z = 0, angle = 0, outfit = "Waiter" }, extras = {}, code = "test" }
  local function apply() return Apply.start(contract, {}, "custom") end
  check(not apply().original_start and #moves == 0, "no move without a floor")
  floor = true
  check(not apply().original_start and #moves == 0, "no move when disguise fails")
  outfit = true
  local result = apply()
  check(result.original_start == player and moves[1] == 220, "valid start on open floor")
  package.loaded.ui = {}
  package.loaded.dev = { register = function(s) state = s end }
  dofile("port/builtin_mods/randomiser/scripts/main.lua")
  events.init()
  state.phase, state.contract, state.photos = "playing", contract, { active = true }
  state.original_start, player.trespassing = result.original_start, true
  state.pending_finish = "test failure"
  events.frame(0.01)
  check(moves[2] == player.x and not state.original_start, "leave a restricted start during the cover")
  check(paused and not osd and state.phase == "report", "report hides OSD")
  events.scene_unload()
  check(osd and not paused, "leaving report restores HUD and time")
  state.dossier = false
  events.scene_loaded("m06_Main")
  check(state.dossier and state.phase == "pending", "restart opens the dossier")
  state.photos = { active = true, osd = false }
  events.shutdown()
  check(not osd and not state.photos, "interrupted photos restore the prior hidden OSD")
end
-- Extreme gives a disguise too, short of the few contracts that leave none.
check(extreme_both >= extreme_all * 0.8, string.format("Extreme disguises: %d of %d", extreme_both, extreme_all))
if failures > 0 then
  io.stderr:write(string.format("%d check(s) failed\n", failures))
  os.exit(1)
end
print(string.format("randomiser: %d easy, %d normal, %d hard, %d extreme contracts (%d of %d extreme targets in a set "
  .. "disguise), %d starts in disguise", counts[1], counts[2], counts[3], counts[4], extreme_both, extreme_all, disguised))
