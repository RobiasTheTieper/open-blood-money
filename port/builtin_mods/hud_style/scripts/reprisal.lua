-- Reprisal HUD: the minimap and warnings of Feral Interactive's
-- Hitman: Blood Money - Reprisal (2023).
--
-- Minimap: the pause map's live icons around 47, turned with the camera,
-- 20 metres across each way. Replaces the compass and health display; its ring
-- shows health and suspicion, and the glyphs in the bottom gap stand in for
-- warnings. The live rating, when enabled, moves beside the minimap.

local Reprisal = {}

local WHITE = 0xf2eee6
local MUTED = 0x9e9890
local RED = 0xc81822
local TARGET = 0xf04040
local YELLOW = 0xeeca4c
local BLUE = 0x3c82f0
local BLACK = 0x060607
local GREY = 0xb4b4b4

local MAP_RANGE = 2000
local FLOOR_HEIGHT = 250
local WARNING_FADE = 6
local MAP_RADIUS = 0.122
local WARNING_HEIGHT = 0.034
local HUD_MARGIN_X = 48
local WARNING_BOTTOM = 343
local MAP_BOTTOM = 37
local RING_GAP = 0.62

local PI = math.pi
local DEG = 180 / PI

local state = {
  fade = { trespassing = 0, suspicion = 0 },
  last_level = "suspicious",
}

local function enabled(key)
  return obm.config.get(key, true) == true
end

local function approach(value, target, rate, seconds)
  local step = rate * seconds
  if value < target then return math.min(value + step, target) end
  return math.max(value - step, target)
end

local function hostile(level)
  return level == "threatening" or level == "dangerous"
end

local function apply_vanilla(show_rating)
  local minimap = enabled("reprisal_minimap")
  obm.hud.set_vanilla_visible("health", not minimap)
  obm.hud.set_vanilla_visible("compass", not minimap)
  obm.hud.set_vanilla_visible("weapon", true)
  obm.hud.set_vanilla_visible("rating", not (minimap and show_rating))
end

local function diamond(x, y, s, rgb, alpha, thickness)
  obm.hud.polygon({ x, y - s, x + s, y, x, y + s, x - s, y }, rgb, alpha, false, thickness)
end

-- Warnings ------------------------------------------------------------------

local function update_warnings(player, dt)
  local preview = obm.hud.preview()
  local active = {
    trespassing = player.trespassing or preview,
    suspicion = player.suspicion_level ~= "neutral" or preview,
  }
  if player.suspicion_level ~= "neutral" then state.last_level = player.suspicion_level end
  if preview then state.last_level = "suspicious" end
  for key, on in pairs(active) do
    state.fade[key] = approach(state.fade[key], on and 1 or 0, WARNING_FADE, dt)
  end
end

local function draw_warnings(h)
  local height = WARNING_HEIGHT * h
  local text = height * 0.62
  local rule = math.max(2, height * 0.085)
  local min_width = h * 0.165
  local x0, y = obm.hud.logical_to_screen(HUD_MARGIN_X - obm.hud.edge_shift(), WARNING_BOTTOM)
  y = y - height
  for _, key in ipairs({ "trespassing", "suspicion" }) do
    local alpha = state.fade[key]
    if alpha > 0 then
      local words, glyph_rgb, rule_rgb = "TRESPASSING", TARGET, RED
      if key == "suspicion" then
        if state.last_level == "strange" then
          words, glyph_rgb, rule_rgb = "NOTICED", YELLOW, YELLOW
        elseif state.last_level == "suspicious" then
          words, glyph_rgb, rule_rgb = "SUSPICIOUS", YELLOW, YELLOW
        else
          words, glyph_rgb, rule_rgb = "HOSTILE", RED, RED
        end
      end
      local tw, th = obm.hud.text_size(text, words)
      local pad = height * 0.32
      local width = math.max(min_width, rule + height + pad + tw + height * 0.8)
      local x = x0 - (1 - alpha) * height * 0.6
      local stops = { { 0, 0.82 }, { 0.78, 0.81 }, { 0.86, 0.68 }, { 0.93, 0.4 }, { 0.98, 0.12 }, { 1, 0 } }
      for s = 1, 5 do
        local a, b = stops[s], stops[s + 1]
        obm.hud.gradient_rect(x + width * a[1], y, width * (b[1] - a[1]), height, BLACK, a[2] * alpha, b[2] * alpha)
      end
      obm.hud.rect(x, y, rule, height, rule_rgb, alpha)
      local gx, gy = x + rule + height * 0.55, y + height * 0.5
      local s = height * 0.36
      diamond(gx, gy, s, glyph_rgb, alpha, math.max(1.5, height * 0.06))
      if key == "trespassing" then
        obm.hud.icon("trespass", gx, gy, s * 0.5, { color = glyph_rgb, alpha = alpha })
      else
        obm.hud.icon("alert", gx, gy, s * 0.55, { color = glyph_rgb, alpha = alpha })
      end
      obm.hud.text(x + rule + height + pad * 0.6, y + (height - th) * 0.5, text, WHITE, alpha, words, true, false)
      y = y - (height + height * 0.18) * alpha
    end
  end
