-- What a contract can ask for, and how the mod checks it. Every rule here is
-- one the game can observe: actor_killed reports each death's cause, weapon,
-- whether it was a headshot and 47's disguise at the time, weapon_fired counts
-- shots, and obm.rating.live() tracks mission statistics.

local Rules = {}

local FIREARMS = { pistol = true, smg = true, shotgun = true, rifle = true, sniper = true }

-- Kill methods.
--   needs: a weapon class the player must be able to obtain (from the loadout,
--          the level's loose items or a reachable guard), or nil.
--   only_if_present: true for rarer weapons (shotgun, smg, rifle, sniper) that
--          should only be asked for when the scene/loadout already has them.
Rules.METHODS = {
  { id = "any", label = "Any method", weight = 0 },
  { id = "fiber_wire", label = "Fiber wire", needs = "fiber_wire", weight = 4,
    check = function(info) return info.cause == "fiber_wire" end },
  { id = "poison", label = "Poison", needs = "poison", weight = 3,
    check = function(info) return info.cause == "poison" end },
  { id = "accident", label = "Accident", weight = 2.5,
    check = function(info) return info.accident end },
  { id = "firearm", label = "Any firearm", needs = "firearm", weight = 2.5,
    check = function(info) return FIREARMS[info.cause] == true end },
  { id = "pistol", label = "Pistol", needs = "pistol", weight = 2,
    check = function(info) return info.cause == "pistol" end },
  { id = "headshot", label = "Headshot", needs = "firearm", weight = 2,
    check = function(info) return FIREARMS[info.cause] == true and info.headshot end },
  { id = "melee", label = "Melee weapon", needs = "melee", weight = 3,
    check = function(info) return info.cause == "melee" end },
  { id = "explosive", label = "Explosive", needs = "explosive", weight = 1,
    check = function(info) return info.cause == "explosive" end },
  { id = "shotgun", label = "Shotgun", needs = "shotgun", only_if_present = true, weight = 1.2,
    check = function(info) return info.cause == "shotgun" end },
  { id = "smg", label = "Submachine gun", needs = "smg", only_if_present = true, weight = 1.2,
    check = function(info) return info.cause == "smg" end },
  { id = "rifle", label = "Assault rifle", needs = "rifle", only_if_present = true, weight = 1.2,
    check = function(info) return info.cause == "rifle" end },
  { id = "sniper", label = "Sniper rifle", needs = "sniper", only_if_present = true, weight = 1.0,
    check = function(info) return info.cause == "sniper" end },
}

function Rules.method(id)
  for _, method in ipairs(Rules.METHODS) do
    if method.id == id then return method end
  end
  return Rules.METHODS[1]
end

function Rules.method_met(method_id, info)
  local method = Rules.method(method_id)
  if not method.check then return true end
  return info ~= nil and method.check(info) == true
end

function Rules.is_firearm(class)
  return FIREARMS[class] == true
end

-- Disguise conditions: { kind = "any" | "suit" | "outfit", outfit = raw name }.
function Rules.disguise_met(disguise, info)
  if disguise.kind == "any" then return true end
  if not info then return false end
  if disguise.kind == "suit" then return info.disguise_suit == true end
  return info.disguise == disguise.outfit
end

local NO_FIREARMS = {
  firearm = true, pistol = true, headshot = true, shotgun = true, smg = true, rifle = true, sniper = true,
}

-- Complications.
--   watch(live, base): checked every half second during play
--   at_exit(live): checked when 47 leaves
--   handicap: true for setup-only difficulty modifiers (cannot be broken)
--   conflicts: kill methods or disguise kinds this rule forbids
--   comp_conflicts: other complication ids that contradict or duplicate this one
--   requires(snap, pool): returns true when the scene supports this rule
Rules.COMPLICATIONS = {
  { id = "no_pacify", label = "No pacifications",
    desc = "Sedate, knock out or kill no one but the targets.",
    comp_conflicts = { targets_only = true } },
  { id = "targets_only", label = "Targets only",
    desc = "Kill no one but the targets, accidents included.",
    comp_conflicts = { no_pacify = true, silent_assassin = true } },
  { id = "no_witnesses", label = "No witnesses",
    desc = "No one may witness a kill or see a body being moved.",
    comp_conflicts = { silent_assassin = true },
    watch = function(live, base) return live.witnesses > base.witnesses and "A witness saw you" or nil end },
  { id = "no_bodies", label = "Bodies stay hidden",
    desc = "No body may be found.",
    comp_conflicts = { silent_assassin = true },
    watch = function(live, base) return live.bodies_found > base.bodies_found and "A body was found" or nil end },
  { id = "no_cameras", label = "Camera shy",
    desc = "Stay off the security cameras.",
    requires = function(snap)
      for _, cam in ipairs(snap.cameras or {}) do
        if cam.online then return true end
      end
      return false
    end,
    watch = function(live, base) return live.caught_on_tape > base.caught_on_tape and "Caught on camera" or nil end },
  { id = "suit_only", label = "Suit only",
    desc = "Never change out of 47's suit.",
    conflicts = { outfit = true },
    comp_conflicts = { one_disguise = true, no_cover_blown = true },
    watch = function(live, base) return live.suit_lost and not base.suit_lost and "You changed clothes" or nil end },
  { id = "one_disguise", label = "One disguise",
    desc = "Change disguises at most once during the contract.",
    comp_conflicts = { suit_only = true },
    watch = function(live, base)
      return (live.disguises_used or 0) > (base.disguises_used or 0) + 1 and "Changed disguises more than once" or nil
    end },
  { id = "no_cover_blown", label = "Clean cover",
    desc = "Never blow your disguise.",
    comp_conflicts = { suit_only = true, silent_assassin = true },
    watch = function(live, base)
      return (live.cover_blown or 0) > (base.cover_blown or 0) and "Your cover was blown" or nil
    end },
  { id = "no_alarms", label = "No alarms",
    desc = "Never set off an alarm.",
    watch = function(live, base) return live.alarms > base.alarms and "An alarm went off" or nil end },
  { id = "no_shots", label = "Silent hands",
    desc = "Never fire a gun.",
    conflicts = NO_FIREARMS,
    comp_conflicts = { limited_shots = true } },
  { id = "limited_shots", label = "Three rounds",
    desc = "Fire at most three shots during the contract.",
    comp_conflicts = { no_shots = true } },
  { id = "time_limit", label = "Against the clock",
    desc = "Eliminate all targets and reach the exit before time runs out." },
  { id = "silent_assassin", label = "Silent Assassin",
    desc = "Finish the contract with the Silent Assassin rating.",
    comp_conflicts = { targets_only = true, no_witnesses = true, no_bodies = true, no_cover_blown = true },
    at_exit = function(live) return not live.silent_assassin and "Not rated Silent Assassin" or nil end },
  { id = "lookouts", label = "Lookouts",
    desc = "Up to three guards near the targets keep watch. Stay out of their sight.",
    requires = function(snap, pool)
      local guards = 0
      for _, a in ipairs(pool or snap.actors or {}) do
        if a.alive and a.role == "guard" then guards = guards + 1 end
      end
      return guards >= 6
    end },
  { id = "paranoid", label = "Paranoid guards",
    desc = "Guards see through disguises sooner and from further away.",
    handicap = true },
  { id = "sharp_ears", label = "Sharp ears",
    desc = "Guards hear footsteps, running and gunshots from further away.",
    handicap = true },
  { id = "deadly_guards", label = "Deadly guards",
    desc = "Guards aim faster, fire more accurately and can land headshots.",
    handicap = true },
  { id = "tough_targets", label = "Armored targets",
    desc = "Targets take twice as much gunfire before falling. Stealth kills work normally.",
    handicap = true },
  { id = "wounded", label = "Wounded",
    desc = "47 starts the mission with less than half his health.",
    handicap = true },
}

function Rules.complication(id)
  for _, complication in ipairs(Rules.COMPLICATIONS) do
    if complication.id == id then return complication end
  end
  return nil
end

-- Letter grade for a completed contract based on score ratio and Silent Assassin.
function Rules.grade(score, max_score, success, silent_assassin)
  if not success then return "FAILED" end
  local ratio = max_score > 0 and (score / max_score) or 1
  if silent_assassin and ratio >= 0.98 then return "S+" end
  if ratio >= 0.90 then return "S" end
  if ratio >= 0.78 then return "A" end
  if ratio >= 0.62 then return "B" end
  if ratio >= 0.45 then return "C" end
  return "D"
end

return Rules
