-- The briefing, mid-mission overlay and results windows (obm.ui), the
-- Reprisal-style dossier panel, Mystery suspect intel card and world-space
-- target/suspect/exit markers (obm.hud).

local Codes = require("codes")
local Names = require("names")

local Ui = {}

local BLACK = 0x060607
local WHITE = 0xf2eee6
local MUTED = 0x9e9890
local RED = 0xc81822
local TARGET = 0xf04040
local YELLOW = 0xeeca4c
local GREEN = 0x40c878
local FLOOR_HEIGHT = 250

local function condition_text(t, contract)
  local parts = {}
  if t.method ~= "any" then parts[#parts + 1] = t.method_label end
  if t.disguise and t.disguise.kind ~= "any" then parts[#parts + 1] = t.disguise.label end
  if #parts == 0 then return nil end
  local tag = contract.settings.conditions == "required" and "REQUIRED" or "BONUS"
  return table.concat(parts, ", ") .. "  (" .. tag .. ")"
end

local function target_line(t)
  local bits = { t.outfit_label, t.area }
  bits[#bits + 1] = t.armed_label and ("armed: " .. t.armed_label) or "unarmed"
  return table.concat(bits, "  |  ")
end

local function format_time(seconds)
  seconds = math.max(0, math.floor(seconds))
  return string.format("%d:%02d", seconds // 60, seconds % 60)
end

local function index_of(list, value)
  for i, v in ipairs(list) do
    if v == value then return i end
  end
  return 1
end

local function distance_metres(a, b)
  local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
  return math.floor(math.sqrt(dx * dx + dy * dy + dz * dz) / 100 + 0.5)
end

-- The briefing (pre-mission) and contract overlay (mid-mission).
-- Returns action, payload.
function Ui.briefing(state, is_bookmarked, mid_mission)
  local c = state.contract
  local size = obm.hud.size()
  local w, h = math.min(680, size.w - 40), math.min(700, size.h - 40)
  local action, payload = nil, nil
  local win_title = mid_mission and "RANDOMISER  -  CONTRACT IN PLAY##briefing" or "RANDOMISER  -  CONTRACT BRIEFING##briefing"
  if obm.ui.begin_window(win_title, (size.w - w) / 2, (size.h - h) / 2, w, h) then
    local preset = Codes.preset(c.preset) or Codes.CUSTOM
    obm.ui.text(string.format("%s   |   %s", (c.title or c.level):upper(), preset.title:upper()))
    obm.ui.text_disabled(preset.blurb)

    -- Preset quick switcher (pre-mission only).
    if not mid_mission then
      local all_presets = {}
      for _, p in ipairs(Codes.PRESETS) do all_presets[#all_presets + 1] = p end
      all_presets[#all_presets + 1] = Codes.CUSTOM
      for i, p in ipairs(all_presets) do
        if i > 1 then obm.ui.same_line() end
        local current = c.preset == p.id
        local label = current and ("> " .. p.title:upper() .. " <##p_" .. p.id) or (p.title:upper() .. "##p_" .. p.id)
        if obm.ui.small_button(label) and not current then
          action, payload = "preset", p.id
        end
      end
    end

    -- Code bar: display, copy, bookmark, paste/load.
    obm.ui.separator()
    obm.ui.text("SEED CODE   " .. c.code)
    obm.ui.same_line()
    local copied = obm.time.now() < (state.copied_until or 0)
    if obm.ui.small_button(copied and "COPIED!##code" or "COPY##code") then action = "copy" end
    obm.ui.same_line()
    local saved = is_bookmarked(c.code)
    if obm.ui.small_button(saved and "BOOKMARKED##bm" or "BOOKMARK##bm") then action = "bookmark" end

    if not mid_mission then
      obm.ui.set_next_item_width(270)
      state.code_input = obm.ui.input_text("##paste", state.code_input or "", 32)
      obm.ui.same_line()
      if obm.ui.small_button("LOAD CODE") then action, payload = "load", state.code_input end
      if state.code_error then obm.ui.text_disabled(state.code_error) end
    end

    -- Target markers quick toggle.
    local current_markers = obm.config.get("markers", "Map and markers")
    local marker_idx = index_of(Codes.MARKER_CHOICES, current_markers)
    obm.ui.set_next_item_width(200)
    local new_marker_idx, m_changed = obm.ui.combo("Target markers", marker_idx, Codes.MARKER_CHOICES)
    if m_changed then action, payload = "markers", Codes.MARKER_CHOICES[new_marker_idx] end

    -- Custom settings editor (pre-mission).
    if not mid_mission and obm.ui.collapsing_header("Custom settings", c.preset == "custom") then
      local s = Codes.read_custom_settings(obm.config)
      local changed = false
      local t_val, t_ch = obm.ui.slider_int("Targets##cust", s.targets, 1, 5)
      if t_ch then s.targets, changed = t_val, true end

      local mode_map = { contract = 1, extra = 2, mystery = 3 }
      local rev_mode = { "contract", "extra", "mystery" }
      local m_i, m_ch = obm.ui.combo("Target mode##cust", mode_map[s.mode] or 1, Codes.MODE_CHOICES)
      if m_ch then s.mode, changed = rev_mode[m_i], true end

      local cond_map = { off = 1, bonus = 2, required = 3 }
      local rev_cond = { "off", "bonus", "required" }
      local c_i, c_ch = obm.ui.combo("Kill conditions##cust", cond_map[s.conditions] or 2, Codes.CONDITION_CHOICES)
      if c_ch then s.conditions, changed = rev_cond[c_i], true end

      local comp_val, comp_ch = obm.ui.slider_int("Complications##cust", s.complications, 0, 3)
      if comp_ch then s.complications, changed = comp_val, true end

      local item_map = { off = 1, shuffle = 2, extras = 3 }
      local rev_item = { "off", "shuffle", "extras" }
      local i_i, i_ch = obm.ui.combo("Items##cust", item_map[s.items] or 3, Codes.ITEM_CHOICES)
      if i_ch then s.items, changed = rev_item[i_i], true end

      local st_v, st_ch = obm.ui.checkbox("Random start##cust", s.start)
      if st_ch then s.start, changed = st_v, true end
      obm.ui.same_line()
      local ex_v, ex_ch = obm.ui.checkbox("One exit##cust", s.exit)
      if ex_ch then s.exit, changed = ex_v, true end
      obm.ui.same_line()
      local lo_v, lo_ch = obm.ui.checkbox("Random loadout##cust", s.loadout)
      if lo_ch then s.loadout, changed = lo_v, true end

      local wp_v, wp_ch = obm.ui.checkbox("Shuffled guards' guns##cust", s.weapons)
      if wp_ch then s.weapons, changed = wp_v, true end

      if changed then action, payload = "custom_changed", s end
    end

    obm.ui.separator()

    -- Targets or Mystery clues.
    if c.suspects then
      obm.ui.text(string.format("THE TARGET is one of %d suspects. Clues:", #c.suspects))
      for _, clue in ipairs(c.clues or {}) do
        obm.ui.text("  - " .. (type(clue) == "table" and clue.text or tostring(clue)))
      end
      local t = c.targets[1]
      local cond = t and condition_text(t, c)
      if cond then obm.ui.text("  Kill: " .. cond) end
      obm.ui.text_disabled("Aim at or get close to a suspect to inspect their traits and rule them out.")
    else
      obm.ui.text(string.format("TARGETS (%d)", #c.targets))
      for i, t in ipairs(c.targets) do
        local suffix = t.dead and (t.ok == false and "  [CONDITIONS MISSED]" or "  [ELIMINATED]")
          or (t.stock and "  (story target)" or "")
        obm.ui.text(string.format("%d. %s%s", i, t.codename, suffix))
        obm.ui.text_disabled("    " .. target_line(t))
        local cond = condition_text(t, c)
        if cond then obm.ui.text("    Kill: " .. cond) end
      end
    end

    if #c.complications > 0 then
      obm.ui.separator()
      obm.ui.text("COMPLICATIONS")
      for _, comp in ipairs(c.complications) do
        local tag = comp.state == "broken" and "  [BROKEN]" or (comp.handicap and "  [HANDICAP]" or "")
        obm.ui.text("  " .. comp.label .. tag)
        obm.ui.text_disabled("    " .. comp.desc)
      end
    end

    obm.ui.separator()
    obm.ui.text("CONTRACT PARAMETERS")
    obm.ui.text("  Start:   " .. (c.start and c.start.label or "Mission default start"))
    if #c.exits == 1 then
      obm.ui.text("  Exit:    " .. (c.exits[1].label or "Marked on HUD"))
    else
      obm.ui.text("  Exit:    Any mission exit")
    end
    if c.loadout then
      local names = {}
      for _, k in ipairs(c.loadout) do names[#names + 1] = Names.item(k.template) end
      obm.ui.text_wrapped("  Loadout: " .. table.concat(names, ", "))
    end
    local notes = {}
    if c.shuffle then notes[#notes + 1] = "weapons and tools shuffled" end
    if #c.extras > 0 then notes[#notes + 1] = #c.extras .. " extra tools placed" end
    if #c.weapons > 0 then notes[#notes + 1] = #c.weapons .. " guards carry different guns" end
    if #notes > 0 then obm.ui.text_wrapped("  World:   " .. table.concat(notes, "; ")) end

    -- Personal best & career stats.
    local career = string.format("Completed: %d  |  Silent Assassin: %d  |  Streak: %d (best %d)",
      state.completed or 0, state.silent_assassins or 0, state.streak or 0, state.best_streak or 0)
    obm.ui.text_disabled(career)
    if state.best and state.best[c.code] then
      obm.ui.text_disabled(string.format("Best on this code: %d / %d points", state.best[c.code], c.max_score or state.best[c.code]))
    end

    -- Bookmarks and recent codes for this mission (pre-mission only).
    if not mid_mission and (#(state.bookmarks or {}) > 0 or #(state.recent or {}) > 0) then
      if obm.ui.collapsing_header("Bookmarks & recent codes", false) then
        local shown = 0
        for i, b in ipairs(state.bookmarks or {}) do
          if b.level == state.level then
            shown = shown + 1
            if obm.ui.small_button("Load##bm_" .. i) then action, payload = "load", b.code end
            obm.ui.same_line()
            obm.ui.text(string.format("[Saved] %s (%s)", b.code, (b.preset or ""):upper()))
          end
        end
        for i, r in ipairs(state.recent or {}) do
          if r.level == state.level then
            shown = shown + 1
            if obm.ui.small_button("Load##rec_" .. i) then action, payload = "load", r.code end
            obm.ui.same_line()
            local res = r.success and string.format("%d pts%s", r.score or 0, r.sa and " SA" or "") or "failed"
            obm.ui.text_disabled(string.format("%s  -  %s", r.code, res))
          end
        end
        if shown == 0 then obm.ui.text_disabled("No saved or recent codes for " .. state.level .. " yet.") end
      end
    end

    obm.ui.separator()
    if mid_mission then
      if obm.ui.button("RESUME") then action = "resume" end
      obm.ui.same_line()
      if obm.ui.button("RESTART SEED") then action = "restart_same" end
      obm.ui.same_line()
      if obm.ui.button("NEW CONTRACT") then action = "restart_new" end
    else
      if obm.ui.button("START (Enter)") then action = "start" end
      obm.ui.same_line()
      if obm.ui.button("REROLL (R)") then action = "reroll" end
    end
  end
  obm.ui.end_window()
  return action, payload
end

-- The results screen: outcome, grade, breakdown, and FINISH / REPLAY / NEW CONTRACT.
function Ui.results(state, is_bookmarked)
  local r = state.results
  local size = obm.hud.size()
  local w, h = math.min(600, size.w - 40), math.min(600, size.h - 40)
  local action = nil
  if obm.ui.begin_window("RANDOMISER  -  CONTRACT RESULTS##results", (size.w - w) / 2, (size.h - h) / 2, w, h) then
    obm.ui.text(r.success and ("CONTRACT COMPLETE   |   GRADE " .. (r.grade or "A"))
      or ("CONTRACT FAILED   |   " .. (r.reason or "")))
    obm.ui.text("SEED CODE   " .. state.contract.code)
    obm.ui.same_line()
    local copied = obm.time.now() < (state.copied_until or 0)
    if obm.ui.small_button(copied and "COPIED!##res" or "COPY##res") then action = "copy" end
    obm.ui.same_line()
    local saved = is_bookmarked(state.contract.code)
    if obm.ui.small_button(saved and "BOOKMARKED##resbm" or "BOOKMARK##resbm") then action = "bookmark" end
    obm.ui.separator()
    for _, line in ipairs(r.lines) do
      if line.muted then obm.ui.text_disabled(line.text) else obm.ui.text(line.text) end
    end
    obm.ui.separator()
    obm.ui.text(string.format("Time %s   |   Rating: %s", format_time(r.time), r.rating or "N/A"))
    obm.ui.text(string.format("SCORE %d / %d%s", r.score, r.max_score or r.score, r.best and "   (NEW BEST!)" or ""))
    obm.ui.text_disabled(string.format("Streak: %d (best %d)  |  Total completed: %d",
      state.streak or 0, state.best_streak or 0, state.completed or 0))
    obm.ui.separator()
    if obm.ui.button(r.success and "FINISH" or "FAIL MISSION") then action = "finish" end
    obm.ui.same_line()
    if obm.ui.button(r.success and "REPLAY SEED" or "RETRY CONTRACT") then action = "replay" end
    obm.ui.same_line()
    if obm.ui.button("NEW CONTRACT") then action = "new_contract" end
  end
  obm.ui.end_window()
  return action
end

-- The dossier: targets, live areas/distances, conditions, complications and key hints.
function Ui.dossier(state, player, markers)
  local c = state.contract
  local size = obm.hud.size()
  local h = size.h
  local pad = h * 0.012
  local title = h * 0.021
  local row = h * 0.0185
  local small = h * 0.0145
  local lines = {}
  local function add(text, rgb, sz, alpha)
    lines[#lines + 1] = { text = text, rgb = rgb, size = sz or row, alpha = alpha or 1 }
  end

  if c.suspects then
    local t = c.targets[1]
    local ruled = 0
    for _, s in ipairs(c.suspects) do
      if not s.dead and state.observed[s.ref] and state.observed[s.ref].ruled_out then ruled = ruled + 1 end
    end
    local remaining = #c.suspects - ruled
    add(t.dead and "TARGET ELIMINATED"
      or string.format("FIND THE TARGET (%d/%d SUSPECTS LEFT)", remaining, #c.suspects),
      t.dead and GREEN or WHITE)
    for _, clue in ipairs(c.clues or {}) do
      add("  " .. (type(clue) == "table" and clue.text or tostring(clue)), MUTED, small)
    end
    local cond = t and condition_text(t, c)
    if cond and not t.dead then add("  " .. cond, YELLOW, small) end
    if state.strikes > 0 then add(string.format("STRIKES: %d", state.strikes), TARGET, small) end
  else
    for _, t in ipairs(c.targets) do
      local status = t.dead and (t.ok == false and "  [MISSED]" or "  [DONE]") or ""
      add(t.codename:upper() .. status, t.dead and (t.ok == false and TARGET or GREEN) or WHITE)
      if not t.dead then
        local a = obm.world.actor(t.ref)
        local area = (a and a.room ~= "") and Names.area(a.room) or t.area
        local dist_str = (a and player and markers ~= "none") and ("  " .. distance_metres(a, player) .. "M") or ""
        add(t.outfit_label .. " - " .. area .. dist_str, MUTED, small)
        local cond = condition_text(t, c)
        if cond then add(cond, c.settings.conditions == "required" and TARGET or YELLOW, small) end
      end
    end
  end

  for _, comp in ipairs(c.complications) do
    local rgb = comp.state == "broken" and TARGET or (comp.handicap and MUTED or YELLOW)
    local text = comp.label
    if comp.id == "time_limit" then
      local rem = math.max(0, comp.seconds - state.elapsed)
      text = string.format("%s  %s", comp.short, format_time(rem))
      if rem < 60 and comp.state ~= "broken" then rgb = TARGET end
    elseif comp.id == "limited_shots" and comp.state ~= "broken" then
      local left = math.max(0, (comp.max_shots or 3) - (state.shots_fired or 0))
      text = string.format("%s  (%d left)", comp.short or comp.label, left)
    end
    add((comp.state == "broken" and "X " or "") .. text, rgb, small)
  end
  if state.all_dead then add("ALL TARGETS DOWN - REACH THE EXIT", GREEN, small) end

  local dossier_bind = obm.input.binding_info("dossier")
  local dkey = dossier_bind and dossier_bind.keys[1] and string.upper(dossier_bind.keys[1]) or "TAB"
  local brief_bind = obm.input.binding_info("briefing")
  local bkey = brief_bind and brief_bind.keys[1] and string.upper(brief_bind.keys[1]) or "F7"
  add(string.format("[%s] HIDE   [%s] BRIEFING", dkey, bkey), MUTED, small * 0.9, 0.72)

  local header = "RANDOMISER  " .. c.code
  local width = (obm.hud.text_size(title, header))
  for _, l in ipairs(lines) do width = math.max(width, (obm.hud.text_size(l.size, l.text))) end
  width = math.max(width, h * 0.28) + pad * 2
  local height = pad * 2 + title * 1.35
  for _, l in ipairs(lines) do height = height + l.size * 1.28 end

  local x, y = obm.hud.logical_to_screen(22 - obm.hud.edge_shift(), 22)
  x = math.max(h * 0.02, x)
  y = math.max(h * 0.03, y)
  obm.hud.band(x, y, width, height, 0.88)
  obm.hud.rect(x, y, math.max(2, h * 0.003), height, RED, 0.95)
  obm.hud.text(x + pad, y + pad, title, RED, 1, header)
  local cy = y + pad + title * 1.35
  for _, l in ipairs(lines) do
    obm.hud.text(x + pad, cy, l.size, l.rgb, l.alpha, l.text)
    cy = cy + l.size * 1.28
  end
end

-- Mystery Suspect Intel card: shown when aiming at or standing near a suspect.
function Ui.suspect_intel(state)
  local insp = state.inspected
  if not insp then return end
  local s, obs = insp.suspect, insp.obs
  local size = obm.hud.size()
  local h = size.h
  local pad = h * 0.012
  local title = h * 0.020
  local small = h * 0.0155
  local lines = {}
  local header = obs.ruled_out and "SUSPECT INTEL  -  RULED OUT" or "SUSPECT INTEL  -  POSSIBLE TARGET"
  local h_rgb = obs.ruled_out and MUTED or YELLOW

  lines[#lines + 1] = { text = "Outfit: " .. s.outfit_label, rgb = WHITE }
  lines[#lines + 1] = { text = "Role: " .. s.role_label:sub(1, 1):upper() .. s.role_label:sub(2) .. "  |  " .. s.armed_text, rgb = WHITE }
  lines[#lines + 1] = { text = "Last seen: " .. s.start_area, rgb = MUTED }
  for _, chk in ipairs(obs.checks or {}) do
    lines[#lines + 1] = {
      text = (chk.match and "[OK] " or "[NO] ") .. chk.text,
      rgb = chk.match and GREEN or TARGET,
    }
  end

  local width = (obm.hud.text_size(title, header))
  for _, l in ipairs(lines) do width = math.max(width, (obm.hud.text_size(small, l.text))) end
  width = width + pad * 2
  local height = pad * 2 + title * 1.35 + #lines * (small * 1.3)
  local x = (size.w - width) * 0.5
  local y = size.h * 0.72
  obm.hud.band(x, y, width, height, 0.9)
  obm.hud.rect(x, y, width, math.max(2, h * 0.0025), h_rgb, 0.95)
  obm.hud.text(x + pad, y + pad, title, h_rgb, 1, header)
  local cy = y + pad + title * 1.35
  for _, l in ipairs(lines) do
    obm.hud.text(x + pad, cy, small, l.rgb, 0.95, l.text)
    cy = cy + small * 1.3
  end
end

-- Draws a Reprisal-style world marker chip with optional floor elevation arrow.
local function draw_chip(sx, sy, h, accent_rgb, label, dist_text, icon_kind, dy, alpha)
  local sz = h * 0.0175
  local pad = sz * 0.38
  local icon_r = sz * 0.45
  local gap = sz * 0.35
  local lw, lh = obm.hud.text_size(sz, label)
  local dw = obm.hud.text_size(sz, dist_text)
  local arrow_w = math.abs(dy) > FLOOR_HEIGHT and (sz * 0.7) or 0
  local width = pad + icon_r * 2 + pad + lw + gap + dw + arrow_w + pad
  local height = lh + pad * 1.1
  local rule = math.max(2, sz * 0.1)
  local x = sx - width * 0.5
  local y = sy - height - rule - h * 0.008

  obm.hud.rect(x, y, width, height, BLACK, 0.78 * alpha)
  obm.hud.rect(x, y + height, width, rule, accent_rgb, 0.95 * alpha)
  local ix, iy = x + pad + icon_r, y + height * 0.5
  if icon_kind == "target" then
    obm.hud.icon_target(ix, iy, icon_r * 0.85, alpha)
  elseif icon_kind == "exit" then
    obm.hud.icon("exit", ix, iy, icon_r * 0.9, { alpha = alpha })
  elseif icon_kind == "suspect" then
    local qw, qh = obm.hud.text_size(sz * 1.05, "?")
    obm.hud.text(ix - qw * 0.5, iy - qh * 0.5, sz * 1.05, accent_rgb, alpha, "?", true, false)
  else
    local xw, xh = obm.hud.text_size(sz * 0.95, "X")
    obm.hud.text(ix - xw * 0.5, iy - xh * 0.5, sz * 0.95, accent_rgb, alpha, "X", true, false)
  end

  local tx = x + pad + icon_r * 2 + pad
  local ty = y + (height - lh) * 0.5
  obm.hud.text(tx, ty, sz, WHITE, alpha, label, true, false)
  obm.hud.text(tx + lw + gap, ty, sz, YELLOW, alpha, dist_text, true, false)

  if arrow_w > 0 then
    local ax = tx + lw + gap + dw + arrow_w * 0.55
    local ay = y + height * 0.5
    local a = sz * 0.24
    if dy > 0 then
      obm.hud.polygon({ ax, ay - a, ax + a, ay + a, ax - a, ay + a }, WHITE, 0.9 * alpha, true)
    else
      obm.hud.polygon({ ax, ay + a, ax + a, ay - a, ax - a, ay - a }, WHITE, 0.9 * alpha, true)
    end
  end
end

-- Markers over targets (red) or suspects (? / X) within reach.
function Ui.markers(state, player)
  local c = state.contract
  local h = obm.hud.size().h
  local function place(x, y, z, accent_rgb, label, icon_kind, max_m, alpha)
    local dx, dy, dz = x - player.x, y - player.y, z - player.z
    local metres = math.sqrt(dx * dx + dy * dy + dz * dz) / 100
    if metres > max_m then return end
    local sx, sy, visible = obm.hud.world_to_screen(x, y + 205, z)
    if not visible then return end
    draw_chip(sx, sy, h, accent_rgb, label, string.format("%dM", math.floor(metres + 0.5)), icon_kind, dy, alpha or 0.95)
  end
  if c.suspects then
    if not c.targets[1].dead then
      for _, s in ipairs(c.suspects) do
        if not s.dead then
          local a = obm.world.actor(s.ref)
          if a and a.alive then
            local obs = state.observed[s.ref]
            if obs and obs.ruled_out then
              place(a.x, a.y, a.z, MUTED, "CLEARED", "cleared", 35, 0.55)
            else
              place(a.x, a.y, a.z, YELLOW, "SUSPECT", "suspect", 55, 0.95)
            end
          end
        end
      end
    end
  else
    for _, t in ipairs(c.targets) do
      if not t.dead then
        local a = obm.world.actor(t.ref)
        if a and a.alive then place(a.x, a.y, a.z, TARGET, t.codename:upper(), "target", 45, 0.95) end
      end
    end
  end
end

-- The exit 47 must reach once all targets are down, with an edge guide when
-- the exit is off-screen.
function Ui.exit_marker(state, player)
  local size = obm.hud.size()
  local h = size.h
  local pose = obm.camera.get_pose()
  for _, e in ipairs(state.contract.exits) do
    local dx, dy, dz = e.x - player.x, e.y - player.y, e.z - player.z
    local metres = math.floor(math.sqrt(dx * dx + dz * dz) / 100 + 0.5)
    local sx, sy, visible = obm.hud.world_to_screen(e.x, e.y + 120, e.z)
    if visible then
      draw_chip(sx, sy, h, GREEN, "EXIT", string.format("%dM", metres), "exit", dy, 0.95)
    elseif pose then
      -- Project onto camera right/forward to guide the player toward the exit.
      local rx = dx * pose.rx + dz * pose.rz
      local fz = dx * pose.fx + dz * pose.fz
      local len = math.sqrt(rx * rx + fz * fz)
      if len > 1 then
        rx, fz = rx / len, fz / len
        local mx, my = size.w * 0.42, size.h * 0.40
        local ex = size.w * 0.5 + rx * mx
        local ey = size.h * 0.5 - fz * my
        ex = math.max(h * 0.10, math.min(size.w - h * 0.10, ex))
        ey = math.max(h * 0.12, math.min(size.h - h * 0.10, ey))
        draw_chip(ex, ey, h, GREEN, "EXIT", string.format("%dM", metres), "exit", dy, 0.8)
      end
    end
  end
end

return Ui