end

-- Minimap -------------------------------------------------------------------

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

local function ring_arc(cx, cy, radius, thickness, left, fraction, rgb, alpha)
  local start = left and (PI * 0.5 + RING_GAP) or (PI * 0.5 - RING_GAP)
  local span = PI - RING_GAP - 0.07
  local sign = left and 1 or -1
  obm.hud.arc(cx, cy, radius, start * DEG, (start + sign * span) * DEG, 0x3a3a3a, 0.9, thickness)
  local fill = math.max(0, math.min(1, fraction))
  if fill > 0 then
    obm.hud.arc(cx, cy, radius, start * DEG, (start + sign * span * fill) * DEG, rgb, alpha, thickness)
  end
end

local PERSON_RGB = { guard = YELLOW, police = BLUE, civilian = GREY, vip = GREY }
local DEAD_RGB = { guard = YELLOW, police = BLUE, target = RED, optional_target = RED, civilian = GREY, vip = GREY }

local function draw_marker(m, unit)
  local alpha = m.other_floor and 0.45 or 1
  if m.kind == "point_of_interest" then
    obm.hud.icon("point_of_interest", m.x, m.y, unit * 1.2, { alpha = alpha })
  elseif m.kind == "exit" then
    obm.hud.icon("exit", m.x, m.y, unit * 1.25, { alpha = alpha })
  elseif m.kind == "target" then
    obm.hud.icon("target", m.x, m.y, unit * 0.95, { alpha = alpha })
  elseif m.kind == "dead" then
    local s = unit * 0.8
    local thickness = math.max(1.5, unit * 0.3)
    obm.hud.line(m.x - s, m.y - s, m.x + s, m.y + s, m.rgb, 0.75 * alpha, thickness)
    obm.hud.line(m.x - s, m.y + s, m.x + s, m.y - s, m.rgb, 0.75 * alpha, thickness)
  elseif m.rgb == GREY then
    local r = math.max(2.5, unit * 0.45)
    if m.other_floor then
      obm.hud.circle(m.x, m.y, r, 0xc8ccc8, 0.6 * alpha, false, 1.2, 12)
    else
      obm.hud.circle(m.x, m.y, r, 0xc8ccc8, 0.9, true, nil, 12)
      obm.hud.circle(m.x, m.y, r + 0.5, 0x0e1a18, 0.8, false, 1.0, 12)
    end
  else
    obm.hud.icon("person", m.x, m.y, unit * 0.65,
      { color = m.rgb, angle = m.angle * DEG, hollow = m.other_floor, alpha = alpha })
  end
end

local function map_corner()
  return obm.hud.logical_to_screen(HUD_MARGIN_X - obm.hud.edge_shift(), 448 - MAP_BOTTOM - MAP_RADIUS * 448 * 2)
end

