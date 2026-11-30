-- Randomiser: a built-in gamemode that plays any main mission with randomised
-- targets, kill conditions, complications, start point, exit, loadout, items
-- and guard weapons, all from a shareable seed code.
--
-- Phases:
--   "idle"            not in a supported mission, or Randomiser is not active
--   "pending"         mission loaded, waiting ~1 s for scripts & map icons
--   "briefing"        paused pre-mission contract window (START / REROLL / edit)
--   "playing"         contract live
--   "paused_briefing" mid-mission contract overlay (F7 / briefing binding)
--   "results"         paused results screen (FINISH / REPLAY / NEW CONTRACT)
--   "done"            handing mission outcome back to the engine

local Codes = require("codes")
local Generate = require("generate")
local Apply = require("apply")
local Rules = require("rules")
local Rng = require("rng")
local Ui = require("ui")
local Names = require("names")
local Levels = require("levels")
local Dev = require("dev")

local GAMEMODE = "randomiser"
local CHECK_INTERVAL = 0.5
local MAX_RECENT = 12
local MAX_BOOKMARKS = 16
local EXIT_RADIUS = 320
local VANILLA_EXIT_MATCH = 650

local state = {
  phase = "idle",
  scene = nil,
  level = nil,
  snap = nil,
  contract = nil,
  last = nil,           -- { level, seed, preset, settings } kept across restarts
  dossier = true,
  strikes = 0,
  shots_fired = 0,
  elapsed = 0,
  start_time = 0,
  check_timer = 0,
  sedated = {},
  observed = {},        -- Mystery: ref -> { ruled_out = bool, checks = {...} }
  inspected = nil,      -- Mystery: suspect currently being observed on HUD
  all_dead = false,
  exit_reached = false,
  pending_finish = nil,
  results = nil,
  copied_until = 0,
  notice_shown = false,
  -- Persisted career statistics and history.
  runs = 0,
  completed = 0,
  silent_assassins = 0,
  streak = 0,
  best_streak = 0,
  best = {},
  recent = {},
  bookmarks = {},
}

local function active()
  return obm.gamemode.active() == GAMEMODE
end

local function markers_setting()
  local value = obm.config.get("markers", "Map and markers")
  if value == "None" then return "none" end
  if value == "Map only" then return "map" end
  return "all"
end

local function preset_setting()
  local title = obm.config.get("preset", "Contract")
  return Codes.preset_by_title(title).id
end

local function load_storage()
  local saved = obm.storage.read("stats")
  if type(saved) == "table" then
    state.runs = tonumber(saved.runs) or 0
    state.completed = tonumber(saved.completed) or 0
    state.silent_assassins = tonumber(saved.silent_assassins) or 0
    state.streak = tonumber(saved.streak) or 0
    state.best_streak = tonumber(saved.best_streak) or 0
    state.best = type(saved.best) == "table" and saved.best or {}
    state.recent = type(saved.recent) == "table" and saved.recent or {}
    state.bookmarks = type(saved.bookmarks) == "table" and saved.bookmarks or {}
  end
  local last = obm.storage.read("last_contract")
  if type(last) == "table" and type(last.level) == "string" and type(last.code) == "string" then
    local lvl, seed, preset_id, settings = Codes.decode(last.code)
    if lvl then
      state.last = { level = lvl, seed = seed, preset = preset_id, settings = settings }
    end
  end
end

local function save_storage()
  obm.storage.write("stats", {
    runs = state.runs,
    completed = state.completed,
    silent_assassins = state.silent_assassins,
    streak = state.streak,
    best_streak = state.best_streak,
    best = state.best,
    recent = state.recent,
    bookmarks = state.bookmarks,
  })
end

local function save_last()
  if state.last and state.contract then
    obm.storage.write("last_contract", { level = state.last.level, code = state.contract.code })
  else
    obm.storage.write("last_contract", {})
  end
end

