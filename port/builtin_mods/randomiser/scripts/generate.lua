-- Builds a contract from a seed, the settings, the level's curated data and a
-- snapshot of the scene. Nothing here changes the world (apply.lua does), so
-- the briefing can preview, edit and reroll contracts before the mission starts.
--
-- Every layer draws from its own deterministic random stream, and every list
-- it draws from is sorted first, so a code gives the same contract on every
-- machine.

local Rng = require("rng")
local Names = require("names")
local Rules = require("rules")

local Generate = {}

local FIREARM_CLASSES = { pistol = true, smg = true, shotgun = true, rifle = true, sniper = true }

-- What the item shuffle moves: weapons and tools, never keys, food, mission
-- items or containers the level's scripts look for.
local SHUFFLE_CLASSES = {
  pistol = true, smg = true, shotgun = true, rifle = true, sniper = true, melee = true, poison = true,
  sedative = true, explosive = true, lockpick = true, equipment = true, ammo = true,
}

-- The tools 47 may be handed or find lying around, by class, in order of
-- preference.
local TOOLS = {
  fiber_wire = { "CC_FiberWire_01" },
  poison = { "CC_Syringe_Poison_01" },
  sedative = { "CC_Syringe_Anastetic_01" },
  pistol = { "Custom_Pistol", "Gun_HKusp_Silenced_01", "Gun_HKusp_01", "Gun_Deagle_01", "Gun_Bull_01" },
  explosive = { "Equip_Bomb_01" },
  lockpick = { "Equip_LockPick_01", "Equip_LockPick_02", "Equip_LockPick_03" },
  melee = { "CC_Knife_Kitchen_01", "CC_Hammer_01", "CC_Knife_Bowie_01", "CC_Screwdriver_01", "CC_MeatCleaver_01" },
}

-- People the level holds back for later (reinforcements waiting off the map).
local NEVER = { "!Backup!", "Reinforcement" }

local function by_name(a, b)
  if a.name ~= b.name then return a.name < b.name end
  return a.ref < b.ref
end

local function dist(a, b)
  local dx, dy, dz = a.x - b.x, (a.y - b.y) * 2, a.z - b.z
  return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function matches_any(name, patterns)
  for _, pattern in ipairs(patterns or {}) do
    if name:find(pattern) then return true end
  end
  return false
end

