-- Makes the world match a contract when the player presses START: roles on
-- the map, 47's start and loadout, the item shuffle and the extra tools, the
-- guards' guns and the complications' handicaps.

local Apply = {}

-- 47's starting gear the loadout replaces; coins and binoculars stay.
local LOADOUT_REPLACES = {
  fiber_wire = true, poison = true, sedative = true, explosive = true, detonator = true, pistol = true, smg = true,
  shotgun = true, rifle = true, sniper = true, melee = true, lockpick = true, ammo = true,
}
local SHUFFLE_CLASSES = {
  pistol = true, smg = true, shotgun = true, rifle = true, sniper = true, melee = true, poison = true,
  sedative = true, explosive = true, lockpick = true, equipment = true, ammo = true,
}

local function matches_any(name, patterns)
  for _, pattern in ipairs(patterns or {}) do
    if name:find(pattern) then return true end
  end
  return false
end

-- Where an extra item can lie near (x, z): not through a wall from its
-- anchor, and resting cleanly on the floor.
local function ground_point(extra)
  local x, z = extra.x, extra.z
  local eye = extra.ay + 40
  local hit = obm.world.raycast(extra.ax, eye, extra.az, x, eye, z)
  if hit and not hit.is_actor then
    local dx, dz = x - extra.ax, z - extra.az
    local len = math.sqrt(dx * dx + dz * dz)
    local keep = math.max(0, hit.dist - 25) / math.max(len, 1)
    x, z = extra.ax + dx * keep, extra.az + dz * keep
  end
  local down = obm.world.raycast(x, extra.ay + 80, z, x, extra.ay - 300, z)
  local y = (down and not down.is_actor) and down.y + 2 or extra.ay
  return x, y, z
end

-- The item shuffle: a random permutation of where the loose weapons and
-- tools lie, made of pairwise swaps.
local function shuffle_items(rng, level)
  local items = {}
  for _, item in ipairs(obm.world.items()) do
    if not item.owned and item.state == 1 and SHUFFLE_CLASSES[item.class] and not (item.x == 0 and item.z == 0)
      and not item.name:find("Controllers!", 1, true) and not matches_any(item.name, level.protect) then
      items[#items + 1] = item
    end
  end
  table.sort(items, function(a, b) return a.ref < b.ref end)
  local moved = 0
  for i = #items, 2, -1 do
    local j = rng:int(1, i)
    if j ~= i and obm.world.swap_items(items[i].ref, items[j].ref) then
      items[i], items[j] = items[j], items[i]
      moved = moved + 2
    end
  end
  return math.min(moved, #items)
end

function Apply.start(contract, level, settings, markers, rng)
  local result = { shuffled = 0, spawned = 0 }
  obm.mission.set_custom_rules(true)

  -- Roles: the story's targets step back unless they are on the contract, and
  -- the contract's targets show on the map unless markers are off.
  local on_contract = {}
  for _, t in ipairs(contract.targets) do on_contract[t.ref] = true end
  for _, a in ipairs(obm.world.actors()) do
    if (a.role == "target" or a.role == "optional_target") and not on_contract[a.ref] then
      obm.world.set_actor_role(a.ref, "vip")
    end
  end
  if contract.suspects == nil and markers ~= "none" then
    for _, t in ipairs(contract.targets) do obm.world.set_actor_role(t.ref, "target") end
  end

  local player = obm.world.player()
  if contract.start and player then
    obm.world.set_pos(player.ref, contract.start.x, contract.start.y, contract.start.z)
  end

  if contract.loadout then
    for _, item in ipairs(obm.player.inventory()) do
      if LOADOUT_REPLACES[item.class] then obm.player.remove_item(item.ref) end
    end
    for _, kit in ipairs(contract.loadout) do obm.player.give_item(kit.template) end
  end

  if contract.shuffle then result.shuffled = shuffle_items(rng, level) end
  for _, extra in ipairs(contract.extras) do
    local x, y, z = ground_point(extra)
    if obm.world.spawn_item(extra.template, x, y, z, rng:int(0, 359)) then
      result.spawned = result.spawned + 1
      if extra.pair_detonator then
        obm.world.spawn_item("Equip_BombRemote_01", x + 18, y, z + 12, rng:int(0, 359))
      end
    end
  end
  for _, w in ipairs(contract.weapons) do obm.world.set_actor_weapon(w.ref, w.template) end

  -- Combine any difficulty-based handicaps cleanly into one patch.
  local d = obm.difficulty.get()
  local diff_patch, has_diff = {}, false
  for _, c in ipairs(contract.complications) do
    if c.id == "lookouts" then
      for _, ref in ipairs(c.refs or {}) do obm.ai.set_enforcer(ref, true) end
    elseif c.id == "paranoid" and d then
      diff_patch.see_through_disguise_distance = (diff_patch.see_through_disguise_distance or d.see_through_disguise_distance) * 1.6
      diff_patch.see_through_disguise_speed = (diff_patch.see_through_disguise_speed or d.see_through_disguise_speed) * 1.6
      diff_patch.relaxed_vision_range = (diff_patch.relaxed_vision_range or d.relaxed_vision_range) * 1.25
      has_diff = true
    elseif c.id == "sharp_ears" and d then
      diff_patch.shot_hearing_range = (diff_patch.shot_hearing_range or d.shot_hearing_range) * 1.45
      diff_patch.footsteps_behind_range = (diff_patch.footsteps_behind_range or d.footsteps_behind_range) * 1.65
      diff_patch.run_suspicious_range = (diff_patch.run_suspicious_range or d.run_suspicious_range) * 1.5
      has_diff = true
    elseif c.id == "deadly_guards" and d then
      diff_patch.accuracy_modifier = (diff_patch.accuracy_modifier or d.accuracy_modifier) * 1.4
      diff_patch.rof_multiplier = (diff_patch.rof_multiplier or d.rof_multiplier) * 1.3
      diff_patch.aim_speed = (diff_patch.aim_speed or d.aim_speed) * 1.35
      diff_patch.headshots_against_hitman = true
      has_diff = true
    elseif c.id == "tough_targets" then
      for _, t in ipairs(contract.targets) do
        local a = obm.world.actor(t.ref)
        if a and a.alive then
          obm.world.set_actor_hp(t.ref, math.max(a.health * 2.0, 200))
        end
      end
    elseif c.id == "wounded" and player then
      obm.player.set_health(math.max(1, math.floor(player.health * 0.45)))
    end
  end
  if has_diff then obm.difficulty.set(diff_patch) end
  return result
end

-- What the contract changed that outlives the scene.
function Apply.stop()
  obm.actions.clear()
  obm.difficulty.reset()
end

return Apply
