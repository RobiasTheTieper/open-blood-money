-- Builds a contract from a seed, the settings, the level's curated data and a
-- snapshot of the scene. Nothing here changes the world (apply.lua does), so
-- the briefing can show and reroll contracts before the mission starts.
--
-- Every part draws from its own random stream, and every list it draws from
-- is sorted first, so a code gives the same contract on every machine.

local Rng = require("rng")
local Names = require("names")
local Rules = require("rules")

local Generate = {}

local FIREARM_CLASSES = { pistol = true, smg = true, shotgun = true, rifle = true, sniper = true }

-- Where an extra tool may be laid: beside the level's loose weapons and tools.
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
local DETONATOR = "Equip_BombRemote_01"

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

-- The first template of a tool class the scene has loaded.
local function tool_template(snap, class)
  for _, name in ipairs(TOOLS[class] or {}) do
    if snap.template_set[name] then return name end
  end
  return nil
end

-- People who can be targets or sources of disguises and guns: alive, human,
-- on the pause map (so in play) and not excluded by the level's data.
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

local function is_story_target(actor)
  return actor.role == "target" or actor.role == "optional_target"
end

local function describe(actor)
  return {
    ref = actor.ref,
    name = actor.name,
    codename = Names.person(actor.name),
    outfit = actor.outfit,
    outfit_label = Names.outfit(actor.outfit),
    area = Names.area(actor.room),
    armed_label = Names.armed(actor.weapon_class),
    x = actor.x, y = actor.y, z = actor.z,
  }
end

-- Picks n people, spread out and unalike: each pick avoids the rooms, the 8 m
-- around and the outfits of the earlier ones while it can.
local function pick_spread(rng, list, n)
  local pool, chosen = {}, {}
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

-- Loose items that lie in the level, reachable.
local function loose_item_usable(item)
  return not item.owned and item.state == 1 and not (item.x == 0 and item.z == 0)
    and not item.name:find("Controllers!", 1, true)
end

-- What 47 can get hold of without help: loose items, guns carried by people
-- in play, and (when the loadout is his own) his starting inventory.
local function available_classes(snap, pool, use_inventory)
  local have = {}
  for _, item in ipairs(snap.items) do
    if loose_item_usable(item) then have[item.class] = true end
  end
  for _, a in ipairs(pool) do
    if a.weapon_class ~= "" then have[a.weapon_class] = true end
  end
  if use_inventory then
    for _, item in ipairs(snap.inventory) do have[item.class] = true end
  end
  for class in pairs(FIREARM_CLASSES) do
    if have[class] then have.firearm = true end
  end
  return have
end