local function sorted_keys(map)
  local keys = {}
  for k in pairs(map) do keys[#keys + 1] = k end
  table.sort(keys)
  return keys
end

-- What the scene looks like when the mission starts.
function Generate.snapshot()
  local snap = {
    actors = obm.world.actors(),
    items = obm.world.items(),
    templates = obm.world.item_templates(),
    icons = obm.world.map_icons(),
    player = obm.world.player(),
    inventory = obm.player.inventory(),
    cameras = obm.world.cameras(),
  }
  table.sort(snap.actors, by_name)
  table.sort(snap.items, by_name)
  table.sort(snap.templates, by_name)
  snap.template_set = {}
  for _, t in ipairs(snap.templates) do snap.template_set[t.name] = t end
  return snap
end

-- The first template of a tool class the scene loads.
local function tool_template(snap, class)
  for _, name in ipairs(TOOLS[class] or {}) do
    if snap.template_set[name] then return name end
  end
  return nil
end

-- People who can be targets or reachable sources of disguises/weapons: alive,
-- human, on the pause map (so active in the level) and not excluded.
local function candidates(snap, level)
  local on_map, any_people = {}, false
  for _, icon in ipairs(snap.icons) do
    on_map[icon.ref] = true
    any_people = any_people or icon.kind == "person"
  end
  local out = {}
  for _, a in ipairs(snap.actors) do
    if a.species == "human" and a.alive and (on_map[a.ref] or not any_people)
      and not matches_any(a.name, level.exclude) and not matches_any(a.name, NEVER) then
      out[#out + 1] = a
    end
  end
  return out
end

local function is_stock(actor)
  return actor.role == "target" or actor.role == "optional_target"
end

local function describe(actor)
  local area = Names.area(actor.room)
  return {
    ref = actor.ref,
    name = actor.name,
    codename = Names.person(actor.name),
    outfit = actor.outfit,
    outfit_label = Names.outfit(actor.outfit),
    room = actor.room,
    area = area,
    start_area = area,
    role = actor.role == "target" and "vip" or actor.role,
    role_label = Names.role(actor.role),
    weapon_class = actor.weapon_class,
    armed_label = Names.armed(actor.weapon_class),
    armed_text = Names.armed(actor.weapon_class) and ("Carries " .. Names.armed(actor.weapon_class)) or "Unarmed",
    x = actor.x, y = actor.y, z = actor.z,
    stock = is_stock(actor),
  }
end

-- Picks n people from list, spread out and unalike: a new pick avoids the
-- rooms, the 8 m around and the outfits of earlier ones while it can.
local function pick_spread(rng, list, n, chosen)
  chosen = chosen or {}
  local pool = {}
  for _, a in ipairs(list) do pool[#pool + 1] = a end
  rng:shuffle(pool)
  for _, strict in ipairs({ true, false }) do
    for _, a in ipairs(pool) do
      if #chosen >= n then break end
      local ok = true
      for _, c in ipairs(chosen) do
        if c.ref == a.ref or (strict and (c.room == a.room or dist(c, a) < 800
          or Names.outfit(c.outfit) == Names.outfit(a.outfit))) then
          ok = false
          break
        end
      end
      if ok then chosen[#chosen + 1] = a end
    end
  end
  return chosen
end

-- Mystery: one target among suspects alike enough that the clues are needed.
-- Each clue keeps its key and expected value so live suspect inspection can
-- check every suspect directly against the clues.
local CLUE_KINDS = {
  { key = "outfit_label",
    text = function(t) return "Wears: " .. t.outfit_label end },
  { key = "start_area",
    text = function(t) return "Last seen in: " .. t.start_area end },
  { key = "role_label",
    text = function(t) return "Role: " .. t.role_label:sub(1, 1):upper() .. t.role_label:sub(2) end },
  { key = "armed_text",
    text = function(t) return t.armed_text end },
}

local function build_mystery(rng, pool, count)
  local target = pick_spread(rng, pool, 1)[1]
  if not target then return nil end
  local t = describe(target)
  -- Suspects some clue can rule out, the most alike first.
  local alike = {}
  for _, a in ipairs(pool) do
    if a.ref ~= target.ref then
      local d = describe(a)
      local differs = false
      for _, kind in ipairs(CLUE_KINDS) do
        if d[kind.key] ~= t[kind.key] then differs = true end
      end
      local score = (d.outfit_label == t.outfit_label and 2 or 0) + (d.role_label == t.role_label and 1 or 0)
        + (d.start_area == t.start_area and 1 or 0) + (d.armed_text == t.armed_text and 0.5 or 0)
      if differs then alike[#alike + 1] = { actor = a, desc = d, score = score + rng:float() } end
    end
  end
  table.sort(alike, function(a, b) return a.score > b.score end)
  -- One who shares the target's area, one its outfit and one its role, so no
  -- single clue gives the target away; then the most alike.
  local suspects, taken = { t }, {}
  for _, key in ipairs({ "start_area", "outfit_label", "role_label" }) do
    for i, entry in ipairs(alike) do
      if #suspects > count then break end
      if not taken[i] and entry.desc[key] == t[key] then
        taken[i] = true
        suspects[#suspects + 1] = entry.desc
        break
      end
    end
  end
  for i, entry in ipairs(alike) do
    if #suspects > count then break end
    if not taken[i] then
      taken[i] = true
      suspects[#suspects + 1] = entry.desc
    end
  end
  -- Clues, the most telling first, until only the target fits (and at least 2
  -- clues when possible, so observation feels investigative).
  local clues, remaining = {}, {}
  for i = 2, #suspects do remaining[#remaining + 1] = suspects[i] end
  local kinds = {}
  for _, k in ipairs(CLUE_KINDS) do kinds[#kinds + 1] = k end
  rng:shuffle(kinds)
  while (#remaining > 0 or #clues < 2) and #kinds > 0 do
    local best, best_i, best_cut = nil, nil, -1
    for i, kind in ipairs(kinds) do
      local cut = 0
      for _, s in ipairs(remaining) do
        if s[kind.key] ~= t[kind.key] then cut = cut + 1 end
      end
      if cut > best_cut then best, best_i, best_cut = kind, i, cut end
    end
    if not best or (#remaining > 0 and best_cut == 0) then break end
    clues[#clues + 1] = { key = best.key, text = best.text(t), expected = t[best.key] }
    table.remove(kinds, best_i)
    local still = {}
    for _, s in ipairs(remaining) do
      if s[best.key] == t[best.key] then still[#still + 1] = s end
    end
    remaining = still
  end
  -- Suspects no clue tells apart from the target are dropped.
  local keep = { t }
  for i = 2, #suspects do
    local cleared = true
    for _, s in ipairs(remaining) do
      if s.ref == suspects[i].ref then cleared = false end
    end
    if cleared then keep[#keep + 1] = suspects[i] end
  end
  rng:shuffle(keep)
  return t, keep, clues
end

-- Loose items that are actually placed and reachable in the level.
local function loose_item_usable(item)
  return not item.owned and item.state == 1 and not (item.x == 0 and item.z == 0)
    and not item.name:find("Controllers!", 1, true)
end

-- What the player can get hold of without help: active loose items, guns
-- carried by reachable actors, or 47's starting inventory.
local function available_classes(snap, pool, use_inventory)
  local have = {}
  for _, item in ipairs(snap.items) do
    if loose_item_usable(item) then have[item.class] = true end
  end
  for _, a in ipairs(pool) do
    if a.alive and a.weapon_class ~= "" then have[a.weapon_class] = true end
  end
  if use_inventory then
    for _, item in ipairs(snap.inventory) do have[item.class] = true end
  end
  for class in pairs(FIREARM_CLASSES) do
    if have[class] then have.firearm = true end
  end
  return have
end

-- Whether 47 can be given a tool of a class (through the loadout or an item
-- placed in the level).
local function providable(snap, class)
  if class == "firearm" then return tool_template(snap, "pistol") ~= nil end
  return tool_template(snap, class) ~= nil
end

local function build_complications(rng, settings, level, snap, pool, targets)
  local list = {}
  local candidates_pool = {}
  for _, c in ipairs(Rules.COMPLICATIONS) do
    local ok = not c.requires or c.requires(snap, pool)
    if ok then candidates_pool[#candidates_pool + 1] = c end
  end
  rng:shuffle(candidates_pool)
  local chosen_ids = {}
  for _, c in ipairs(candidates_pool) do
    if #list >= settings.complications then break end
    local clash = false
    for id in pairs(c.comp_conflicts or {}) do
      if chosen_ids[id] then clash = true break end
    end
    for _, prev in ipairs(list) do
      local def = Rules.complication(prev.id)
      if def and def.comp_conflicts and def.comp_conflicts[c.id] then clash = true break end
    end
    if not clash then
      chosen_ids[c.id] = true
      local entry = { id = c.id, label = c.label, desc = c.desc, handicap = c.handicap, state = "ok" }
      if c.id == "time_limit" then
        entry.seconds = (level.minutes or 10) * 60 + #targets * 90
        entry.short = c.label
        entry.label = string.format("%s (%d:%02d)", c.label, entry.seconds // 60, entry.seconds % 60)
      elseif c.id == "limited_shots" then
        entry.max_shots = 3
        entry.short = c.label
      elseif c.id == "lookouts" then
        -- The guards nearest the targets, three at most.
        local scored = {}
        local taken = {}
        for _, t in ipairs(targets) do taken[t.ref] = true end
        for _, a in ipairs(pool) do
          if a.alive and a.role == "guard" and not taken[a.ref] then
            local near = math.huge
            for _, t in ipairs(targets) do near = math.min(near, dist(a, t)) end
            scored[#scored + 1] = { ref = a.ref, d = near + rng:float() }
          end
        end
        table.sort(scored, function(a, b) return a.d < b.d end)
        entry.refs = {}
        for j = 1, math.min(3, #scored) do entry.refs[#entry.refs + 1] = scored[j].ref end
      end
      list[#list + 1] = entry
    end
  end
  return list
end

local function build_conditions(rng, settings, pool, targets, complications, have, can_provide)
  local banned = {}
  local no_pacify = false
  for _, c in ipairs(complications) do
    if c.id == "no_pacify" then no_pacify = true end
    local def = Rules.complication(c.id)
    for k in pairs(def.conflicts or {}) do banned[k] = true end
  end
  -- Outfits worn by reachable actors in the level, counting how many people
  -- wear each so we only require disguises someone other than the target wears.
  local outfit_holders = {}
  local outfits = {}
  for _, a in ipairs(pool) do
    if a.alive and a.outfit ~= "" and a.outfit ~= "HitmanTemplate" then
      if not outfit_holders[a.outfit] then
        outfit_holders[a.outfit] = {}
        outfits[#outfits + 1] = a.outfit
      end
      outfit_holders[a.outfit][a.ref] = true
    end
  end
  table.sort(outfits)

  local function outfit_obtainable(outfit, target_ref)
    if no_pacify then return false end
    local holders = outfit_holders[outfit]
    if not holders then return false end
    for ref in pairs(holders) do
      if ref ~= target_ref then return true end
    end
    return false
  end

  local used = {}
  for _, t in ipairs(targets) do
    local method = "any"
    if settings.conditions ~= "off" and not rng:chance(0.15) then
      local choice = rng:weighted(Rules.METHODS, function(m)
        if m.id == "any" or banned[m.id] then return 0 end
        if m.only_if_present then
          if not m.needs or not have[m.needs] then return 0 end
        elseif m.needs and not have[m.needs] and not can_provide(m.needs) then
          return 0
        end
        return m.weight / (used[m.id] and 4 or 1)
      end)
      method = choice and choice.id or "any"
      used[method] = true
    end
    local disguise = { kind = "any" }
    if settings.conditions ~= "off" then
      local roll = rng:float()
      if roll < 0.25 then
        disguise = { kind = "suit" }
      elseif roll < 0.55 and not banned.outfit and #outfits > 0 then
        local valid = {}
        for _, outfit in ipairs(outfits) do
          if outfit ~= t.outfit and outfit_obtainable(outfit, t.ref) then
            valid[#valid + 1] = outfit
          end
        end
        if #valid > 0 then
          disguise = { kind = "outfit", outfit = rng:pick(valid) }
        end
      end
    end
    if banned.outfit and disguise.kind == "outfit" then disguise = { kind = "any" } end
    disguise.label = disguise.kind == "any" and "Any disguise" or disguise.kind == "suit" and "In 47's suit"
      or ("As " .. Names.outfit(disguise.outfit))
    t.method = method
    t.method_label = Rules.method(method).label
    t.disguise = disguise
  end
end

-- Positions where an extra item can lie: near active loose weapons and tools,
-- and near the level's public start spots.
local function item_slots(snap, level)
  local slots = {}
  for _, item in ipairs(snap.items) do
    if loose_item_usable(item) and SHUFFLE_CLASSES[item.class] then
      slots[#slots + 1] = { x = item.x, y = item.y, z = item.z }
    end
  end
  for _, s in ipairs(level.starts or {}) do slots[#slots + 1] = { x = s.x, y = s.y, z = s.z } end
  return slots
end

local function compute_max_score(contract)
  local total = #contract.targets * 1000 + 1000 -- targets + Silent Assassin bonus
  for _, t in ipairs(contract.targets) do
    if t.method ~= "any" then total = total + 500 end
    if t.disguise and t.disguise.kind ~= "any" then total = total + 500 end
  end
  for _, comp in ipairs(contract.complications) do
    total = total + (comp.handicap and 500 or 750)
  end
  return total
end

function Generate.build(level_id, level, snap, seed, preset_id, settings, code)
  local contract = {
    level = level_id, title = level.title, seed = seed, preset = preset_id, settings = settings, code = code,
    targets = {}, suspects = nil, clues = nil, complications = {}, extras = {}, weapons = {}, loadout = nil,
  }
  local pool = candidates(snap, level)

  -- Targets.
  local trng = Rng.stream(seed, "targets")
  if settings.mode == "mystery" then
    local others = {}
    for _, a in ipairs(pool) do
      if not is_stock(a) then others[#others + 1] = a end
    end
    local target, suspects, clues = build_mystery(trng, others, 3)
    if target then
      contract.targets = { target }
      contract.suspects = suspects
      contract.clues = clues
    end
  else
    local chosen = {}
    if settings.mode == "extra" then
      for _, a in ipairs(pool) do
        if is_stock(a) then chosen[#chosen + 1] = a end
      end
    end
    local others = {}
    for _, a in ipairs(pool) do
      if not is_stock(a) then others[#others + 1] = a end
    end
    local wanted = #chosen + settings.targets
    pick_spread(trng, others, wanted, chosen)
    for _, a in ipairs(chosen) do contract.targets[#contract.targets + 1] = describe(a) end
  end

  -- Complications, then kill conditions that do not clash with them.
  contract.complications = build_complications(Rng.stream(seed, "complications"), settings, level, snap, pool,
    contract.targets)
  local no_shots = false
  for _, c in ipairs(contract.complications) do
    if c.id == "no_shots" then no_shots = true end
  end

  local have = available_classes(snap, pool, not settings.loadout)
  local can_provide = function(class)
    return (settings.loadout or settings.items == "extras") and providable(snap, class)
  end
  build_conditions(Rng.stream(seed, "conditions"), settings, pool, contract.targets, contract.complications, have,
    can_provide)

  -- Tools the conditions need that the level does not offer.
  local needed = {}
  for _, t in ipairs(contract.targets) do
    local method = Rules.method(t.method)
    if method.needs and not have[method.needs] then
      needed[method.needs == "firearm" and "pistol" or method.needs] = true
    end
  end

  -- Start and exit.
  local srng = Rng.stream(seed, "start")
  if settings.start and level.starts and #level.starts > 0 then
    -- Away from the targets, and out of the security cameras' reach.
    local options = {}
    for _, s in ipairs(level.starts) do
      local fair = true
      for _, t in ipairs(contract.targets) do
        if dist(s, t) < 1500 then fair = false end
      end
      for _, cam in ipairs(snap.cameras) do
        if cam.online and math.abs(cam.y - s.y) < 400 and dist(s, cam) < math.max(cam.range or 0, 1200) then
          fair = false
        end
      end
      if fair then options[#options + 1] = s end
    end
    contract.start = srng:pick(#options > 0 and options or level.starts)
  end
  local exits = {}
  for _, e in ipairs(level.exits or {}) do exits[#exits + 1] = e end
  if #exits == 0 and snap.player then
    exits[1] = { x = snap.player.x, y = snap.player.y, z = snap.player.z, label = "Where you came in" }
  end
  if settings.exit and #exits > 1 then
    local from = contract.start or snap.player
    local options = {}
    for _, e in ipairs(exits) do
      if not from or dist(e, from) > 1500 then options[#options + 1] = e end
    end
    contract.exits = { srng:pick(#options > 0 and options or exits) }
  else
    contract.exits = exits
  end

  -- Loadout: the tools the conditions need, and one or two more.
  local irng = Rng.stream(seed, "items")
  local has_detonator = false
  if not settings.loadout then
    for _, item in ipairs(snap.inventory) do
      if item.class == "detonator" then has_detonator = true end
    end
  end
  if settings.loadout then
    local kit, given = {}, {}
    local function give(class)
      local template = tool_template(snap, class)
      if template and not given[template] then
        given[template] = true
        kit[#kit + 1] = { template = template, class = class }
        if class == "explosive" and snap.template_set["Equip_BombRemote_01"] then
          kit[#kit + 1] = { template = "Equip_BombRemote_01", class = "detonator" }
          has_detonator = true
        end
      end
    end
    for _, class in ipairs(sorted_keys(needed)) do give(class) end
    local extra = no_shots
      and { "fiber_wire", "sedative", "poison", "lockpick", "explosive", "melee" }
      or { "fiber_wire", "pistol", "sedative", "poison", "lockpick", "explosive", "melee" }
    irng:shuffle(extra)
    for i = 1, irng:int(1, 2) do give(extra[i]) end
    table.sort(kit, function(a, b) return a.template < b.template end)
    contract.loadout = kit
    for _, k in ipairs(kit) do needed[k.class] = nil end
  end

  -- Items: the shuffle, and extra tools placed in the level.
  contract.shuffle = settings.items ~= "off"
  if settings.items == "extras" then
    local slots = item_slots(snap, level)
    irng:shuffle(slots)
    local classes = sorted_keys(needed)
    local fill = no_shots
      and { "poison", "sedative", "melee", "lockpick", "explosive" }
      or { "poison", "sedative", "melee", "pistol", "lockpick", "explosive" }
    irng:shuffle(fill)
    for _, class in ipairs(fill) do
      if #classes >= 2 + #contract.targets then break end
      classes[#classes + 1] = class
    end
    for i, class in ipairs(classes) do
      local template = tool_template(snap, class)
      local slot = slots[i]
      if template and slot then
        local angle = irng:float() * math.pi * 2
        local reach = 50 + irng:float() * 40
        local pair_det = class == "explosive" and not has_detonator and snap.template_set["Equip_BombRemote_01"] ~= nil
        contract.extras[#contract.extras + 1] = {
          template = template, class = class,
          pair_detonator = pair_det,
          x = slot.x + math.cos(angle) * reach, y = slot.y, z = slot.z + math.sin(angle) * reach,
          ax = slot.x, ay = slot.y, az = slot.z,
        }
        if pair_det then has_detonator = true end
      end
    end
  end

  -- Guards' guns, from the guns the level already has.
  if settings.weapons then
    local wrng = Rng.stream(seed, "weapons")
    local guns, seen = {}, {}
    local function add(name, class)
      if FIREARM_CLASSES[class] and class ~= "sniper" and not seen[name] then
        seen[name] = true
        guns[#guns + 1] = name
      end
    end
    for _, a in ipairs(pool) do add(a.weapon, a.weapon_class) end
    for _, item in ipairs(snap.items) do
      if loose_item_usable(item) then add(item.template, item.class) end
    end
    table.sort(guns)
    if #guns > 1 then
      for _, a in ipairs(pool) do
        if a.alive and (a.role == "guard" or a.role == "police") and a.weapon ~= "" and wrng:chance(0.6) then
          contract.weapons[#contract.weapons + 1] = { ref = a.ref, template = wrng:pick(guns) }
        end
      end
    end
  end

  contract.max_score = compute_max_score(contract)
  return contract
end

return Generate