local function draw_minimap(h, player)
  local pose = obm.camera.get_pose()
  if not pose then return end
  local outer = MAP_RADIUS * h
  local ring = outer * 0.065
  local glyph = outer * 0.075
  local left, top = map_corner()
  local cx, cy = left + outer, top + outer
  local frame = make_frame(cx, cy, outer - ring * 1.35, pose)
  local r = frame.radius

  obm.hud.circle(cx, cy, outer, BLACK, 0.78, true, nil, 64)
  obm.hud.circle(cx, cy, outer, BLACK, 0.6, false, 2, 64)
  obm.hud.circle(cx, cy, r, 0x24403c, 0.84, true, nil, 64)
  for i = 0, 15 do
    local band = r * 0.02
    obm.hud.circle(cx, cy, r - band * (i + 0.5), BLACK, 0.022 * (16 - i), false, band + 0.5, 64)
  end
  obm.hud.circle(cx, cy, r, 0xffffff, 0.22, false, 1, 64)
  obm.hud.circle(cx, cy, r / 3, 0xffffff, 0.08, false, 1, 48)
  obm.hud.circle(cx, cy, r * 2 / 3, 0xffffff, 0.08, false, 1, 48)

  do
    local nx, ny = frame.offset(0, 1)
    local nl = math.sqrt(nx * nx + ny * ny)
    nx, ny = nx / nl, ny / nl
    local tick = h * 0.006
    local tipx, tipy = cx + nx * (r - tick * 1.6), cy + ny * (r - tick * 1.6)
    local sx, sy = -ny * tick, nx * tick
    local bx, by = cx + nx * r, cy + ny * r
    obm.hud.polygon({ tipx, tipy, bx + sx, by + sy, bx - sx, by - sy }, WHITE, 0.85, true)
    local letter = h * 0.018
    local lw, lh = obm.hud.text_size(letter, "N")
    local ax, ay = cx + nx * (r - tick * 1.6 - letter * 0.6), cy + ny * (r - tick * 1.6 - letter * 0.6)
    obm.hud.text(ax - lw * 0.5, ay - lh * 0.5, letter, WHITE, 0.9, "N", true, false)
  end

  local facing = frame.angle(player.fx, player.fz)
  do
    local screen = facing - PI * 0.5
    local points = { cx, cy }
    for i = 0, 16 do
      local a = screen - PI / 6 + (PI / 3) * i / 16
      points[#points + 1] = cx + math.cos(a) * r * 0.55
      points[#points + 1] = cy + math.sin(a) * r * 0.55
    end
    obm.hud.polygon(points, WHITE, 0.13, true)
  end

  local preview = obm.hud.preview()
  local suspicion = player.tension / 100
  if preview then suspicion = math.max(suspicion, 0.6) end
  local is_hostile = hostile(player.suspicion_level)
  local ring_radius = outer - ring * 0.6
  ring_arc(cx, cy, ring_radius, ring, true, suspicion, is_hostile and RED or YELLOW, 1)
  ring_arc(cx, cy, ring_radius, ring, false, player.health_frac, 0xa8141c, 0.9)

  local unit = h * 0.0066
  local markers = {}
  for _, icon in ipairs(obm.world.map_icons()) do
    local ox, oy = frame.offset(icon.x - player.x, icon.z - player.z)
    local len = math.sqrt(ox * ox + oy * oy)
    local is_target = icon.kind == "target"
    local is_place = icon.kind == "point_of_interest" or icon.kind == "exit"
    local edge = r - unit * (is_target and 2.8 or 2.0)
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
      local layer = is_place and 1 or (other_floor and 2 or 3)
      if is_target then layer = 4 end
      markers[#markers + 1] = {
        x = cx + ox, y = cy + oy, kind = icon.kind, layer = layer, other_floor = other_floor,
        rgb = icon.kind == "dead" and (DEAD_RGB[icon.role] or GREY) or (PERSON_RGB[icon.role] or WHITE),
        angle = frame.angle(icon.fx, icon.fz),
      }
    end
  end
  for layer = 1, 4 do
    for _, m in ipairs(markers) do
      if m.layer == layer then draw_marker(m, unit) end
    end
  end

  obm.hud.icon("hitman", cx, cy, unit * 1.2, { angle = facing * DEG })

  local glyph_radius = outer - glyph * 1.55
  obm.hud.arc(cx, cy, glyph_radius, (PI * 0.5 - RING_GAP) * DEG, (PI * 0.5 + RING_GAP) * DEG, BLACK, 0.85, glyph * 2.9, 16)
  local alert_on = player.suspicion_level ~= "neutral" or preview
  local alert_rgb, alert_alpha = WHITE, 0.45
  if alert_on then alert_rgb, alert_alpha = is_hostile and RED or YELLOW, 1 end
  local trespass_rgb, trespass_alpha = WHITE, 0.45
  if player.trespassing or preview then trespass_rgb, trespass_alpha = TARGET, 1 end
  local health_rgb, health_alpha = WHITE, 0.45
  if player.health_frac < 0.35 then health_rgb, health_alpha = RED, 1 end
  local step = RING_GAP * 0.62
  local ax, ay = cx + math.cos(PI * 0.5 + step) * glyph_radius, cy + math.sin(PI * 0.5 + step) * glyph_radius
  local tx, ty = cx, cy + glyph_radius
  local hx, hy = cx + math.cos(PI * 0.5 - step) * glyph_radius, cy + math.sin(PI * 0.5 - step) * glyph_radius
  local frame_thickness = math.max(1.5, glyph * 0.16)
  diamond(ax, ay, glyph * 1.05, alert_rgb, alert_alpha, frame_thickness)
  obm.hud.icon("alert", ax, ay, glyph * 0.55, { color = alert_rgb, alpha = alert_alpha })
  diamond(tx, ty, glyph * 1.05, trespass_rgb, trespass_alpha, frame_thickness)
  obm.hud.icon("trespass", tx, ty, glyph * 0.55, { color = trespass_rgb, alpha = trespass_alpha })
  obm.hud.icon("health", hx, hy, glyph, { color = health_rgb, alpha = health_alpha })
end

local function draw_rating_beside(h, left, bottom, details)
  local live = obm.rating.live()
  if not live or live.rating == "N/A" then return end
  local reasons = details and live.reasons or {}
  if details and #reasons == 0 and obm.hud.preview() then
    reasons = { { name = "WITNESSES", count = 1 }, { name = "BODIES FOUND", count = 2 } }
  end
  local name_size = h * 0.019
  local small = h * 0.0155
  local line = small * 1.25
  local _, name_h = obm.hud.text_size(name_size, live.rating)
  local y = bottom - name_h - line * (#reasons + 1)
  obm.hud.text(left, y, name_size, WHITE, 0.9, live.rating)
  y = y + name_h
  local suit = live.suit_lost and "SUIT ONLY LOST" or "SUIT ONLY"
  obm.hud.text(left, y, small, live.suit_lost and MUTED or YELLOW, 0.85, suit)
  y = y + line
  for _, reason in ipairs(reasons) do
    local rw = obm.hud.text_size(small, reason.name)
    obm.hud.text(left, y, small, 0xd0c8c0, 0.8, reason.name)
    obm.hud.text(left + rw + small * 0.5, y, small, TARGET, 0.95, tostring(reason.count))
    y = y + line
  end
end

function Reprisal.frame(dt)
  local show_rating = obm.rating.display()
  apply_vanilla(show_rating)
  local player = obm.world.player()
  if not player or not player.alive or not obm.hud.game_hud_shown() then
    state.fade.trespassing, state.fade.suspicion = 0, 0
    return
  end
  update_warnings(player, dt)
end

function Reprisal.hud_draw()
  if not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local h = obm.hud.size().h
  if enabled("reprisal_minimap") then
    draw_minimap(h, player)
    local show_rating, details = obm.rating.display()
    if show_rating then
      local left, top = map_corner()
      local diameter = MAP_RADIUS * h * 2
      local gap = h * 0.01
      draw_rating_beside(h, left + diameter + gap * 1.4, top + diameter - gap, details)
    end
  elseif enabled("reprisal_warnings") then
    draw_warnings(h)
  end
end

return Reprisal
