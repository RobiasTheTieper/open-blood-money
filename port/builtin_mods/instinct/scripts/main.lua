-- Instinct mode, as Feral's Hitman: Blood Money - Reprisal describes it: while
-- the binding is held, time runs at 70 %, the screen edges darken, and the
-- targets (red), guards (yellow) and police (blue) within 25 metres of 47 are
-- tinted and outlined; bystanders within 12 metres get a faint grey outline
-- only. Targets, and anyone within 12 metres, also show through walls. The
-- pause map's targets, points of interest and exits within reach get a marker
-- chip with their distance. As in Reprisal it reaches only what is near 47.
--
-- The outlines are the port's highlight renderer (obm.fx.highlight); this mod
-- chooses who, in which colour, and how strongly.

-- Root units are centimetres (47 is about 190 tall).
local RANGE = 2500
local WALL_RANGE = 1200
local TIME_SCALE = 0.7
local FADE_IN = 5
local FADE_OUT = 3
local HEAD_HEIGHT = 205
-- The darkening of the scene and of its corners.
local DIM = 0.24
local VIGNETTE = 0.4

local COLORS = {
  target = 0xe0302a,
  optional_target = 0xe0302a,
  guard = 0xf0b428,
  police = 0x3c82f0,
  -- Bystanders: a thin cool grey outline, close by only, never through walls.
  civilian = 0xc8c8c8,
  vip = 0xc8c8c8,
}
local GREY = 0xc8c8c8

local BLACK = 0x060607
local WHITE = 0xf2eee6
local RED = 0xc81822
local YELLOW = 0xeeca4c
local GOLD = 0xe8c547

local level = 0

local function approach(value, target, rate, dt)
  local step = rate * dt
  if value < target then return math.min(value + step, target) end
  return math.max(value - step, target)
end

local function scale_color(rgb, strength)
  local r = math.floor(((rgb >> 16) & 0xff) * strength)
  local g = math.floor(((rgb >> 8) & 0xff) * strength)
  local b = math.floor((rgb & 0xff) * strength)
  return (r << 16) | (g << 8) | b
end

local function distance(a, b)
  local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
  return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function highlight(player)
  obm.fx.set_highlight_style({
    dim = DIM * level,
    vignette = VIGNETTE * level,
    occluder = player.ref,
    pulse = 0.5 + 0.5 * math.sin(obm.time.now() * 4),
  })
  for _, actor in ipairs(obm.world.actors()) do
    local color = actor.alive and COLORS[actor.role]
    if color then
      local d = distance(actor, player)
      local bystander = color == GREY
      if d <= (bystander and WALL_RANGE or RANGE) then
        -- Fade in with the mode, and out towards the edge of its reach.
        local strength = level * math.max(0, math.min(1, (RANGE - d) / (RANGE * 0.2)))
        local target = actor.role == "target" or actor.role == "optional_target"
        obm.fx.highlight(actor.ref, scale_color(color, strength), {
          through_walls = not bystander and (target or d < WALL_RANGE),
          outline_only = bystander,
        })
      end
    end
  end
end

obm.on("frame", function()
  local dt = math.min(obm.time.real_dt(), 0.1)
  local player = obm.world.player()
  local playing = obm.hud.game_hud_shown() and player and player.alive
  local held = playing and obm.input.binding_down("instinct")
  level = approach(level, held and 1 or 0, held and FADE_IN or FADE_OUT, dt)
  if not player then level = 0 end
  -- The slowdown leaves the sound's pitch alone.
  obm.time.set_scale(1 - (1 - TIME_SCALE) * level, false)
  if level > 0 then highlight(player) end
end)

-- An Instinct marker: one black chip with the icon on the left, the label in
-- white and the distance in yellow, ruled in red underneath. A stem runs from
-- it down to a gold diamond on the place itself. It stays clear of the
-- picture's edges, where the game's HUD is.
local function marker(hud, px, py, icon, size, label, dist, alpha)
  local label_w, label_h = obm.hud.text_size(size, label)
  local dist_w = obm.hud.text_size(size, dist)
  local pad = size * 0.4
  local icon_r = size * 0.5
  local gap = size * 0.35
  local height = label_h + pad
  local rule = math.max(2, size * 0.08)
  local width = pad + icon_r * 2 + pad + label_w + gap + dist_w + pad
  local margin = hud.h * 0.125
  local x = math.max(margin, math.min(px - width * 0.5, hud.w - margin - width))
  local d = math.max(6, size * 0.26)
  local stem = size * 1.2
  local y = math.max(hud.h * 0.12, math.min(py - d - stem - height - rule, hud.h * 0.75 - height))
  local top = y + height + rule
  if py > top + d then
    local sx = math.max(x + pad, math.min(px, x + width - pad))
    obm.hud.line(sx, top, px, py - d, BLACK, 0.7 * alpha, 3.5)
    obm.hud.line(sx, top, px, py - d, WHITE, 0.8 * alpha, 1.5)
    local e = d + 2
    obm.hud.polygon({ px, py - e, px + e, py, px, py + e, px - e, py }, 0x0d0d0d, 0.9 * alpha)
    obm.hud.polygon({ px, py - d, px + d, py, px, py + d, px - d, py }, GOLD, alpha)
  end
  obm.hud.rect(x, y, width, height, BLACK, 0.8 * alpha)
  obm.hud.rect(x, y + height, width, rule, RED, alpha)
  local icon_size = icon == "target" and icon_r * 0.7 or (icon == "exit" and icon_r * 0.85 or icon_r)
  obm.hud.icon(icon, x + pad + icon_r, y + height * 0.5, icon_size, { alpha = alpha })
  local text_x = x + pad + icon_r * 2 + pad
  local text_y = y + (height - label_h) * 0.5
  obm.hud.text(text_x, text_y, size, WHITE, alpha, label, true, false)
  obm.hud.text(text_x + label_w + gap, text_y, size, YELLOW, alpha, dist, true, false)
end

local LABELS = { target = "TARGET", point_of_interest = "POINT OF INTEREST", exit = "EXIT" }

obm.on("hud_draw", function()
  if level <= 0 or not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local hud = obm.hud.size()
  local size = hud.h * 0.024
  for _, icon in ipairs(obm.world.map_icons()) do
    local label = LABELS[icon.kind]
    if label then
      local d = distance(icon, player)
      if d <= RANGE then
        local sx, sy, on = obm.hud.world_to_screen(icon.x, icon.y + (icon.kind == "target" and HEAD_HEIGHT or 40), icon.z)
        if on then
          marker(hud, sx, sy, icon.kind, size, label, string.format("%dM", math.floor(d / 100 + 0.5)), level)
        end
      end
    end
  end
end)
