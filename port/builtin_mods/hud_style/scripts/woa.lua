-- World of Assassination HUD: modeled after Hitman (2016), Hitman 2 and
-- Hitman 3 / World of Assassination.
--
-- Visual architecture:
--   Bottom-left:
--     * Sleek dark circular blueprint radar with thin crisp white hairline
--       border, range rings, directional view cone, crimson targets pinned to
--       the rim, enforcer halos and centered 47 chevron.
--     * Stacked minimalist status pills directly above the minimap
--       (COMBAT / COMPROMISED, TRESPASSING, SUSPICIOUS) with a razor-thin
--       awareness bar when tension rises.
--     * Thin dynamic health bar below the minimap (hidden at full health for
--       WoA's clean cinematic presentation).
--     * Iconic Silent Assassin crossed-pistols emblem immediately to the right
--       of the minimap: green when intact, pulsing amber when caught on camera
--       (recoverable by erasing footage), red when lost.
--   Bottom-right:
--     * Minimalist weapon/ammo panel with readable weapon name, large magazine
--       and reserve counters, and quiet disguise chip when holstered.

local Woa = {}

local OBSIDIAN = 0x0d1016
local SLATE_BG = 0x11161e
local WHITE = 0xf4f6f9
local ICE = 0xd6dee8
local MUTED = 0x8e96a2
local CRIMSON = 0xe8242e
local AMBER = 0xf09a28
local YELLOW = 0xf2c94c
local GREEN = 0x2ecc71
local BLUE = 0x58a6ff
local BLACK = 0x050608

local MAP_RANGE = 2200
local FLOOR_HEIGHT = 250
local MAP_RADIUS = 0.112
local HUD_MARGIN_X = 38
local HUD_BOTTOM = 34
local FADE_RATE = 7.0

local PI = math.pi
local DEG = 180 / PI

local state = {
  fade = { zone = 0, suspicion = 0, health = 0 },
  last_zone = "TRESPASSING",
  last_zone_rgb = AMBER,
  last_susp = "SUSPICIOUS",
  last_susp_rgb = YELLOW,
}

local function enabled(key)
  return obm.config.get(key, true) == true
end

local function approach(value, target, rate, dt)
  local step = rate * dt
  if value < target then return math.min(value + step, target) end
  return math.max(value - step, target)
end

local WEAPON_LABELS = {
  Custom_Pistol = "SILVERBALLER",
  Custom_SMG = "CUSTOM SMG",
  Custom_Shotgun = "CUSTOM SHOTGUN",
  Custom_M4 = "M4 CARBINE",
  Custom_Sniper = "W2000 SNIPER",
  CC_FiberWire_01 = "FIBER WIRE",
  CC_Syringe_Poison_01 = "POISON SYRINGE",
  CC_Syringe_Anastetic_01 = "SEDATIVE SYRINGE",
  CC_Knife_Kitchen_01 = "KITCHEN KNIFE",
  CC_Knife_Bowie_01 = "BOWIE KNIFE",
  CC_Knife_Stiletto_01 = "STILETTO",
  CC_Hammer_01 = "HAMMER",
  CC_Screwdriver_01 = "SCREWDRIVER",
  CC_BaseballBat_01 = "BASEBALL BAT",
  CC_Shovel_01 = "SHOVEL",
  CC_MeatCleaver_01 = "MEAT CLEAVER",
  CC_CaneSword_01 = "SWORD CANE",
  Equip_Bomb_01 = "REMOTE MINE",
  Equip_BombRemote_01 = "DETONATOR",
  Equip_LockPick_01 = "LOCKPICK",
  Equip_LockPick_02 = "LOCKPICK",
  Equip_LockPick_03 = "LOCKPICK",
  Equip_Binoculars_01 = "BINOCULARS",
  Item_Coin_01 = "COIN",
  Gun_HKusp_Silenced_01 = "SLP .40 SILENCED",
  Gun_HKusp_01 = "SLP .40",
  Gun_Deagle_01 = "DESERT EAGLE",
  Gun_Bull_01 = "BULL .480",
  Gun_SixShooter_01 = "SIX SHOOTER",
  Gun_TMP_01 = "TMP",
  Gun_MP5_01 = "MP5",
  Gun_MP7_01 = "MP7",
  Gun_MP9_01 = "MP9",
  Gun_SPAS12_01 = "SPAS-12",
  Gun_Shotgun_01 = "SHOTGUN",
  Gun_M4_01 = "M4",
  Gun_FN2000_01 = "FN-2000",
  Gun_W2000_01 = "W2000 SNIPER",
  Gun_Dragunov_01 = "DRAGUNOV SVD",
  Gun_AirRifle_01 = "AIR RIFLE",
  Gun_NailGun_01 = "NAIL GUN",
}

local function format_weapon(raw)
  if not raw or raw == "" then return "" end
  if WEAPON_LABELS[raw] then return WEAPON_LABELS[raw] end
  local clean = raw:gsub("^CC_", ""):gsub("^Gun_", ""):gsub("^Equip_", ""):gsub("^Item_", "")
  clean = clean:gsub("_%d+$", ""):gsub("(%l)(%u)", "%1 %2"):gsub("_", " ")
  clean = clean:gsub("^%s+", ""):gsub("%s+$", "")
  if #clean > 20 then clean = clean:sub(1, 20) end
  return string.upper(clean)
end

local function format_outfit(raw)
  if not raw or raw == "" or raw == "HitmanTemplate" then return "47'S SUIT" end
  local leaf = raw:match("([^!]+)$") or raw
  leaf = leaf:gsub("^HM3AS_", ""):gsub("^HMAS_?", ""):gsub("^HmAs_?", ""):gsub("%-.*$", ""):gsub("#%d+$", "")
  leaf = leaf:gsub("_%d+%a?$", ""):gsub("(%l)(%u)", "%1 %2"):gsub("_", " ")
  leaf = leaf:gsub("%s+", " "):gsub("^%s+", ""):gsub("%s+$", "")
  if leaf == "" then return "DISGUISED" end
  if #leaf > 22 then leaf = leaf:sub(1, 22) end
  return string.upper(leaf)
end

local function apply_vanilla()
  local map = enabled("woa_minimap")
  local sa = enabled("woa_sa_icon")
  local wpn = enabled("woa_weapon")
  obm.hud.set_vanilla_visible("health", not map)
  obm.hud.set_vanilla_visible("compass", not map)
  obm.hud.set_vanilla_visible("weapon", not wpn)
  obm.hud.set_vanilla_visible("rating", not sa)
end

-- Minimap frame helpers -----------------------------------------------------

local function make_frame(cx, cy, radius, pose)
  local fx, fz = pose.fx, pose.fz
  local fl = math.sqrt(fx * fx + fz * fz)
  if fl > 0.0001 then fx, fz = fx / fl, fz / fl end
  local rx, rz = pose.rx, pose.rz
  local rl = math.sqrt(rx * rx + rz * rz)
  if rl > 0.0001 then rx, rz = rx / rl, rz / rl end
  local scale = radius / MAP_RANGE
  local frame = { cx = cx, cy = cy, radius = radius }
  function frame.offset(dx, dz)
    return (dx * rx + dz * rz) * scale, -(dx * fx + dz * fz) * scale
  end
  function frame.angle(dx, dz)
    local ox, oy = frame.offset(dx, dz)
    return math.atan(ox, -oy)
  end
  return frame
end

local function map_corner()
  return obm.hud.logical_to_screen(HUD_MARGIN_X - obm.hud.edge_shift(), 448 - HUD_BOTTOM - MAP_RADIUS * 448 * 2)
end

-- Crossed Silverballers Silent Assassin indicator ---------------------------

local function draw_pistol(cx, cy, s, dir, rgb, alpha)
  -- dir: 1 (pointing up-right) or -1 (pointing up-left)
  local ca, sa_ang = math.cos(dir * -0.68), math.sin(dir * -0.68)
  local function pt(lx, ly)
    return cx + (lx * ca - ly * sa_ang) * s, cy + (lx * sa_ang + ly * ca) * s
  end
  -- Slide / barrel (long sleek Silverballer silhouette)
  local b1x, b1y = pt(-0.82 * dir, -0.22)
  local b2x, b2y = pt(0.95 * dir, -0.22)
  local b3x, b3y = pt(0.95 * dir, 0.05)
  local b4x, b4y = pt(-0.78 * dir, 0.05)
  obm.hud.polygon({ b1x, b1y, b2x, b2y, b3x, b3y, b4x, b4y }, rgb, alpha, true)
  -- Grip angled back from receiver
  local g1x, g1y = pt(-0.68 * dir, 0.02)
  local g2x, g2y = pt(-0.28 * dir, 0.02)
  local g3x, g3y = pt(-0.46 * dir, 0.72)
  local g4x, g4y = pt(-0.82 * dir, 0.66)
  obm.hud.polygon({ g1x, g1y, g2x, g2y, g3x, g3y, g4x, g4y }, rgb, alpha, true)
end

-- Determines WoA's 3-state Silent Assassin status:
--   "green"  intact
--   "amber"  caught on camera only (recoverable by destroying evidence)
--   "red"    permanently lost
local function sa_status(live, preview)
  if not live or live.rating == "N/A" then
    return preview and "green" or nil
  end
  if live.silent_assassin then return "green" end
  local reasons = live.reasons or {}
  local only_camera = (live.caught_on_tape or 0) > 0
    and #reasons <= 1
    and (live.witnesses or 0) == 0
    and (live.bodies_found or 0) == 0
    and (live.target_bodies_found or 0) == 0
    and (live.sedated_bodies_found or 0) == 0
    and (live.cover_blown or 0) == 0
    and (live.innocents_killed or 0) == 0
    and (live.enemies_killed or 0) == 0
    and (live.police_killed or 0) == 0
  if only_camera then return "amber" end
  return "red"
end

local function draw_sa_indicator(cx, cy, r, live, preview)
  local status = sa_status(live, preview)
  if not status then return end
  local rgb = status == "green" and GREEN or (status == "amber" and YELLOW or CRIMSON)
  local pulse = status == "amber" and (0.6 + 0.4 * math.sin(obm.time.now() * 6.5)) or 1.0

  obm.hud.circle(cx, cy, r, OBSIDIAN, 0.84, true, nil, 32)
  obm.hud.circle(cx, cy, r, rgb, 0.85 * pulse, false, math.max(1.5, r * 0.11), 32)
  draw_pistol(cx, cy, r * 0.62, 1, rgb, 0.96 * pulse)
  draw_pistol(cx, cy, r * 0.62, -1, rgb, 0.96 * pulse)
  if status == "amber" then
    local dr = math.max(2.5, r * 0.24)
    obm.hud.circle(cx + r * 0.72, cy - r * 0.72, dr + 1.2, OBSIDIAN, 0.95, true, nil, 16)
    obm.hud.circle(cx + r * 0.72, cy - r * 0.72, dr, AMBER, pulse, true, nil, 16)
  end

  local show_rating, details = obm.rating.display()
  if show_rating and live and live.rating ~= "N/A" then
    local small = r * 0.72
    local tx = cx + r + r * 0.45
    local ty = cy - small * 0.55
    local label = status == "green" and "SILENT ASSASSIN"
      or (status == "amber" and "ERASE RECORDINGS" or live.rating)
    obm.hud.text(tx, ty, small, rgb, 0.92 * pulse, label, true)
    if details and #(live.reasons or {}) > 0 then
      local ry = ty + small * 1.15
      for i = 1, math.min(3, #live.reasons) do
        local reason = live.reasons[i]
        obm.hud.text(tx, ry, small * 0.82, MUTED, 0.85, reason.name .. " " .. tostring(reason.count), true)
        ry = ry + small * 0.95
      end
    end
  end
end

-- Minimap rendering ---------------------------------------------------------

local PERSON_RGB = { guard = ICE, police = BLUE, civilian = MUTED, vip = MUTED }
local DEAD_RGB = { guard = ICE, police = BLUE, target = CRIMSON, optional_target = CRIMSON, civilian = MUTED, vip = MUTED }

local function draw_map_marker(m, unit)
  local alpha = m.other_floor and 0.42 or 0.96
  if m.kind == "point_of_interest" then
    obm.hud.icon("point_of_interest", m.x, m.y, unit * 1.1, { alpha = alpha })
  elseif m.kind == "exit" then
    obm.hud.icon("exit", m.x, m.y, unit * 1.15, { alpha = alpha })
  elseif m.kind == "target" then
    obm.hud.icon("target", m.x, m.y, unit * 0.95, { alpha = alpha })
  elseif m.kind == "dead" then
    local s = unit * 0.72
    local t = math.max(1.4, unit * 0.28)
    obm.hud.line(m.x - s, m.y - s, m.x + s, m.y + s, m.rgb, 0.7 * alpha, t)
    obm.hud.line(m.x - s, m.y + s, m.x + s, m.y - s, m.rgb, 0.7 * alpha, t)
  elseif m.enforcer then
    -- WoA's iconic white dot with dark outline for enforcers.
    local r = math.max(3.2, unit * 0.62)
    obm.hud.circle(m.x, m.y, r + 1.4, BLACK, 0.9 * alpha, true, nil, 16)
    obm.hud.circle(m.x, m.y, r, WHITE, alpha, true, nil, 16)
    obm.hud.circle(m.x, m.y, r + 2.5, WHITE, 0.5 * alpha, false, 1.0, 16)
  elseif m.rgb == MUTED then
    local r = math.max(2.2, unit * 0.42)
    if m.other_floor then
      obm.hud.circle(m.x, m.y, r, 0x9aa4b0, 0.55 * alpha, false, 1.1, 12)
    else
      obm.hud.circle(m.x, m.y, r, 0xc4ccd6, 0.88, true, nil, 12)
    end
  else
    obm.hud.icon("person", m.x, m.y, unit * 0.62,
      { color = m.rgb, angle = m.angle * DEG, hollow = m.other_floor, alpha = alpha })
  end
end

local function draw_minimap(h, player, preview)
  local pose = obm.camera.get_pose()
  if not pose then return end
  local r = MAP_RADIUS * h
  local left, top = map_corner()
  local cx, cy = left + r, top + r
  local frame = make_frame(cx, cy, r - 2, pose)

  -- Dark blueprint slate disc + subtle concentric radar rings & hairline border.
  obm.hud.circle(cx, cy, r + 1.5, BLACK, 0.55, true, nil, 64)
  obm.hud.circle(cx, cy, r, SLATE_BG, 0.80, true, nil, 64)
  obm.hud.circle(cx, cy, r * 0.66, WHITE, 0.08, false, 1.0, 48)
  obm.hud.circle(cx, cy, r * 0.33, WHITE, 0.06, false, 1.0, 36)
  obm.hud.line(cx - r * 0.92, cy, cx + r * 0.92, cy, WHITE, 0.045, 1.0)
  obm.hud.line(cx, cy - r * 0.92, cx, cy + r * 0.92, WHITE, 0.045, 1.0)
  obm.hud.circle(cx, cy, r, ICE, 0.46, false, 1.5, 64)

  -- Crisp North indicator on the rim.
  do
    local nx, ny = frame.offset(0, 1)
    local nl = math.sqrt(nx * nx + ny * ny)
    if nl > 0.0001 then
      nx, ny = nx / nl, ny / nl
      local tick = h * 0.0055
      local tipx, tipy = cx + nx * (r + tick * 0.7), cy + ny * (r + tick * 0.7)
      local bx, by = cx + nx * (r - tick * 0.9), cy + ny * (r - tick * 0.9)
      local sx, sy = -ny * tick * 0.85, nx * tick * 0.85
      obm.hud.polygon({ tipx, tipy, bx + sx, by + sy, bx - sx, by - sy }, CRIMSON, 0.95, true)
      local lsz = h * 0.015
      local lw, lh = obm.hud.text_size(lsz, "N")
      local ax, ay = cx + nx * (r - tick * 2.5), cy + ny * (r - tick * 2.5)
      obm.hud.text(ax - lw * 0.5, ay - lh * 0.5, lsz, WHITE, 0.9, "N", true, false)
    end
  end

  -- Camera-aligned 47 vision cone.
  local facing = frame.angle(player.fx, player.fz)
  do
    local screen = facing - PI * 0.5
    local points = { cx, cy }
    for i = 0, 16 do
      local a = screen - PI / 5.5 + (PI * 2 / 5.5) * i / 16
      points[#points + 1] = cx + math.cos(a) * r * 0.58
      points[#points + 1] = cy + math.sin(a) * r * 0.58
    end
    obm.hud.polygon(points, WHITE, 0.11, true)
  end

  -- Live icons layered cleanly: places -> other floor -> same floor -> enforcers -> targets.
  local unit = h * 0.0064
  local markers = {}
  for _, icon in ipairs(obm.world.map_icons()) do
    local ox, oy = frame.offset(icon.x - player.x, icon.z - player.z)
    local len = math.sqrt(ox * ox + oy * oy)
    local is_target = icon.kind == "target"
    local is_place = icon.kind == "point_of_interest" or icon.kind == "exit"
    local edge = r - unit * (is_target and 2.2 or 1.8)
    local keep = true
    if len > edge then
      if is_target then
        ox, oy = ox * edge / len, oy * edge / len
      else
        keep = false
      end
    end
    local rise = icon.y - player.y
    local other_floor = rise > FLOOR_HEIGHT or rise < -FLOOR_HEIGHT
    if keep and not (other_floor and is_place) then
      local is_enf = icon.kind == "person" and icon.ref ~= nil and obm.ai.is_enforcer(icon.ref)
      local layer = is_place and 1 or (other_floor and 2 or (is_enf and 4 or 3))
      if is_target then layer = 5 end
      markers[#markers + 1] = {
        x = cx + ox, y = cy + oy, kind = icon.kind, layer = layer, other_floor = other_floor,
        enforcer = is_enf,
        rgb = icon.kind == "dead" and (DEAD_RGB[icon.role] or MUTED) or (PERSON_RGB[icon.role] or WHITE),
        angle = frame.angle(icon.fx, icon.fz),
      }
    end
  end
  for layer = 1, 5 do
    for _, m in ipairs(markers) do
      if m.layer == layer then draw_map_marker(m, unit) end
    end
  end

  -- Centered 47 arrow.
  obm.hud.icon("hitman", cx, cy, unit * 1.15, { angle = facing * DEG })

  -- Subtle dynamic health bar below the minimap (only shown when injured or in preview).
  if state.fade.health > 0.01 then
    local bw = r * 1.55
    local bh = math.max(3, h * 0.0048)
    local bx = cx - bw * 0.5
    local by = top + r * 2 + h * 0.008
    local frac = math.max(0, math.min(1, player.health_frac or 1))
    local col = frac < 0.35 and CRIMSON or WHITE
    obm.hud.rect(bx, by, bw, bh, OBSIDIAN, 0.75 * state.fade.health)
    obm.hud.rect(bx, by, bw * frac, bh, col, 0.92 * state.fade.health)
  end

  return left, top, r
end

-- WoA Status Pills & Awareness Bar (above the minimap) ----------------------

local function draw_status_pills(h, left, top, width, player, preview)
  local pill_h = h * 0.028
  local sz = pill_h * 0.64
  local bar_w = math.max(2.5, h * 0.0032)
  local gap = pill_h * 0.20
  local y = top - h * 0.012

  local function pill(text, rgb, alpha)
    if alpha <= 0.01 then return end
    y = y - pill_h
    local tw, th = obm.hud.text_size(sz, text)
    local pw = math.max(width * 0.78, bar_w + pill_h * 0.55 + tw + pill_h * 0.7)
    obm.hud.rect(left, y, pw, pill_h, OBSIDIAN, 0.82 * alpha)
    obm.hud.rect(left, y, bar_w, pill_h, rgb, alpha)
    obm.hud.text(left + bar_w + pill_h * 0.38, y + (pill_h - th) * 0.5, sz, WHITE, alpha, text, true, false)
    y = y - gap * alpha
  end

  if state.fade.zone > 0.01 then
    pill(state.last_zone, state.last_zone_rgb, state.fade.zone)
  end
  if state.fade.suspicion > 0.01 then
    pill(state.last_susp, state.last_susp_rgb, state.fade.suspicion)
  end

  -- Razor-thin awareness meter when tension > 2 (or preview).
  local tension = math.max(0, math.min(1, (player.tension or 0) / 100))
  if preview then tension = math.max(tension, 0.55) end
  if tension > 0.02 then
    local mh = math.max(3, h * 0.0042)
    y = y - mh - h * 0.004
    local col = tension > 0.70 and CRIMSON or (tension > 0.35 and YELLOW or WHITE)
    obm.hud.rect(left, y, width, mh, OBSIDIAN, 0.78)
    obm.hud.rect(left, y, width * tension, mh, col, 0.95)
  end
end

-- Bottom-Right Minimalist Weapon & Disguise Panel ---------------------------

local function draw_weapon_panel(h, player)
  local right, bottom = obm.hud.logical_to_screen(512 - HUD_MARGIN_X + obm.hud.edge_shift(), 448 - HUD_BOTTOM)
  local wname = format_weapon(player.weapon)
  local outfit = format_outfit(player.outfit)
  local accent_w = math.max(2.5, h * 0.0032)
  local pad = h * 0.012

  if wname ~= "" then
    local has_ammo = (player.ammo_mag or 0) > 0 or (player.ammo_reserve or 0) > 0
    local name_sz = h * 0.0185
    local ammo_sz = h * 0.032
    local sub_sz = h * 0.0145
    local nw = obm.hud.text_size(name_sz, wname)
    local ow = obm.hud.text_size(sub_sz, outfit)
    local mag_str = tostring(player.ammo_mag or 0)
    local res_str = " / " .. tostring(player.ammo_reserve or 0)
    local mag_w = has_ammo and (obm.hud.text_size(ammo_sz, mag_str)) or 0
    local res_w = has_ammo and (obm.hud.text_size(ammo_sz * 0.62, res_str)) or 0

    local panel_w = math.max(h * 0.21, math.max(nw, ow, mag_w + res_w) + pad * 2.4 + accent_w)
    local panel_h = has_ammo and (pad * 1.6 + name_sz * 1.2 + ammo_sz * 1.05 + sub_sz * 1.25)
      or (pad * 1.6 + name_sz * 1.3 + sub_sz * 1.25)
    local x = right - panel_w
    local y = bottom - panel_h

    obm.hud.rect(x, y, panel_w, panel_h, OBSIDIAN, 0.78)
    obm.hud.rect(x, y, panel_w, 1.0, ICE, 0.16)
    obm.hud.rect(right - accent_w, y, accent_w, panel_h, CRIMSON, 0.95)

    local cy = y + pad * 0.75
    obm.hud.text(x + pad, cy, name_sz, WHITE, 0.96, wname, true, false)
    cy = cy + name_sz * 1.15
    if has_ammo then
      obm.hud.text(x + pad, cy, ammo_sz, WHITE, 0.98, mag_str, true, false)
      obm.hud.text(x + pad + mag_w, cy + ammo_sz * 0.30, ammo_sz * 0.62, MUTED, 0.9, res_str, true, false)
      cy = cy + ammo_sz * 1.08
    end
    obm.hud.text(x + pad, cy, sub_sz, player.suit_only and YELLOW or MUTED, 0.85, outfit, true, false)
  else
    -- Holstered / unarmed: whisper-quiet disguise chip.
    local sub_sz = h * 0.016
    local ow, oh = obm.hud.text_size(sub_sz, outfit)
    local panel_w = ow + pad * 2.0 + accent_w
    local panel_h = oh + pad * 1.1
    local x = right - panel_w
    local y = bottom - panel_h
    obm.hud.rect(x, y, panel_w, panel_h, OBSIDIAN, 0.66)
    obm.hud.rect(right - accent_w, y, accent_w, panel_h, player.suit_only and YELLOW or ICE, 0.75)
    obm.hud.text(x + pad, y + (panel_h - oh) * 0.5, sub_sz, WHITE, 0.86, outfit, true, false)
  end
end

-- Lifecycle -----------------------------------------------------------------

function Woa.frame(dt)
  apply_vanilla()
  local player = obm.world.player()
  if not player or not player.alive or not obm.hud.game_hud_shown() then
    state.fade.zone, state.fade.suspicion, state.fade.health = 0, 0, 0
    return
  end
  local preview = obm.hud.preview()
  local hostile = player.suspicion_level == "threatening" or player.suspicion_level == "dangerous"
  local susp = player.suspicion_level == "suspicious" or player.suspicion_level == "strange"

  local show_zone = player.trespassing or hostile or preview
  if hostile then
    state.last_zone, state.last_zone_rgb = "COMPROMISED", CRIMSON
  elseif player.trespassing or preview then
    state.last_zone, state.last_zone_rgb = "TRESPASSING", AMBER
  end

  local show_susp = (susp and not hostile) or preview
  if susp or preview then
    state.last_susp = player.suspicion_level == "strange" and "NOTICED" or "SUSPICIOUS"
    state.last_susp_rgb = YELLOW
  end

  local show_hp = (player.health_frac or 1) < 0.99 or preview
  state.fade.zone = approach(state.fade.zone, show_zone and 1 or 0, FADE_RATE, dt)
  state.fade.suspicion = approach(state.fade.suspicion, show_susp and 1 or 0, FADE_RATE, dt)
  state.fade.health = approach(state.fade.health, show_hp and 1 or 0, FADE_RATE, dt)
end

function Woa.hud_draw()
  if not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local h = obm.hud.size().h
  local preview = obm.hud.preview()
  local live = obm.rating.live()

  local left, top, r
  if enabled("woa_minimap") then
    left, top, r = draw_minimap(h, player, preview)
    if left then
      draw_status_pills(h, left, top, r * 2, player, preview)
    end
  end

  if enabled("woa_sa_icon") then
    local sa_r = h * 0.022
    local sa_x, sa_y
    if left and r then
      sa_x = left + r * 2 + sa_r + h * 0.012
      sa_y = top + r * 2 - sa_r
    else
      local cx, cy = obm.hud.logical_to_screen(HUD_MARGIN_X - obm.hud.edge_shift(), 448 - HUD_BOTTOM)
      sa_x, sa_y = cx + sa_r, cy - sa_r
    end
    draw_sa_indicator(sa_x, sa_y, sa_r, live, preview)
  end

  if enabled("woa_weapon") then
    draw_weapon_panel(h, player)
  end
end

return Woa