local function record_recent(contract, score, success, sa)
  local entry = {
    code = contract.code,
    level = contract.level,
    title = contract.title,
    preset = contract.preset,
    score = score,
    success = success,
    sa = sa == true,
  }
  local out = { entry }
  for _, prev in ipairs(state.recent) do
    if prev.code ~= contract.code and #out < MAX_RECENT then
      out[#out + 1] = prev
    end
  end
  state.recent = out
end

local function is_bookmarked(code)
  for _, b in ipairs(state.bookmarks) do
    if b.code == code then return true end
  end
  return false
end

local function toggle_bookmark(contract)
  if not contract then return end
  for i, b in ipairs(state.bookmarks) do
    if b.code == contract.code then
      table.remove(state.bookmarks, i)
      save_storage()
      return
    end
  end
  table.insert(state.bookmarks, 1, {
    code = contract.code,
    level = contract.level,
    title = contract.title,
    preset = contract.preset,
  })
  while #state.bookmarks > MAX_BOOKMARKS do table.remove(state.bookmarks) end
  save_storage()
end

local function new_seed()
  state.runs = state.runs + 1
  save_storage()
  local now = math.floor(obm.time.now() * 1000000)
  return (now ~ (state.runs * 2654435761)) & 0xffffff
end

-- Makes the contract for this scene from the cached snapshot so switching
-- presets or custom settings in the briefing is instant and deterministic.
local function make_contract(seed, preset_id, settings)
  local level = Levels[state.level]
  if not state.snap then state.snap = Generate.snapshot() end
  local code = Codes.encode(state.level, seed, preset_id, settings)
  state.contract = Generate.build(state.level, level, state.snap, seed, preset_id, settings, code)
  state.last = { level = state.level, seed = seed, preset = preset_id, settings = settings }
  save_last()
  obm.log(string.format("contract %s: %d targets, %d complications", code, #state.contract.targets,
    #state.contract.complications))
  for _, t in ipairs(state.contract.targets) do
    obm.log(string.format("  target %s (%s, ref %d) at %.0f, %.0f, %.0f", t.codename, t.name, t.ref, t.x, t.y, t.z))
  end
end

local function first_contract()
  local typed = obm.config.get("seed", "")
  if typed ~= "" then
    local level, seed, preset_id, settings = Codes.decode(typed)
    if level == state.level then
      make_contract(seed, preset_id, settings)
      return
    end
    state.code_error = level and ("The code in the settings is for " .. level) or ("Seed setting: " .. tostring(seed))
  end
  if state.last and state.last.level == state.level then
    make_contract(state.last.seed, state.last.preset, state.last.settings)
    return
  end
  local preset_id = preset_setting()
  make_contract(new_seed(), preset_id, Codes.settings_for(preset_id, obm.config))
end

local function strict()
  return state.contract.settings.conditions == "required"
end

local function find_target(ref)
  for _, t in ipairs(state.contract.targets) do
    if t.ref == ref then return t end
  end
  return nil
end

local function complication(id)
  for _, c in ipairs(state.contract.complications) do
    if c.id == id then return c end
  end
  return nil
end

local function near_contract_exit(player, radius)
  if not player or not state.contract then return false end
  local r2 = radius * radius
  for _, e in ipairs(state.contract.exits) do
    local dx, dz = e.x - player.x, e.z - player.z
    local dy = e.y - player.y
    if dx * dx + dz * dz <= r2 and math.abs(dy) <= 300 then return true end
  end
  return false
end

-- Ends the contract: the results window, then FINISH / REPLAY / NEW CONTRACT.
local function finish(success, reason)
  if state.phase ~= "playing" then return end
  local c = state.contract
  local live = obm.rating.live() or {}
  local lines = {}
  local score = 0
  for _, t in ipairs(c.targets) do
    local status = t.dead and "eliminated" or "alive"
    lines[#lines + 1] = { text = string.format("%s: %s", t.codename, status), ok = t.dead }
    if t.dead then score = score + 1000 end
    local info = t.info
    if t.method ~= "any" then
      local ok = t.dead and Rules.method_met(t.method, info)
      if ok then score = score + 500 end
      lines[#lines + 1] = {
        muted = true,
        text = string.format("   %s: %s (%s)", t.method_label, ok and "met" or "missed",
          info and Names.cause(info) or "no kill reported"),
      }
    end
    if t.disguise.kind ~= "any" then
      local ok = t.dead and Rules.disguise_met(t.disguise, info)
      if ok then score = score + 500 end
      lines[#lines + 1] = {
        muted = true,
        text = string.format("   %s: %s (wearing %s)", t.disguise.label,
          ok and "met" or "missed", info and Names.outfit(info.disguise) or "?"),
      }
    end
  end
  for _, comp in ipairs(c.complications) do
    local kept = comp.state ~= "broken"
    if kept then score = score + (comp.handicap and 500 or 750) end
    lines[#lines + 1] = {
      text = string.format("%s: %s%s", comp.label, kept and "kept" or "broken",
        comp.reason and (" (" .. comp.reason .. ")") or ""),
    }
  end
  if c.suspects then
    lines[#lines + 1] = { text = string.format("Wrong suspect strikes: %d", state.strikes) }
    score = score - 500 * state.strikes
  end
  if live.silent_assassin then
    score = score + 1000
    lines[#lines + 1] = { text = "Silent Assassin bonus: +1000" }
  end
  if not success then score = 0 end
  score = math.max(0, score)
  local best = success and score > (state.best[c.code] or 0)
  if success then
    state.completed = state.completed + 1
    state.streak = state.streak + 1
    if state.streak > state.best_streak then state.best_streak = state.streak end
    if live.silent_assassin then state.silent_assassins = state.silent_assassins + 1 end
    if best then state.best[c.code] = score end
  else
    state.streak = 0
  end
  record_recent(c, score, success, live.silent_assassin)
  save_storage()
  local grade = Rules.grade(score, c.max_score or score, success, live.silent_assassin == true)
  state.results = {
    success = success, reason = reason, lines = lines, score = score, max_score = c.max_score or score,
    grade = grade, best = best, time = state.elapsed, rating = live.rating,
    silent_assassin = live.silent_assassin == true,
  }
  state.phase = "results"
  obm.time.pause(true)
  obm.ui.set_visible(true)
end

local function break_rule(id, reason)
  local comp = complication(id)
  if not comp or comp.state == "broken" then return end
  comp.state = "broken"
  comp.reason = reason
  obm.mission.show_warning(string.upper(comp.label .. " broken: " .. reason), false)
  if strict() then state.pending_finish = { success = false, reason = comp.label .. ": " .. reason } end
end

local function on_target_down(t, info)
  t.dead = true
  t.info = info
  t.ok = Rules.method_met(t.method, info) and Rules.disguise_met(t.disguise, info)
  if t.ok == false and strict() then
    state.pending_finish = { success = false, reason = t.codename .. " was not killed as required" }
  elseif t.method ~= "any" or t.disguise.kind ~= "any" then
    obm.mission.show_info(t.ok and "TARGET DOWN - CONDITIONS MET" or "TARGET DOWN - CONDITIONS MISSED", true)
  else
    obm.mission.show_info("TARGET ELIMINATED", true)
  end
end

local function register_exits()
  for i, e in ipairs(state.contract.exits) do
    obm.actions.register("randomiser_exit_" .. i,
      { label = "LEAVE", x = e.x, y = e.y, z = e.z, radius = EXIT_RADIUS, key = "E" },
      function()
        state.exit_reached = true
      end)
  end
end

local function check_all_dead()
  for _, t in ipairs(state.contract.targets) do
    if not t.dead then return false end
  end
  return true
end

local function start_contract()
  state.briefing_frames = 0
  local level = Levels[state.level]
  local result = Apply.start(state.contract, level, state.contract.settings, markers_setting(),
    Rng.stream(state.contract.seed, "apply"))
  obm.log(string.format("contract started: %d items moved, %d placed", result.shuffled, result.spawned))
  state.phase = "playing"
  state.strikes = 0
  state.shots_fired = 0
  state.start_time = obm.mission.level_time()
  state.elapsed = 0
  state.all_dead = false
  state.exit_reached = false
  state.sedated = {}
  state.observed = {}
  state.inspected = nil
  state.base_live = obm.rating.live()
  for _, a in ipairs(obm.world.actors()) do
    if a.sedated then state.sedated[a.ref] = true end
  end
  obm.time.pause(false)
  obm.ui.set_visible(false)
  local dossier_bind = obm.input.binding_info("dossier")
  local dossier_key = dossier_bind and dossier_bind.keys[1] and string.upper(dossier_bind.keys[1]) or "TAB"
  local brief_bind = obm.input.binding_info("briefing")
  local brief_key = brief_bind and brief_bind.keys[1] and string.upper(brief_bind.keys[1]) or "F7"
  if state.contract.suspects then
    obm.mission.show_info(string.format("MYSTERY: IDENTIFY THE TARGET AMONG %d SUSPECTS  (%s DOSSIER, %s BRIEFING)",
      #state.contract.suspects, dossier_key, brief_key), false)
  else
    obm.mission.show_info(string.format("RANDOMISER: %d TARGET(S)  (%s DOSSIER, %s BRIEFING)",
      #state.contract.targets, dossier_key, brief_key), false)
  end
end

local function reload_current_scene(keep_seed)
  if not keep_seed then
    state.last = nil
    save_last()
  end
  state.phase = "done"
  obm.ui.set_visible(false)
  obm.time.pause(false)
  if state.level and state.scene then
    obm.scene.load(state.level .. "/" .. state.scene)
  end
end

-- The contract's roles on the map: the level's scripts set people's roles as
-- they go, so the mod re-applies its own periodically.
local function keep_roles()
  if markers_setting() == "none" then return end
  local c = state.contract
  if c.suspects == nil then
    for _, t in ipairs(c.targets) do
      local a = not t.dead and obm.world.actor(t.ref)
      if a and a.alive and a.role ~= "target" then obm.world.set_actor_role(t.ref, "target") end
    end
  end
  for _, a in ipairs(obm.world.actors()) do
    if a.alive and (a.role == "target" or a.role == "optional_target") and not find_target(a.ref) then
      obm.world.set_actor_role(a.ref, "vip")
    end
  end
end

-- Keeps Lookouts fair: sedated lookouts lose their enforcer mark, and lookouts
-- on another floor or behind solid geometry cannot build suspicion through walls.
local function update_lookouts(player)
  local lookouts = complication("lookouts")
  if not lookouts or lookouts.state == "broken" or not player then return end
  for _, ref in ipairs(lookouts.refs or {}) do
    local a = obm.world.actor(ref)
    if not a or a.dead or a.sedated then
      obm.ai.set_enforcer(ref, false)
    else
      local susp = obm.ai.get_suspicion(ref)
      if susp > 0 then
        local same_floor = math.abs(a.y - player.y) <= 220
        local clear_los = false
        if same_floor then
          local hit = obm.world.raycast(a.x, a.y + 150, a.z, player.x, player.y + 140, player.z)
          clear_los = (hit == nil) or hit.is_actor
        end
        if not clear_los then
          obm.ai.set_suspicion(ref, 0)
        elseif susp >= 0.99 then
          break_rule("lookouts", "a lookout made you")
        end
      end
    end
  end
end

-- Evaluates a Mystery suspect against the contract's clues.
local function inspect_suspect(s)
  local c = state.contract
  local checks = {}
  local ruled_out = false
  for _, clue in ipairs(c.clues or {}) do
    local match = s[clue.key] == clue.expected
    if not match then ruled_out = true end
    checks[#checks + 1] = { text = clue.text, match = match }
  end
  local prev = state.observed[s.ref]
  if not prev then
    state.observed[s.ref] = { ruled_out = ruled_out, checks = checks }
    if ruled_out then
      obm.mission.show_info("SUSPECT RULED OUT", false)
    end
  end
  return state.observed[s.ref]
end

-- Mystery mode: inspect the suspect under the crosshair, or the closest living
-- suspect within 5.5 m with clear line of sight.
local function update_mystery_inspection(player)
  local c = state.contract
  state.inspected = nil
  if not c or not c.suspects or not player or (c.targets[1] and c.targets[1].dead) then return end

  local aim_ref = obm.player.aim_target()
  local chosen = nil
  if aim_ref then
    for _, s in ipairs(c.suspects) do
      if s.ref == aim_ref and not s.dead then
        local a = obm.world.actor(s.ref)
        if a and a.alive then chosen = { suspect = s, actor = a } break end
      end
    end
  end
  if not chosen then
    local best_d = 550
    for _, s in ipairs(c.suspects) do
      if not s.dead then
        local a = obm.world.actor(s.ref)
        if a and a.alive and math.abs(a.y - player.y) < 200 then
          local dx, dz = a.x - player.x, a.z - player.z
          local d = math.sqrt(dx * dx + dz * dz)
          if d > 1 and d < best_d then
            local dot = (dx * player.fx + dz * player.fz) / d
            if dot > 0.55 then
              local hit = obm.world.raycast(player.x, player.y + 150, player.z, a.x, a.y + 150, a.z)
              if not hit or hit.is_actor then
                best_d = d
                chosen = { suspect = s, actor = a }
              end
            end
          end
        end
      end
    end
  end
  if chosen then
    local obs = inspect_suspect(chosen.suspect)
    state.inspected = { suspect = chosen.suspect, actor = chosen.actor, obs = obs }
  end
end

-- Rules checked every half second.
local function check_rules(player)
  keep_roles()
  local live = obm.rating.live()
  if live then
    for _, comp in ipairs(state.contract.complications) do
      local def = Rules.complication(comp.id)
      if def and def.watch and comp.state ~= "broken" then
        local reason = def.watch(live, state.base_live or live)
        if reason then break_rule(comp.id, reason) end
      end
    end
  end
  local no_pacify = complication("no_pacify")
  if no_pacify and no_pacify.state ~= "broken" then
    for _, a in ipairs(obm.world.actors()) do
      if a.sedated and not state.sedated[a.ref] and not find_target(a.ref) then
        break_rule("no_pacify", "someone was knocked out")
      end
    end
  end
  update_lookouts(player)
  -- A target that died without a kill report (a fall, another person).
  for _, t in ipairs(state.contract.targets) do
    if not t.dead then
      local a = obm.world.actor(t.ref)
      if a and a.dead then on_target_down(t, nil) end
    end
  end
end

-- Events ----------------------------------------------------------------------

obm.on("init", function()
  load_storage()
  Dev.register(state, Generate, Levels)
end)

obm.on("scene_loaded", function(scene)
  state.scene = scene
  state.level = scene:match("^(M%d%d)_[Mm]ain$")
  state.phase = "idle"
  state.snap = nil
  state.notice_shown = false
  if not active() or not state.level then return end
  if not Levels[state.level] then
    -- M00 (Death of a Showman) and M13 (Requiem) are not randomised.
    state.phase = "unsupported"
    return
  end
  state.phase = "pending"
  state.code_error = nil
end)

obm.on("scene_unload", function()
  if state.phase == "playing" or state.phase == "results" or state.phase == "briefing" or state.phase == "paused_briefing" then
    obm.time.pause(false)
    obm.ui.set_visible(false)
  end
  Apply.stop()
  state.phase = "idle"
  state.snap = nil
  state.inspected = nil
end)

obm.on("actor_killed", function(actor, info)
  if state.phase ~= "playing" or type(actor) ~= "table" then return end
  local c = state.contract
  local t = find_target(actor.ref)
  if t then
    if not t.dead then on_target_down(t, info) end
    return
  end
  if c.suspects then
    for _, s in ipairs(c.suspects) do
      if s.ref == actor.ref and not s.dead then
        s.dead = true
        state.strikes = state.strikes + 1
        obm.mission.show_warning("WRONG SUSPECT", true)
        if strict() then state.pending_finish = { success = false, reason = "Killed the wrong suspect" } end
      end
    end
  end
  if info and info.by_47 and actor.species == "human" then
    break_rule("targets_only", "someone else died")
    break_rule("no_pacify", "someone else died")
  end
end)

obm.on("weapon_fired", function()
  if state.phase ~= "playing" then return end
  state.shots_fired = state.shots_fired + 1
  break_rule("no_shots", "you fired a gun")
  local lim = complication("limited_shots")
  if lim and lim.state ~= "broken" and state.shots_fired > (lim.max_shots or 3) then
    break_rule("limited_shots", string.format("fired %d shots (limit %d)", state.shots_fired, lim.max_shots or 3))
  end
end)

obm.on("frame", function(dt)
  if state.phase == "unsupported" then
    if not state.notice_shown and obm.mission.level_time() >= 1.5 then
      state.notice_shown = true
      obm.mission.show_info("RANDOMISER: PLAY A MAIN MISSION (A VINTAGE YEAR TO AMENDMENT XXV)", false)
    end
    return
  end
  if state.phase == "pending" then
    -- The level's scripts give people their roles in their first moments,
    -- and the pause map's icons (which tell who is in play) appear once the
    -- game runs: the contract is made a second in, then the game pauses.
    local t = obm.mission.level_time()
    local people = false
    for _, icon in ipairs(obm.world.map_icons()) do
      if icon.kind == "person" then people = true break end
    end
    if #obm.world.actors() > 0 and t >= 1.0 and (people or t >= 4.0) then
      obm.time.pause(true)
      state.snap = Generate.snapshot()
      first_contract()
      state.phase = "briefing"
      obm.ui.set_visible(true)
    end
    return
  end

  if state.phase == "paused_briefing" then
    if obm.input.binding_pressed("briefing") or obm.input.just_pressed("Escape") then
      state.phase = "playing"
      obm.ui.set_visible(false)
      obm.time.pause(false)
    end
    return
  end

  if state.phase ~= "playing" then return end
  if obm.input.binding_pressed("dossier") then state.dossier = not state.dossier end
  if obm.input.binding_pressed("briefing") and not obm.scene.menu_open() then
    state.phase = "paused_briefing"
    obm.time.pause(true)
    obm.ui.set_visible(true)
    return
  end
  state.elapsed = obm.mission.level_time() - state.start_time

  local player = obm.world.player()
  if player and not player.alive then
    finish(false, "Agent 47 died")
    return
  end
  if state.pending_finish then
    local f = state.pending_finish
    state.pending_finish = nil
    finish(f.success, f.reason)
    return
  end

  update_lookouts(player)
  update_mystery_inspection(player)

  state.check_timer = state.check_timer - dt
  if state.check_timer <= 0 then
    state.check_timer = CHECK_INTERVAL
    check_rules(player)
  end
  local limit = complication("time_limit")
  if limit and limit.state ~= "broken" and state.elapsed > limit.seconds then
    break_rule("time_limit", "time ran out")
  end

  if not state.all_dead and check_all_dead() then
    state.all_dead = true
    register_exits()
    obm.mission.show_info("ALL TARGETS DOWN - REACH THE EXIT", true)
  end
  -- Test captures (OPENBLOOD_HUD_PREVIEW=1) leave on reaching the exit.
  if state.all_dead and player and obm.hud.preview() and near_contract_exit(player, EXIT_RADIUS) then
    state.exit_reached = true
  end
  if state.exit_reached then
    state.exit_reached = false
    if state.all_dead then
      local live = obm.rating.live() or {}
      for _, comp in ipairs(state.contract.complications) do
        local def = Rules.complication(comp.id)
        if def and def.at_exit and comp.state ~= "broken" then
          local reason = def.at_exit(live)
          if reason then break_rule(comp.id, reason) end
        end
      end
      if state.pending_finish then
        local f = state.pending_finish
        state.pending_finish = nil
        finish(f.success, f.reason)
      else
        finish(true)
      end
    else
      obm.mission.show_warning("THE TARGETS ARE STILL ALIVE", true)
    end
  end
end)

obm.on("ui_draw", function()
  if state.phase == "briefing" then
    local action, payload = Ui.briefing(state, is_bookmarked, false)
    -- Enter starts too, unless a code is being typed; R rerolls when empty;
    -- test captures (OPENBLOOD_HUD_PREVIEW=1) start on their own.
    local typing = (state.code_input or "") ~= ""
    if not action and not typing and obm.input.just_pressed("Return") then action = "start" end
    if not action and not typing and obm.input.just_pressed("R") then action = "reroll" end
    state.briefing_frames = (state.briefing_frames or 0) + 1
    if not action and obm.hud.preview() and state.briefing_frames > 90 then action = "start" end

    if action == "start" then
      start_contract()
    elseif action == "reroll" then
      state.code_error = nil
      local preset_id = state.contract.preset
      make_contract(new_seed(), preset_id, Codes.settings_for(preset_id, obm.config))
    elseif action == "preset" then
      state.code_error = nil
      local preset = Codes.preset(payload) or Codes.CUSTOM
      obm.config.set("preset", preset.title)
      make_contract(state.contract.seed, preset.id, Codes.settings_for(preset.id, obm.config))
    elseif action == "custom_changed" then
      state.code_error = nil
      obm.config.set("preset", "Custom")
      Codes.write_custom_settings(payload, obm.config)
      make_contract(state.contract.seed, "custom", payload)
    elseif action == "markers" then
      obm.config.set("markers", payload)
    elseif action == "copy" then
      obm.ui.copy_to_clipboard(state.contract.code)
      state.copied_until = obm.time.now() + 2.0
    elseif action == "bookmark" then
      toggle_bookmark(state.contract)
    elseif action == "load" then
      local level, seed, preset_id, settings = Codes.decode(payload)
      if not level then
        state.code_error = seed
      elseif level ~= state.level then
        state.code_error = "That code is for " .. level .. "; this mission is " .. state.level
      else
        state.code_error = nil
        make_contract(seed, preset_id, settings)
      end
    end
  elseif state.phase == "paused_briefing" then
    local action, payload = Ui.briefing(state, is_bookmarked, true)
    if action == "resume" then
      state.phase = "playing"
      obm.ui.set_visible(false)
      obm.time.pause(false)
    elseif action == "markers" then
      obm.config.set("markers", payload)
    elseif action == "copy" then
      obm.ui.copy_to_clipboard(state.contract.code)
      state.copied_until = obm.time.now() + 2.0
    elseif action == "bookmark" then
      toggle_bookmark(state.contract)
    elseif action == "restart_same" then
      reload_current_scene(true)
    elseif action == "restart_new" then
      reload_current_scene(false)
    end
  elseif state.phase == "results" then
    state.results_frames = (state.results_frames or 0) + 1
    local action = Ui.results(state, is_bookmarked)
    if not action and obm.hud.preview() and state.results_frames > 90 then action = "finish" end
    if action == "copy" then
      obm.ui.copy_to_clipboard(state.contract.code)
      state.copied_until = obm.time.now() + 2.0
    elseif action == "bookmark" then
      toggle_bookmark(state.contract)
    elseif action == "replay" then
      state.results_frames = 0
      reload_current_scene(true)
    elseif action == "new_contract" then
      state.results_frames = 0
      reload_current_scene(false)
    elseif action == "finish" then
      state.results_frames = 0
      local success, reason = state.results.success, state.results.reason
      state.phase = "done"
      obm.ui.set_visible(false)
      obm.time.pause(false)
      if success then
        state.last = nil
        save_last()
        obm.mission.complete()
      else
        obm.mission.fail(reason or "Contract failed")
      end
    end
  end
end)

obm.on("hud_draw", function()
  if state.phase ~= "playing" or not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  local markers = markers_setting()
  if state.dossier then Ui.dossier(state, player, markers) end
  if state.inspected then Ui.suspect_intel(state) end
  if player and markers == "all" then Ui.markers(state, player) end
  if player and state.all_dead then Ui.exit_marker(state, player) end
end)

-- The level scripts' own endings: their targets are not the contract's.
obm.scripts.hook_api("Silevelcontrol__Missionfailed", function()
  if state.phase == "playing" then return obm.scripts.BLOCK end
  return nil
end)

obm.scripts.hook_api("Silevelcontrol__Missioncompleted", function()
  if state.phase == "playing" then
    local player = obm.world.player()
    if not state.contract.settings.exit or near_contract_exit(player, VANILLA_EXIT_MATCH) then
      state.exit_reached = true
    elseif state.all_dead then
      obm.mission.show_warning("WRONG EXIT - REACH THE MARKED EXIT", true)
    end
    return obm.scripts.BLOCK
  end
  return nil
end)

obm.scripts.on_message("*", function(ev)
  if state.phase ~= "playing" then return true end
  local msg = string.lower(ev.msg or "")
  if msg == "allobjectivescomplete" or msg:find("missioncomplete", 1, true) then return false end
  return true
end)