local function build_complications(rng, settings, level, snap, targets)
  local options = {}
  for _, c in ipairs(Rules.COMPLICATIONS) do
    if not c.requires or c.requires(snap) then options[#options + 1] = c end
  end
  rng:shuffle(options)
  local list, chosen = {}, {}
  for _, c in ipairs(options) do
    if #list >= settings.complications then break end
    local clash = false
    for id in pairs(c.clashes or {}) do
      if chosen[id] then clash = true end
    end
    for _, prev in ipairs(list) do
      local def = Rules.complication(prev.id)
      if def.clashes and def.clashes[c.id] then clash = true end
    end
    if not clash then
      chosen[c.id] = true
      local entry = { id = c.id, label = c.label, desc = c.desc, state = "ok" }
      if c.id == "time_limit" then
        entry.seconds = (level.minutes or 10) * 60 + #targets * 90
      end
      list[#list + 1] = entry
    end
  end
  return list
end

-- A kill method and a disguise per target, none that a complication rules
-- out, and only what 47 can get: a method's tool from the level or the
-- loadout, and an outfit someone other than the target wears.
local function build_conditions(rng, settings, pool, targets, complications, have, can_provide)
  local banned, no_pacify = {}, false
  for _, c in ipairs(complications) do
    if c.id == "no_pacify" then no_pacify = true end
    for k in pairs(Rules.complication(c.id).bans or {}) do banned[k] = true end
  end
  local outfit_holders, outfits = {}, {}
  for _, a in ipairs(pool) do
    if a.outfit ~= "" and a.outfit ~= "HitmanTemplate" then
      if not outfit_holders[a.outfit] then
        outfit_holders[a.outfit] = {}
        outfits[#outfits + 1] = a.outfit
      end
      outfit_holders[a.outfit][a.ref] = true
    end
  end
  table.sort(outfits)

  local used = {}
  for _, t in ipairs(targets) do
    local method = "any"
    local disguise = { kind = "any" }
    if settings.conditions ~= "off" then
      local choice = rng:weighted(Rules.METHODS, function(m)
        if m.id == "any" or banned[m.id] then return 0 end
        if m.only_if_present then
          if not have[m.needs] then return 0 end
        elseif m.needs and not have[m.needs] and not can_provide(m.needs) then
          return 0
        end
        return m.weight / (used[m.id] and 4 or 1)
      end)
      method = choice and choice.id or "any"
      used[method] = true
      local roll = rng:float()
      if roll < 0.25 then
        disguise = { kind = "suit" }
      elseif roll < 0.55 and not banned.outfit and not no_pacify then
        local valid = {}
        for _, outfit in ipairs(outfits) do
          local holders = outfit_holders[outfit]
          local someone_else = false
          for ref in pairs(holders) do
            if ref ~= t.ref then someone_else = true end
          end
          if outfit ~= t.outfit and someone_else then valid[#valid + 1] = outfit end
        end
        if #valid > 0 then disguise = { kind = "outfit", outfit = rng:pick(valid) } end
      end
    end
    disguise.label = disguise.kind == "any" and "Any disguise" or disguise.kind == "suit" and "In 47's suit"
      or ("As " .. Names.outfit(disguise.outfit))
    t.method = method
    t.method_label = Rules.method(method).label
    t.disguise = disguise
  end
end

function Generate.build(level_id, level, snap, seed, settings, code)
  local contract = {
    level = level_id, title = level.title, seed = seed, settings = settings, code = code,
    targets = {}, complications = {}, extras = {}, loadout = nil, start = nil, exits = {},
  }
  local pool = candidates(snap, level)

  -- Targets: new people, spread out; the story's own targets step aside.
  local others = {}
  for _, a in ipairs(pool) do
    if not is_story_target(a) then others[#others + 1] = a end
  end
  for _, a in ipairs(pick_spread(Rng.stream(seed, "targets"), others, settings.targets)) do
    contract.targets[#contract.targets + 1] = describe(a)
  end

  -- Complications, then kill conditions that do not clash with them.
  contract.complications = build_complications(Rng.stream(seed, "complications"), settings, level, snap,
    contract.targets)
  local no_shots = false
  for _, c in ipairs(contract.complications) do
    if c.id == "no_shots" then no_shots = true end
  end
  local have = available_classes(snap, pool, not settings.loadout)
  local function can_provide(class)
    local tool = class == "firearm" and "pistol" or class
    return (settings.loadout or settings.items) and tool_template(snap, tool) ~= nil
  end
  build_conditions(Rng.stream(seed, "conditions"), settings, pool, contract.targets, contract.complications,
    have, can_provide)

  -- Tools the conditions need that the level does not offer.
  local needed = {}
  for _, t in ipairs(contract.targets) do
    local method = Rules.method(t.method)
    if method.needs and not have[method.needs] then
      needed[method.needs == "firearm" and "pistol" or method.needs] = true
    end
  end

  -- Start and exit: a start away from the targets and the cameras, and one
  -- exit away from it; or the mission's own start and any exit.
  local srng = Rng.stream(seed, "start")
  if settings.start_exit and #(level.starts or {}) > 0 then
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
  if settings.start_exit and #exits > 1 then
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
  else
    local kit, given = {}, {}
    local function give(class)
      local template = tool_template(snap, class)
      if template and not given[template] then
        given[template] = true
        kit[#kit + 1] = { template = template, class = class }
        if class == "explosive" and snap.template_set[DETONATOR] then
          kit[#kit + 1] = { template = DETONATOR, class = "detonator" }
          has_detonator = true
        end
      end
    end
    for _, class in ipairs(sorted_keys(needed)) do give(class) end
    local extra = { "fiber_wire", "sedative", "poison", "lockpick", "explosive", "melee" }
    if not no_shots then extra[#extra + 1] = "pistol" end
    irng:shuffle(extra)
    for i = 1, irng:int(1, 2) do give(extra[i]) end
    table.sort(kit, function(a, b) return a.template < b.template end)
    contract.loadout = kit
    for _, k in ipairs(kit) do needed[k.class] = nil end
  end

  -- Items: the shuffle, and tools laid beside the level's loose items: the
  -- ones the conditions still need, then a few more.
  contract.shuffle = settings.items
  if settings.items then
    local slots = {}
    for _, item in ipairs(snap.items) do
      if loose_item_usable(item) and SHUFFLE_CLASSES[item.class] then
        slots[#slots + 1] = { x = item.x, y = item.y, z = item.z }
      end
    end
    for _, s in ipairs(level.starts or {}) do slots[#slots + 1] = { x = s.x, y = s.y, z = s.z } end
    irng:shuffle(slots)
    local classes = sorted_keys(needed)
    local fill = { "poison", "sedative", "melee", "lockpick", "explosive" }
    if not no_shots then fill[#fill + 1] = "pistol" end
    irng:shuffle(fill)
    for _, class in ipairs(fill) do
      if #classes >= 2 + #contract.targets then break end
      classes[#classes + 1] = class
    end
    for i, class in ipairs(classes) do
      local template, slot = tool_template(snap, class), slots[i]
      if template and slot then
        local angle = irng:float() * math.pi * 2
        local reach = 50 + irng:float() * 40
        local pair = class == "explosive" and not has_detonator and snap.template_set[DETONATOR] ~= nil
        contract.extras[#contract.extras + 1] = {
          template = template, pair_detonator = pair,
          x = slot.x + math.cos(angle) * reach, y = slot.y, z = slot.z + math.sin(angle) * reach,
          ax = slot.x, ay = slot.y, az = slot.z,
        }
        if pair then has_detonator = true end
      end
    end
  end
  return contract
end

return Generate
