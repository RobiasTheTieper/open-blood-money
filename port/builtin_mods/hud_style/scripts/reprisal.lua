-- Reprisal HUD: the minimap and warnings of Feral Interactive's
-- Hitman: Blood Money - Reprisal (2023), placed and timed as
-- docs/development/reprisal-differences/hud.md records them
-- (reprisal_rules.lua holds the rules).
--
-- Everything is laid out as Reprisal's osd.xml lays it out and sized by its
-- UI scale: one unit of `ui` is a pixel of a 1080-line 16:9 screen.
--
-- Minimap: the pause map's live icons around 47, turned with the camera,
-- 20 metres to the rim. Its arcs show suspicion and health, its rim
-- glows with the alert state, and the icons in the bottom notch show
-- trespassing or camera footage. The floor, icons and room names all use
-- the same pause map group.
--
-- Without the minimap, Reprisal shows health and suspicion bars at the lower
-- left (top right with touch controls), the trespass and camera icons beside
-- them, and a compass strip at the top right. With the weapon holstered, the
-- weapon panel stays up, greyed out.

local Rules = require("reprisal_rules")
local Map = require("reprisal_map")
local approach = require("approach")

local Reprisal = {}

local WHITE = 0xf2eee6
local MUTED = 0x9e9890
local RED = 0xc81822
local TARGET = 0xf04040
local YELLOW = 0xeeca4c
local BLUE = 0x4b69cd
local BLACK = 0x060607
local GREY = 0xb4b4b4

local MAP_RANGE = 2000
local WEAPON_DIM = 0.3         -- the panel's opacity with the weapon holstered
-- The height of the screen the HUD's sizes were measured on: ui = S * REF_H.
local REF_H = 1080
-- DrawMinimapInHideout has no registered default (off).
local DRAW_MINIMAP_IN_HIDEOUT = false
-- ShowAmmoWarnings (registered on).
local SHOW_AMMO_WARNINGS = true

local PI = math.pi
local DEG = 180 / PI

local state = {
  holstered = nil,
  weapon_alpha = 1,
  clock = 0,
  map_dt = 0,
  -- The status alerts (Rules.update_alerts).
  alerts = Rules.new_alerts(),
}

-- Reprisal's status texts, under a symbol at the top centre.
local BANNERS = {
  alerted = "GUARDS ALERTED",
  suspicious = "GUARDS SUSPICIOUS",
  camera = "CAUGHT ON CAMERA",
  trespassing = "TRESPASSING",
}

-- The suspicion arc's and bars' colours, as the game's own bar has them:
-- green up to half, yellow past half and red past three quarters.
local SUSPICION_LOW = 0x00ae09
local SUSPICION_MID = 0xe9c616
local SUSPICION_HIGH = 0xda0000

local function enabled(key, default)
  if default == nil then default = true end
  return obm.config.get(key, default) == true
end

-- An 0xAARRGGBB colour as rgb and alpha.
local function argb(c)
  return c & 0xffffff, ((c >> 24) & 0xff) / 255
end

-- The suspicion bar's value, 0 to 100: it rises with the tension at once and
-- falls back slowly, so Reprisal's warnings outlast a passing glance.
local function suspicion_value()
  local value = obm.hud.suspicion_meter()
  if obm.hud.preview() then value = math.max(value, 60) end
  return value
end

local function suspicion_rgb(value)
  if value > 75 then return SUSPICION_HIGH end
  if value > 50 then return SUSPICION_MID end
  return SUSPICION_LOW
end

-- Reprisal leaves the minimap, the bars, the compass and the alerts out of
-- the hideout.
local function in_hideout()
  return not DRAW_MINIMAP_IN_HIDEOUT and obm.scene.name():lower():find("hideout", 1, true) ~= nil
end

-- The live rating is the port's own (LIVE RATING, off): Reprisal's HUD has
-- none.
local function apply_vanilla()
  local minimap = enabled("reprisal_minimap") and not in_hideout()
  obm.hud.set_vanilla_visible("health", false)
  obm.hud.set_vanilla_visible("compass", false)
  obm.hud.set_vanilla_visible("weapon", false)
  obm.hud.set_vanilla_visible("actions", false)
  -- Beside the minimap the HUD draws it; without the minimap the port's own
  -- rating band shows.
  obm.hud.set_vanilla_visible("rating", enabled("reprisal_rating", false) and not minimap)
  -- The status text takes the info display's place (ZOSD keeps one of the
  -- two active), so hints and objectives wait while it shows.
  local status = state.alerts.text and enabled("reprisal_warnings") and not in_hideout()
  obm.hud.set_vanilla_visible("info", not status)
end

local function diamond(x, y, s, rgb, alpha, thickness)
  obm.hud.polygon({ x, y - s, x + s, y, x, y + s, x - s, y }, rgb, alpha, false, thickness)
end

-- Interpolate between the 16:9 store stills and the wider phone preview.
local function phone_width(hud)
  return math.max(0, math.min(1, (hud.w / hud.h - 16/9) / (1920/886 - 16/9)))
end

-- The screen's UI scale and osd.xml layout, with ui, the size of one pixel
-- of the 1080-line screen the HUD was measured on.
local function layout(hud)
  local s = Rules.ui_scale(hud.w, hud.h)
  local L = Rules.layout(hud.w, hud.h, s, hud.dp or 1, hud.touch, hud.touch and hud.left_handed)
  L.s, L.ui = s, s * REF_H
  return L
end

-- The minimap picture inside its osd.xml element, measured from Reprisal's
-- 500px masks and frame. The arcs' outer edge reaches
-- FRAME_OUTER of the element's half side, about a centre FRAME_LIFT of it
-- above the element's.
local FRAME_OUTER = 229 / 250
local FRAME_LIFT = 11 / 250

local function minimap_disc(L)
  local m = L.minimap
  local half = m.w * 0.5
  return m.x + half, m.y + half - FRAME_LIFT * half, FRAME_OUTER * half
end

-- The small glyphs, traced from Reprisal's 1080p Switch screenshots: the
-- security camera, the no-entry sign, and the exclamation mark and cross
-- beside the minimap's notch and the bars. Pure white while they apply;
-- Reprisal greys the warnings out, opaque, when they do not.
local PURE = 0xffffff
local GLYPH_OFF = 0x6a6a6a

-- A polygon given in units of u about x, y.
local function shape(x, y, u, pts, rgb, alpha)
  local out = {}
  for i = 1, #pts, 2 do
    out[i] = x + pts[i] * u
    out[i + 1] = y + pts[i + 1] * u
  end
  obm.hud.polygon(out, rgb, alpha)
end

-- The camera tilted down to the right, its lens apart from its body, on an
-- arm with a foot to the left; g is about half its width.
local CAMERA = {
  { -0.864, -0.831, 0.821, -0.380, 0.609, 0.415, -1.076, -0.036 },
  { 0.858, -0.164, 1.218, -0.234, 1.086, 0.399, 0.978, 0.460, 0.739, 0.232 },
  { -0.535, 0.191, -0.016, 0.321, 0.037, 0.432, -0.188, 0.566, -0.188, 0.966, -0.804, 0.966,
    -0.804, 0.760, -0.391, 0.760, -0.391, 0.537, -0.497, 0.387 },
}

local function draw_camera_glyph(x, y, g, alpha, rgb)
  for _, pts in ipairs(CAMERA) do shape(x, y, g, pts, rgb or PURE, alpha) end
end

-- A ring of outer radius g struck through from upper left to lower right.
-- The renderer strokes circles inside their radius.
local function draw_no_entry(x, y, g, alpha, rgb)
  rgb = rgb or PURE
  local t = g * 0.2966
  obm.hud.circle(x, y, g, rgb, alpha, false, t, 32)
  local d = (g - t * 0.5) * 0.7071
  obm.hud.line(x - d, y - d, x + d, y + d, rgb, alpha, g * 0.314)
end

-- The exclamation mark, a bar narrowing to its foot over a square dot,
-- centred on x, y; u is the minimap disc's radius where it sits in the notch.
local function draw_bang(x, y, u, rgb, alpha)
  shape(x, y, u, { -0.01906, -0.0683, 0.01906, -0.0683, 0.00887, 0.0241, -0.00887, 0.0241 }, rgb, alpha)
  shape(x, y, u, { -0.01576, 0.0394, 0.01576, 0.0394, 0.01576, 0.0678, -0.01576, 0.0678 }, rgb, alpha)
end

-- The cross, on the same scale.
local function draw_plus(x, y, u, rgb, alpha)
  local a, b = 0.0592, 0.01583
  shape(x, y, u, { -b, -a, b, -a, b, -b, a, -b, a, b, b, b, b, a, -b, a, -b, b, -a, b, -a, -b, -b, -b }, rgb, alpha)
end

-- Minimap -------------------------------------------------------------------

-- Proportions and colours measured from Reprisal's 1920 x 1080 Switch
-- screenshots, in fractions of the arcs' outer radius (FRAME_OUTER of the
-- minimap element's half side).
local DISC_R = 194 / 229       -- the map disc
local BAND_R = 0.8761          -- the dark band round the disc ends here
local ARC_R = 0.9017           -- the arcs run from here out to the edge
local HALO_R = 1.0531          -- the faint shadow behind the whole radar
-- Where the arcs end, in degrees from straight up and from straight down.
local ARC_TOP = 30.5
local ARC_FOOT = 28.5
-- Fractions of the disc's radius.
-- The 500px minimap mask cuts a notch from row 404 to row 424.
local NOTCH_TOP = 165 / 194
local NOTCH_HALF = 44 / 194
local NOTCH_FOOT = 185 / 194
local NOTCH_SLOPE = 12 / 20
local GLYPH_Y = 1.0472         -- centre line of the glyphs in and beside the notch
local LOOK_AHEAD = 0.131       -- 47 sits this far below the centre, so more of the way ahead shows
local GRID_CELL = 575          -- world units between grid lines
local DISC_RGB = 0x3a4b48
local FLOOR_RGB = 0x505858
local BAND_RGB = 0x282828
local HALO_RGB = 0x232323
local ARC_TRACK = 0xf7f7f7     -- the arcs' unfilled part, at TRACK_ALPHA
local TRACK_ALPHA = 0.44
local ARC_HEALTH = 0xc42d20

local function make_frame(cx, cy, radius, pose)
  local fx, fz = pose.fx, pose.fz
  local fl = math.sqrt(fx * fx + fz * fz)
  if fl > 0.0001 then fx, fz = fx / fl, fz / fl end
  local rx, rz = pose.rx, pose.rz
  local rl = math.sqrt(rx * rx + rz * rz)
  if rl > 0.0001 then rx, rz = rx / rl, rz / rl end
  local scale = radius / MAP_RANGE
  local frame = { cx = cx, cy = cy, radius = radius, look = LOOK_AHEAD * radius }
  -- A world offset from 47 as a screen offset from the disc's centre.
  function frame.offset(dx, dz)
    return (dx * rx + dz * rz) * scale, frame.look - (dx * fx + dz * fz) * scale
  end
  -- A world direction as a screen angle, clockwise from up.
  function frame.angle(dx, dz)
    return math.atan(dx * rx + dz * rz, dx * fx + dz * fz)
  end
  return frame
end

-- An arc filled from its foot towards its head.
local function ring_arc(cx, cy, radius, thickness, left, fraction, rgb, alpha)
  local foot = left and (90 + ARC_FOOT) or (90 - ARC_FOOT)
  local head = left and (270 - ARC_TOP) or (ARC_TOP - 90)
  obm.hud.arc(cx, cy, radius, foot, head, ARC_TRACK, TRACK_ALPHA, thickness, 64)
  local fill = math.max(0, math.min(1, fraction))
  if fill > 0 then
    obm.hud.arc(cx, cy, radius, foot, foot + (head - foot) * fill, rgb, alpha, thickness, 64)
  end
end

-- The disc less its bottom notch, as clip rectangles: all of it above the
-- notch's flat edge, then strips beside the sloping sides. Each strip is as
-- wide as the notch at its top, so the disc reaches the band everywhere.
local function disc_clips(cx, cy, r)
  local clips = { { cx - r - 2, cy - r - 2, 2 * r + 4, r * (1 + NOTCH_TOP) + 2 } }
  local strips = 6
  local step = (NOTCH_FOOT - NOTCH_TOP) / strips
  for i = 1, strips do
    local y0 = NOTCH_TOP + (i - 1) * step
    local half = NOTCH_HALF + (y0 - NOTCH_TOP) * NOTCH_SLOPE
    local height = (i == strips and (1.01 - y0) or step) * r
    clips[#clips + 1] = { cx - r - 2, cy + y0 * r, r + 2 - half * r, height }
    clips[#clips + 1] = { cx + half * r, cy + y0 * r, r + 2 - half * r, height }
  end
  return clips
end

-- The band round the disc and its notch, outside the shape.
local function draw_band(cx, cy, r, band)
  local foot_x = (NOTCH_HALF + (NOTCH_FOOT - NOTCH_TOP) * NOTCH_SLOPE) * r
  local foot_y = NOTCH_FOOT * r
  local meet = math.atan(foot_y, foot_x) * DEG
  obm.hud.arc(cx, cy, r + band * 0.5, 180 - meet, 360 + meet, BAND_RGB, 1, band, 128)
  local o = band * 0.5
  local d = o * 0.7071
  local pts = {
    { cx - foot_x + d, cy + foot_y + d },
    { cx - NOTCH_HALF * r + d * 0.4142, cy + NOTCH_TOP * r + o },
    { cx + NOTCH_HALF * r - d * 0.4142, cy + NOTCH_TOP * r + o },
    { cx + foot_x - d, cy + foot_y + d },
  }
  for i = 1, 3 do
    obm.hud.line(pts[i][1], pts[i][2], pts[i + 1][1], pts[i + 1][2], BAND_RGB, 1, band)
  end
  for i = 1, 4 do obm.hud.circle(pts[i][1], pts[i][2], o, BAND_RGB, 1, true, nil, 12) end
end

-- The rim glow of Reprisal's alert states, rising over the outer quarter of
-- the disc to alpha at the rim.
local function draw_glow(cx, cy, r, rgb, alpha)
  if alpha <= 0 then return end
  obm.hud.radial_gradient(cx, cy, r * 0.72, r * 0.84, rgb, 0, 0.24 * alpha)
  obm.hud.radial_gradient(cx, cy, r * 0.84, r * 0.92, rgb, 0.24 * alpha, 0.65 * alpha)
  obm.hud.radial_gradient(cx, cy, r * 0.92, r, rgb, 0.65 * alpha, alpha)
end

-- The world-anchored square grid, turned with the camera and ended at the rim.
local function draw_grid(frame, player, r)
  local cx, cy = frame.cx, frame.cy
  local width = math.max(1, r * 0.012)
  for axis = 1, 2 do
    -- Lines of constant world x (axis 1) or z (axis 2).
    local ux, uy = frame.offset(axis == 1 and 1 or 0, axis == 2 and 1 or 0)
    uy = uy - frame.look
    local length = math.sqrt(ux * ux + uy * uy)
    if length > 0 then
      local per_unit = length
      ux, uy = ux / length, uy / length
      local origin = axis == 1 and player.x or player.z
      local shift = uy * frame.look
      local first = math.ceil((origin - 2 * MAP_RANGE) / GRID_CELL)
      for k = first, first + math.ceil(4 * MAP_RANGE / GRID_CELL) do
        local offset = (k * GRID_CELL - origin) * per_unit + shift
        if math.abs(offset) < r then
          local chord = math.sqrt(r * r - offset * offset)
          local x, y = cx + ux * offset, cy + uy * offset
          obm.hud.line(x - uy * chord, y + ux * chord, x + uy * chord, y - ux * chord, 0xdff5ee, 0.1, width)
        end
      end
    end
  end
end

-- Whether the point dx, dy from the disc's centre lies on the disc, outside
-- its bottom notch.
local function on_disc(dx, dy, r)
  if dx * dx + dy * dy > r * r then return false end
  local y = dy / r
  if y <= NOTCH_TOP then return true end
  return math.abs(dx) / r > NOTCH_HALF + (y - NOTCH_TOP) * NOTCH_SLOPE
end

-- Calls draw() clipped to the disc less its notch, for the part of it
-- between rows y0 and y1, in one-pixel rows: the HUD clips only to
-- rectangles. Reprisal's mask cuts the minimap's icons and names at the rim,
-- so they slide out of the disc half in and half out.
local function disc_clipped(cx, cy, r, y0, y1, draw)
  local top = math.max(math.floor(y0), math.floor(cy - r))
  local bottom = math.min(math.ceil(y1), math.ceil(cy + r))
  for y = top, bottom - 1 do
    local a, b = y - cy, y + 1 - cy
    local far = math.max(math.abs(a), math.abs(b))
    if far < r then
      local half = math.sqrt(r * r - far * far)
      local low = math.max(a, b) / r
      local notch = low > NOTCH_TOP and (NOTCH_HALF + (low - NOTCH_TOP) * NOTCH_SLOPE) * r or nil
      if not notch then
        obm.hud.push_clip(cx - half, y, 2 * half, 1)
        draw()
        obm.hud.pop_clip()
      elseif notch < half then
        obm.hud.push_clip(cx - half, y, half - notch, 1)
        draw()
        obm.hud.pop_clip()
        obm.hud.push_clip(cx + notch, y, half - notch, 1)
        draw()
        obm.hud.pop_clip()
      end
    end
  end
end

-- Whether a box of half size hx, hy at dx, dy from the disc's centre is all
-- on the disc, or all off it.
local function box_on_disc(dx, dy, hx, hy, r)
  return on_disc(dx - hx, dy - hy, r) and on_disc(dx + hx, dy - hy, r) and on_disc(dx - hx, dy + hy, r) and
    on_disc(dx + hx, dy + hy, r)
end

-- The map's room and area names on 47's floor, upright; the disc's edge cuts
-- them off.
local function draw_room_labels(frame, player, labels, outer)
  local size = outer * 0.1609
  local r = frame.radius
  for _, label in ipairs(labels) do
    if label.current then
      local ox, oy = frame.offset(label.x - player.x, label.z - player.z)
      local tw, th = obm.hud.text_size(size, label.text, "heavy")
      local hx, hy = tw * 0.5, th * 0.5
      if math.abs(ox) - hx < r and math.abs(oy) - hy < r then
        local function draw()
          obm.hud.text(frame.cx + ox - hx, frame.cy + oy - hy, size, WHITE, 1, label.text, "heavy", true)
        end
        if box_on_disc(ox, oy, hx, hy, r) then
          draw()
        else
          disc_clipped(frame.cx, frame.cy, r, frame.cy + oy - hy, frame.cy + oy + hy, draw)
        end
      end
    end
  end
end

-- Navigation symbols: white tiles edged in black, with black glyphs,
-- measured from Reprisal's Switch screenshots. The glyphs are in fractions
-- of the white tile's side from its top left corner. Ladders get a larger
-- tile than stairs, as in Reprisal.
local STAIRS_TILE = 0.1418     -- half the white side, in disc radii
local LADDER_TILE = 0.1895
local TILE_EDGE = 0.019
local POI_SIZE = 0.2333        -- the point of interest diamond's half diagonal
local STAIRS = { 0.099, 0.904, 0.099, 0.5803, 0.3402, 0.5803, 0.3402, 0.3391, 0.5814, 0.3391, 0.5814, 0.0979,
  0.906, 0.0979, 0.906, 0.1824, 0.6659, 0.1824, 0.6659, 0.4236, 0.4247, 0.4236, 0.4247, 0.6648, 0.1835, 0.6648,
  0.1835, 0.904 }
local STAIRS_ARROWS = { x = 0.809, up = { 0.1314, 0.390, 0.607 }, down = { 0.1314, 0.726, 0.906 } }
-- A ladder's left rail with its rungs reaching into the right rail, and the
-- right rail.
local LADDER = {
  { 0.0958, 0.1002, 0.1913, 0.1002, 0.1913, 0.1951, 0.5424, 0.1951, 0.5424, 0.2901, 0.1913, 0.2901,
    0.1913, 0.4580, 0.5424, 0.4580, 0.5424, 0.5530, 0.1913, 0.5530, 0.1913, 0.7059, 0.5424, 0.7059,
    0.5424, 0.8009, 0.1913, 0.8009, 0.1913, 0.9121, 0.0958, 0.9121 },
  { 0.4946, 0.1002, 0.5901, 0.1002, 0.5901, 0.9121, 0.4946, 0.9121 },
}
local LADDER_ARROWS = { x = 0.7952, up = { 0.1209, 0.2486, 0.4322 }, down = { 0.1268, 0.5677, 0.7628 } }
-- The exit: a frame open on its right, and an arrow out through the gap.
local EXIT = {
  { 0.1149, 0.1319, 0.633, 0.1319, 0.633, 0.3521, 0.5419, 0.3521, 0.5419, 0.2181, 0.2064, 0.2181,
    0.2064, 0.7802, 0.5419, 0.7802, 0.5419, 0.667, 0.633, 0.667, 0.633, 0.8926, 0.1149, 0.8926 },
  { 0.3851, 0.443, 0.7451, 0.443, 0.7451, 0.3213, 0.9149, 0.5128, 0.7451, 0.7043, 0.7451, 0.5774, 0.3851, 0.5774 },
}

-- The white tile of half side s centred on x, y, with its black edge; returns
-- its top left corner and side.
local function nav_tile(x, y, s, edge, alpha)
  obm.hud.rect(x - s - edge, y - s - edge, 2 * (s + edge), 2 * (s + edge), BLACK, alpha)
  obm.hud.rect(x - s, y - s, 2 * s, 2 * s, PURE, alpha)
  return x - s, y - s, 2 * s
end

-- Up and down arrows in a tile: each half width, then the apex and base of
-- the up arrow and the base and apex of the down one.
local function tile_arrows(x0, y0, side, arrows, up, down, alpha)
  local ax = arrows.x
  if up then
    local w, a, b = table.unpack(arrows.up)
    shape(x0, y0, side, { ax, a, ax + w, b, ax - w, b }, BLACK, alpha)
  end
  if down then
    local w, b, a = table.unpack(arrows.down)
    shape(x0, y0, side, { ax - w, b, ax + w, b, ax, a }, BLACK, alpha)
  end
end

local function updown(x, y, s, up, down, alpha)
  local w = s * 0.2
  if up then obm.hud.polygon({ x, y - s * 0.62, x + w, y - s * 0.3, x - w, y - s * 0.3 }, BLACK, alpha) end
  if down then obm.hud.polygon({ x - w, y + s * 0.3, x + w, y + s * 0.3, x, y + s * 0.62 }, BLACK, alpha) end
end

-- Fallback for installs without the optional Reprisal map textures.
local CAR_HALF = 0.227
local CAR = {
  { -0.32, -1, 0.32, -1, 0.50, -0.83, 0.50, 0.88, 0.38, 1, -0.38, 1, -0.50, 0.88, -0.50, -0.83 },
  { -0.40, -0.44, 0, -0.46, 0.40, -0.44, 0.36, -0.15, -0.36, -0.15 },
  { -0.36, 0.41, 0.36, 0.41, 0.40, 0.69, -0.40, 0.69 },
  { -0.39, -0.82, -0.25, -0.95, -0.23, -0.91, -0.35, -0.81 },
  { 0.39, -0.82, 0.25, -0.95, 0.23, -0.91, 0.35, -0.81 },
}

local function draw_navigation(m, r)
  local x, y, alpha = m.x, m.y, 1
  local k = m.kind
  local s, edge = r * STAIRS_TILE, r * TILE_EDGE
  local t = math.max(1.2, s * 0.17)
  if k == "vehicle" then
    if not m.car then
      m.car = {}
      for i, pts in ipairs(CAR) do
        m.car[i] = Rules.vehicle_polygon(pts, x, y, r * CAR_HALF, m.angle)
      end
    end
    for i, pts in ipairs(m.car) do obm.hud.polygon(pts, i == 1 and 0 or 0x6e7f8c, alpha) end
    return
  end
  if k == "guard_quarters" then
    obm.hud.rect(x - s, y - s, 2 * s, 2 * s, BLACK, 0.9 * alpha)
    obm.hud.rect_outline(x - s, y - s, 2 * s, 2 * s, WHITE, alpha, math.max(1, s * 0.12))
    local size = s * 1.05
    local tw, th = obm.hud.text_size(size, "HQ", "heavy")
    obm.hud.text(x - tw * 0.5, y - th * 0.5, size, WHITE, alpha, "HQ", "heavy", false)
    return
  end
  if k == "ladder" then
    local x0, y0, side = nav_tile(x, y, r * LADDER_TILE, edge, alpha)
    for _, pts in ipairs(LADDER) do shape(x0, y0, side, pts, BLACK, alpha) end
    tile_arrows(x0, y0, side, LADDER_ARROWS, true, true, alpha)
    return
  end
  local x0, y0, side = nav_tile(x, y, s, edge, alpha)
  if k == "stairs" or k == "stairs_up" or k == "stairs_down" then
    shape(x0, y0, side, STAIRS, BLACK, alpha)
    tile_arrows(x0, y0, side, STAIRS_ARROWS, k ~= "stairs_down", k ~= "stairs_up", alpha)
  elseif k == "elevator" then
    obm.hud.rect_outline(x - s * 0.74, y - s * 0.66, s * 0.56, s * 1.32, BLACK, alpha, t * 0.8)
    obm.hud.rect_outline(x - s * 0.12, y - s * 0.66, s * 0.56, s * 1.32, BLACK, alpha, t * 0.8)
    updown(x + s * 0.72, y, s, true, true, alpha)
  elseif k == "sewer" then
    obm.hud.circle(x, y, s * 0.62, BLACK, alpha, false, t, 20)
    for i = -1, 1 do obm.hud.line(x - s * 0.45, y + i * s * 0.25, x + s * 0.45, y + i * s * 0.25, BLACK, alpha, t * 0.6) end
  elseif k == "power_switch" then
    obm.hud.polygon({ x + s * 0.12, y - s * 0.75, x - s * 0.42, y + s * 0.08, x + s * 0.02, y + s * 0.08 }, BLACK, alpha)
    obm.hud.polygon({ x - s * 0.02, y - s * 0.08, x + s * 0.42, y - s * 0.08, x - s * 0.12, y + s * 0.75 }, BLACK, alpha)
  end
end

local PERSON_RGB = { guard = YELLOW, police = BLUE, civilian = GREY, vip = GREY }
local DEAD_RGB = { guard = YELLOW, police = BLUE, target = RED, optional_target = RED, civilian = GREY, vip = GREY }
local NAVIGATION = {
  stairs = true, stairs_up = true, stairs_down = true, ladder = true, elevator = true, sewer = true,
  power_switch = true, guard_quarters = true, vehicle = true,
}
-- The people's markers, measured from Reprisal's lossless 1280 x 960 Android
-- screenshots, in disc radii. Guards and police: a face in the role's colour
-- inside a see-through dark band and a thin rim, with a pointer the way they
-- face. The target: the same band and rim in red round a red reticle.
local COIN_FACE = { [YELLOW] = 0xbeac44, [BLUE] = 0x4461bf }
local TARGET_RED = 0xdf202f
local COIN_RIM, COIN_RIM_T, COIN_FACE_R = 0.1295, 0.0105, 0.0843
-- A body: a ring with an X through it, edged in a thin dark line, in the
-- role's colour.
local BODY_RGB = { [YELLOW] = 0x968934, [BLUE] = 0x364d97, [RED] = 0xc1202e, [GREY] = 0x9a9a9a }

-- A pointer from a marker's edge in the direction the person faces.
local function pointer(m, base, tip, half, rgb, alpha)
  local dx, dy = math.sin(m.angle), -math.cos(m.angle)
  local bx, by = m.x + dx * base, m.y + dy * base
  obm.hud.polygon({ m.x + dx * tip, m.y + dy * tip, bx - dy * half, by + dx * half, bx + dy * half, by - dx * half }, rgb, alpha)
end

-- A see-through black diamond with a white rim; s is its half diagonal.
local function black_diamond(x, y, s, rim, alpha)
  obm.hud.polygon({ x, y - s, x + s, y, x, y + s, x - s, y }, BLACK, 0.75 * alpha)
  diamond(x, y, s, PURE, alpha, s * rim)
end

-- A ring with an X through it, the X turned by angle (radians).
local function draw_body(m, r, alpha)
  local rgb = BODY_RGB[m.rgb] or BODY_RGB[GREY]
  local outer, t, spoke, edge = r * 0.1289, r * 0.0267, r * 0.0298, math.max(1, r * 0.0081)
  local reach = outer - t * 0.5
  local function spokes(width, rgb2, a2)
    for k = 0, 1 do
      local ang = m.angle + PI * 0.25 + k * PI * 0.5
      local dx, dy = math.cos(ang) * reach, math.sin(ang) * reach
      obm.hud.line(m.x - dx, m.y - dy, m.x + dx, m.y + dy, rgb2, a2, width)
    end
  end
  obm.hud.circle(m.x, m.y, outer + edge, BLACK, 0.42 * alpha, false, t + 2 * edge, 32)
  spokes(spoke + 2 * edge, BLACK, 0.42 * alpha)
  obm.hud.circle(m.x, m.y, outer, rgb, 0.74 * alpha, false, t, 32)
  spokes(spoke, rgb, 0.74 * alpha)
end

-- The coin's rim and see-through dark band, with the face pointer and its
-- dark backing.
local function draw_coin_base(m, r, rgb, alpha, point)
  pointer(m, r * 0.115, point.tip + r * 0.012, point.half + r * 0.01, BLACK, 0.4 * alpha)
  pointer(m, point.base, point.tip, point.half, rgb, alpha)
  obm.hud.circle(m.x, m.y, r * COIN_RIM, rgb, alpha, false, r * COIN_RIM_T, 32)
  obm.hud.circle(m.x, m.y, r * (COIN_RIM - COIN_RIM_T), BLACK, 0.5 * alpha, true, nil, 32)
end

local function draw_marker(m, r)
  local alpha = m.role == "civilian" and 0x65 / 255 or 1
  if m.sprite then
    Map.marker(m, r, alpha)
  elseif m.nav then
    draw_navigation(m, r)
  elseif m.kind == "point_of_interest" then
    -- A white exclamation mark stepping in twice down to its foot, over a
    -- square dot. In fractions of the half diagonal.
    local s = r * POI_SIZE
    black_diamond(m.x, m.y, s, 0.083, alpha)
    shape(m.x, m.y, s, { -0.141, -0.541, 0.141, -0.541, 0.141, -0.448, 0.108, -0.38, 0.108, -0.139, 0.072, -0.053,
      0.072, 0.146, -0.072, 0.146, -0.072, -0.053, -0.108, -0.139, -0.108, -0.38, -0.141, -0.448 }, PURE, alpha)
    shape(m.x, m.y, s, { -0.1086, 0.2546, 0.1086, 0.2546, 0.1086, 0.4725, -0.1086, 0.4725 }, PURE, alpha)
  elseif m.kind == "ica" or m.kind == "pickup" then
    -- The agency's places (FeralMapIcon_ICA): a smaller diamond lettered
    -- ICA. Pickups have no icon of their own and take the same diamond.
    local s = r * 0.161
    black_diamond(m.x, m.y, s, 0.096, alpha)
    local size = r * 0.187
    local tw = obm.hud.text_size(size, "ICA", "heavy")
    obm.hud.text(m.x - tw * 0.5, m.y - size * 0.5417, size, PURE, alpha, "ICA", "heavy", false)
  elseif m.kind == "exit" then
    local x0, y0, side = nav_tile(m.x, m.y, r * LADDER_TILE, r * 0.0243, alpha)
    for _, pts in ipairs(EXIT) do shape(x0, y0, side, pts, BLACK, alpha) end
  elseif m.kind == "target" then
    draw_coin_base(m, r, TARGET_RED, alpha, { base = r * 0.1435, tip = r * 0.1987, half = r * 0.0608 })
    -- The reticle: a ring crossed by four ticks, round a dot.
    obm.hud.circle(m.x, m.y, r * 0.0852, TARGET_RED, alpha, false, r * 0.0171, 32)
    local a0, a1, t = r * 0.0446, r * 0.1014, r * 0.0162
    for k = 0, 3 do
      local dx, dy = math.cos(m.angle + k * PI * 0.5), math.sin(m.angle + k * PI * 0.5)
      obm.hud.line(m.x + dx * a0, m.y + dy * a0, m.x + dx * a1, m.y + dy * a1, TARGET_RED, alpha, t)
    end
    obm.hud.circle(m.x, m.y, r * 0.0154, TARGET_RED, alpha, true, nil, 12)
  elseif m.kind == "dead" then
    draw_body(m, r, alpha)
  elseif m.rgb == GREY then
    -- Bystanders: pale see-through discs with a small pointer.
    local c = r * 0.079
    pointer(m, c * 0.9, c * 1.6, c * 0.45, PURE, alpha)
    obm.hud.circle(m.x, m.y, c, PURE, alpha, true, nil, 20)
  else
    local face = COIN_FACE[m.rgb] or COIN_FACE[YELLOW]
    draw_coin_base(m, r, face, alpha, { base = r * 0.1565, tip = r * 0.2133, half = r * 0.0487 })
    obm.hud.circle(m.x, m.y, r * COIN_FACE_R, face, alpha, true, nil, 24)
  end
end

-- The notch's status glyphs at Reprisal's single-icon scale (0.139 of the
-- minimap element), in disc radii.
local NOTCH_CAMERA = 0.14
local NOTCH_NO_ENTRY = 0.1436
local NOTCH_SINGLE = 0.139

-- 47: a white ring, dark inside, and an arrowhead whose base curves round it
-- a little way out. The renderer strokes circles inside their radius.
local function draw_hitman(x, y, r, facing)
  local ring_r = r * 0.1510
  local ring_t = math.max(2, r * 0.04465)
  obm.hud.circle(x, y, ring_r - ring_t * 0.5, BLACK, 0.25, true, nil, 32)
  obm.hud.circle(x, y, ring_r, PURE, 1, false, ring_t, 40)
  -- Its sides run 36 degrees either side of the way 47 faces and stop short
  -- of the base, blunt, rather than meeting it in thin points.
  local tip, cut, half = r * 0.294, r * 0.1788, r * 0.0991
  local slope = math.tan(math.rad(36.2))
  local base = math.asin(half / cut)
  local fs, fc = math.sin(facing), math.cos(facing)
  local function at(u, v) return x + u * fc + v * fs, y + u * fs - v * fc end
  local pts = {}
  local function add(u, v)
    local px, py = at(u, v)
    pts[#pts + 1] = px
    pts[#pts + 1] = py
  end
  add(0, tip)
  add(half, tip - half / slope)
  local steps = 10
  for i = 0, steps do
    local a = base - 2 * base * i / steps
    add(math.sin(a) * cut, math.cos(a) * cut)
  end
  add(-half, tip - half / slope)
  obm.hud.polygon(pts, PURE, 1)
end

-- The status icons on the minimap (Rules.minimap_status_icons), drawn only
-- with the alerts on: trespassing and camera footage side by side when both
-- apply, else the one that does, else the trespass icon greyed.
local function draw_minimap_status(L, r, player)
  local m = L.minimap
  local preview = obm.hud.preview()
  local trespassing = player.trespassing or preview
  local camera = player.recorded or preview
  for _, icon in ipairs(Rules.minimap_status_icons(m.x, m.y, m.w, trespassing, camera)) do
    local k = icon.scale / NOTCH_SINGLE
    if Map.available() then
      Map.status(m, icon)
    elseif icon.kind == "camera" then
      draw_camera_glyph(icon.x, icon.y, r * NOTCH_CAMERA * k, 1)
    else
      draw_no_entry(icon.x, icon.y, r * NOTCH_NO_ENTRY * k, 1, icon.kind == "trespass_off" and GLYPH_OFF or nil)
    end
  end
end

-- How far a marker reaches from its centre, in disc radii, as draw_marker
-- draws it: a tile to its corners, a coin to its pointer's tip.
local SQRT2 = math.sqrt(2)
local function marker_reach(kind, nav, rgb)
  if nav then
    if kind == "vehicle" then return CAR_HALF * 1.08 end
    if kind == "ladder" then return (LADDER_TILE + TILE_EDGE) * SQRT2 end
    if kind == "guard_quarters" then return STAIRS_TILE * SQRT2 * 1.06 end
    return (STAIRS_TILE + TILE_EDGE) * SQRT2
  end
  if kind == "point_of_interest" then return POI_SIZE * 1.05 end
  if kind == "ica" or kind == "pickup" then return 0.161 * 1.05 end
  if kind == "exit" then return (LADDER_TILE + 0.0243) * SQRT2 end
  if kind == "target" then return 0.1987 + 0.012 end
  if kind == "dead" then return 0.1289 + 0.0267 * 0.5 + 0.0081 end
  if rgb == GREY then return 0.079 * 1.6 end
  return 0.2133 + 0.012
end

local function draw_minimap(L, player)
  local pose = obm.camera.get_pose()
  if not pose then return end
  local cx, cy, outer = minimap_disc(L)
  local r = DISC_R * outer
  local band = (BAND_R - DISC_R) * outer
  local arc = (1 - ARC_R) * outer
  local frame = make_frame(cx, cy, r, pose)
  local warn = enabled("reprisal_warnings")
  local value = suspicion_value()

  local art = Map.available()
  if art then
    Map.layer(32, L.minimap)
  else
    obm.hud.circle(cx, cy, outer * HALO_R, HALO_RGB, 0.375, true, nil, 128)
  end
  local labels = obm.world.map_labels()
  for _, c in ipairs(disc_clips(cx, cy, r)) do
    obm.hud.push_clip(c[1], c[2], c[3], c[4])
    obm.hud.circle(cx, cy, r + 1, DISC_RGB, 0.95, true, nil, 128)
    obm.hud.floorplan(cx, cy, r, MAP_RANGE, FLOOR_RGB, 0.9, 0, frame.look, true)
    draw_grid(frame, player, r)
    obm.hud.pop_clip()
  end
  draw_room_labels(frame, player, labels, outer)

  -- The arcs show floor(suspicion) and health as Reprisal's alpha-tested
  -- arc pictures do.
  local facing = frame.angle(player.fx, player.fz)
  if art then
    Map.bar(L.minimap, false, Rules.suspicion_fill(value), suspicion_rgb(value))
    Map.bar(L.minimap, true, Rules.health_fill(player.health_frac), PURE)
  else
    draw_band(cx, cy, r, band)
    local ring_radius = outer - arc * 0.5
    ring_arc(cx, cy, ring_radius, arc, true, Rules.suspicion_fill(value), suspicion_rgb(value), 1)
    ring_arc(cx, cy, ring_radius, arc, false, Rules.health_fill(player.health_frac), ARC_HEALTH, 1)
  end

  -- CMapIconDraw submits one batch per icon type. All markers, including
  -- targets, slide behind the same circular mask and its bottom notch.
  local layers
  local icons = obm.world.map_icons({ navigation = true, animals = art })
  layers, state.map_icons = Rules.map_icons(icons, state.previous_icons, state.map_dt, art)
  for id = 0, 29 do
    if id == 10 then
      if art then Map.player(cx, cy + frame.look, r, facing)
      else draw_hitman(cx, cy + frame.look, r, facing) end
    end
    if layers[id] then
      for _, icon in ipairs(layers[id]) do
        local ox, oy = frame.offset(icon.x - player.x, icon.z - player.z)
        local nav = NAVIGATION[icon.kind]
        local rgb = icon.kind == "dead" and (DEAD_RGB[icon.role] or GREY) or (PERSON_RGB[icon.role] or WHITE)
        local reach = art and Map.reach(id, r) or r * marker_reach(icon.kind, nav, rgb)
        if ox * ox + oy * oy < (r + reach) ^ 2 then
          local rotate = icon.kind ~= "dead" or icon.role == "police" or icon.role == "vip"
          local m = {
            x = cx + ox, y = cy + oy, kind = icon.kind, role = icon.role, nav = nav, id = id,
            rgb = rgb, sprite = art, angle = rotate and frame.angle(icon.fx, icon.fz) or 0,
          }
          if box_on_disc(ox, oy, reach, reach, r) then
            draw_marker(m, r)
          else
            disc_clipped(cx, cy, r, m.y - reach, m.y + reach, function() draw_marker(m, r) end)
          end
        end
      end
    end
  end
  -- The alert ring, in the alert colour as it blends (half alpha), laid over
  -- the markers near the rim.
  local ring_rgb, ring_alpha = argb(state.alerts.colour)
  if art then
    Map.layer(31, L.minimap)
    if ring_alpha > 0 then Map.layer(33, L.minimap, ring_alpha, ring_rgb) end
  elseif ring_alpha > 0 then
    for _, c in ipairs(disc_clips(cx, cy, r)) do
      obm.hud.push_clip(c[1], c[2], c[3], c[4])
      draw_glow(cx, cy, r + 1, ring_rgb, ring_alpha)
      obm.hud.pop_clip()
    end
  end

  -- The suspicion and health icons beside the notch, and the status icons
  -- in it.
  if not art then
    local gy = cy + r * GLYPH_Y
    draw_bang(cx - r * 0.3986, gy, r, PURE, 1)
    draw_plus(cx + r * 0.4034, gy, r, PURE, 1)
  end
  if warn then draw_minimap_status(L, r, player) end
end

local function draw_rating_beside(ui, left, bottom, details)
  local live = obm.rating.live()
  if not live or live.rating == "N/A" then return end
  local reasons = details and live.reasons or {}
  if details and #reasons == 0 and obm.hud.preview() then
    reasons = { { name = "WITNESSES", count = 1 }, { name = "BODIES FOUND", count = 2 } }
  end
  local name_size = ui * 0.019
  local small = ui * 0.0155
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

-- Drawn pictures of the fibre wire, syringes and knives in white, for when
-- the item's model gives none: the game's HUD has no picture for them (it
-- shows one fist for every close-combat item). Each fits a box w by h
-- centred on cx, cy.
local function rotated(cx, cy, angle, pts)
  local c, s = math.cos(angle), math.sin(angle)
  local out = {}
  for i = 1, #pts, 2 do
    local x, y = pts[i], pts[i + 1]
    out[#out + 1] = cx + x * c - y * s
    out[#out + 1] = cy + x * s + y * c
  end
  return out
end

local function draw_wire_icon(cx, cy, w, h, alpha)
  -- Proportions of Reprisal's icon: grips leaning right, the loop taller
  -- than the panel's band and overlapping the second grip.
  local u = math.min(w * 0.85, h * 1.4)
  local lean = 0.28
  local tops = {}
  for _, ox in ipairs({ -0.24, -0.01 }) do
    local hx, hy = cx + ox * u, cy + 0.08 * u
    obm.hud.polygon(rotated(hx, hy, lean, { -0.07 * u, -0.38 * u, 0.07 * u, -0.38 * u, 0.08 * u, 0.36 * u, -0.08 * u, 0.36 * u }), WHITE, alpha)
    for k = -1, 1 do
      local notch = rotated(hx, hy, lean, { 0.035 * u, k * 0.15 * u, 0.085 * u, k * 0.15 * u + 0.045 * u })
      obm.hud.line(notch[1], notch[2], notch[3], notch[4], 0x2a2a2a, alpha, math.max(1, u * 0.022))
    end
    local cap = rotated(hx, hy, lean, { 0, 0.37 * u })
    obm.hud.circle(cap[1], cap[2], 0.075 * u, WHITE, alpha, true, nil, 12)
    local top = rotated(hx, hy, lean, { 0, -0.4 * u })
    tops[#tops + 1] = top
  end
  local t = math.max(1.2, u * 0.025)
  local lx, ly = cx + 0.17 * u, cy - 0.06 * u
  local pts = {}
  for i = 0, 39 do
    local a = i / 40 * 2 * PI
    local ex, ey = math.cos(a) * 0.29 * u, math.sin(a) * 0.6 * u
    pts[#pts + 1] = lx + ex * math.cos(0.15) - ey * math.sin(0.15)
    pts[#pts + 1] = ly + ex * math.sin(0.15) + ey * math.cos(0.15)
  end
  obm.hud.polygon(pts, WHITE, alpha, false, t)
  -- The strands from the grips up into the loop.
  obm.hud.line(tops[1][1], tops[1][2], cx - 0.02 * u, cy - 0.66 * u, WHITE, alpha, t)
  obm.hud.line(cx - 0.02 * u, cy - 0.66 * u, lx + 0.02 * u, ly - 0.6 * u, WHITE, alpha, t)
  obm.hud.line(tops[2][1], tops[2][2], cx + 0.1 * u, cy - 0.58 * u, WHITE, alpha, t)
end

-- What a syringe's picture is marked with: Zs for a sedative, a skull for a
-- poison.
local function syringe_mark(template)
  local name = template:lower()
  if not name:find("syringe") then return nil end
  return (name:find("anastetic") and "sleep") or ((name:find("poison") or name:find("heartattack")) and "poison") or nil
end

-- Three Zs rising to the right, the first of text size `size` at x, y.
local function draw_sleep_mark(x, y, size, alpha)
  obm.hud.text(x, y, size, WHITE, alpha, "Z", true, false)
  obm.hud.text(x + size * 0.4, y - size * 0.13, size * 0.8, WHITE, alpha, "Z", true, false)
  obm.hud.text(x + size * 0.73, y - size * 0.23, size * 0.65, WHITE, alpha, "Z", true, false)
end

-- A skull of radius r centred on x, y.
local function draw_skull_mark(x, y, r, alpha)
  obm.hud.circle(x, y, r, WHITE, alpha, true, nil, 14)
  obm.hud.rect(x - 0.6 * r, y + 0.5 * r, 1.2 * r, 0.8 * r, WHITE, alpha)
  obm.hud.circle(x - 0.4 * r, y - 0.1 * r, 0.28 * r, 0x2a2a2a, alpha, true, nil, 8)
  obm.hud.circle(x + 0.4 * r, y - 0.1 * r, 0.28 * r, 0x2a2a2a, alpha, true, nil, 8)
end

-- The mark beside a syringe's silhouette, w by h centred on cx, cy: by the
-- plunger's rod, between its thumb rest and finger grip.
local function draw_syringe_mark(template, cx, cy, w, h, alpha)
  local mark = syringe_mark(template)
  if mark == "sleep" then
    local size = h * 0.5
    draw_sleep_mark(cx - w * 0.39, cy - h * 0.08 - size * 0.8333, size, alpha)
  elseif mark == "poison" then
    draw_skull_mark(cx - w * 0.3, cy + h * 0.24, h * 0.13, alpha)
  end
end

local function draw_syringe_icon(cx, cy, w, h, alpha, mark)
  local u = math.min(w * 0.42, h)
  local a = 0.32
  obm.hud.polygon(rotated(cx, cy, a, { -0.42 * u, -0.07 * u, 0.30 * u, -0.07 * u, 0.30 * u, 0.07 * u, -0.42 * u, 0.07 * u }), WHITE, alpha)
  obm.hud.polygon(rotated(cx, cy, a, { 0.30 * u, -0.035 * u, 0.42 * u, -0.035 * u, 0.42 * u, 0.035 * u, 0.30 * u, 0.035 * u }), WHITE, alpha)
  local n = rotated(cx, cy, a, { 0.42 * u, 0, 0.72 * u, 0 })
  obm.hud.line(n[1], n[2], n[3], n[4], WHITE, alpha, math.max(1, u * 0.02))
  local rod = rotated(cx, cy, a, { -0.62 * u, 0, -0.42 * u, 0 })
  obm.hud.line(rod[1], rod[2], rod[3], rod[4], WHITE, alpha, math.max(1, u * 0.035))
  obm.hud.polygon(rotated(cx, cy, a, { -0.66 * u, -0.13 * u, -0.61 * u, -0.13 * u, -0.61 * u, 0.13 * u, -0.66 * u, 0.13 * u }), WHITE, alpha)
  obm.hud.polygon(rotated(cx, cy, a, { -0.43 * u, -0.15 * u, -0.40 * u, -0.15 * u, -0.40 * u, 0.15 * u, -0.43 * u, 0.15 * u }), WHITE, alpha)
  if mark == "sleep" then
    draw_sleep_mark(cx - 0.52 * u, cy + 0.02 * u, u * 0.3, alpha)
  elseif mark == "poison" then
    draw_skull_mark(cx - 0.34 * u, cy + 0.2 * u, u * 0.1, alpha)
  end
end

local function draw_knife_icon(cx, cy, w, h, alpha)
  local u = math.min(w * 0.42, h)
  local a = -0.12
  obm.hud.polygon(rotated(cx, cy, a, { -0.05 * u, -0.1 * u, 0.62 * u, -0.1 * u, 0.62 * u, -0.02 * u, 0.7 * u, -0.1 * u }), WHITE, alpha)
  obm.hud.polygon(rotated(cx, cy, a, { -0.05 * u, -0.1 * u, 0.7 * u, -0.1 * u, 0.48 * u, 0.1 * u, -0.05 * u, 0.1 * u }), WHITE, alpha)
  obm.hud.polygon(rotated(cx, cy, a, { -0.12 * u, -0.15 * u, -0.05 * u, -0.15 * u, -0.05 * u, 0.15 * u, -0.12 * u, 0.15 * u }), WHITE, alpha)
  obm.hud.polygon(rotated(cx, cy, a, { -0.62 * u, -0.08 * u, -0.12 * u, -0.08 * u, -0.12 * u, 0.08 * u, -0.62 * u, 0.08 * u }), WHITE, alpha)
end

-- True when the item has a silhouette here.
local function draw_item_icon(template, cx, cy, w, h, alpha)
  local name = template:lower()
  if name:find("fiberwire") then
    draw_wire_icon(cx, cy, w, h, alpha)
  elseif name:find("syringe") then
    draw_syringe_icon(cx, cy, w, h, alpha, syringe_mark(template))
  elseif name:find("knife") then
    draw_knife_icon(cx, cy, w, h, alpha)
  else
    return false
  end
  return true
end

-- The weapon panel's colours and proportions, measured from Reprisal's
-- 1080p Switch screenshots.
local BADGE_YELLOW = 0xfdca00
local BADGE_RED = 0xfd0000
local RELOAD_YELLOW = 0xfbc900
-- The ammunition count as ZWeaponDisplay colours it: up to and including the
-- slash 0xffe9c616, the rest 0x7fffffff.
local AMMO_MAGAZINE = 0xe9c616
local AMMO_RESERVE, AMMO_RESERVE_ALPHA = 0xffffff, 0x7f / 255

-- Reprisal's weapon badges, measured from its lossless Android screenshots in
-- fractions of the badge's side: a square frame with rounded outer corners
-- over a thin dark edge, a faint fill, and a figure standing for a search (the
-- weapon shows when frisked) or an exclamation mark (it is not allowed here). Snapped to whole screen pixels
-- so the frame's pieces meet without seams.
local BADGE_FRAME = 0.065
local BADGE_FILL = 0.2
local FRISK = { 0.2088, 0.303, 0.7912, 0.303, 0.7912, 0.3646, 0.5937, 0.3646, 0.5937, 0.8773, 0.5317, 0.8773,
  0.5317, 0.5867, 0.4683, 0.5867, 0.4683, 0.8773, 0.4063, 0.8773, 0.4063, 0.3646, 0.2088, 0.3646 }
local ALERT = { 0.4102, 0.1105, 0.5898, 0.1105, 0.543, 0.5867, 0.457, 0.5867 }
local ALERT_DOT = { 0.4199, 0.7103, 0.5801, 0.7103, 0.5801, 0.8434, 0.4199, 0.8434 }

-- A quarter disc in a frame's corner, from the given angle (degrees,
-- clockwise from the right) round to 90 degrees further.
local function quarter_disc(cx, cy, radius, from, rgb, alpha)
  local pts = { cx, cy }
  for i = 0, 4 do
    local a = math.rad(from + i * 22.5)
    pts[#pts + 1] = cx + math.cos(a) * radius
    pts[#pts + 1] = cy + math.sin(a) * radius
  end
  obm.hud.polygon(pts, rgb, alpha)
end

-- px is one screen pixel in HUD units.
local function weapon_badge(x, y, size, rgb, frisk, alpha, px)
  local function snap(v) return math.floor(v / px + 0.5) * px end
  x, y = snap(x), snap(y)
  local s = snap(size)
  local t = math.max(px, snap(s * BADGE_FRAME))
  local e = math.max(px, snap(s * 0.03))
  local inner = s - 2 * t
  obm.hud.rect(x + t, y - e, inner, e, BLACK, 0.5 * alpha)
  obm.hud.rect(x + t, y + s, inner, e, BLACK, 0.5 * alpha)
  obm.hud.rect(x - e, y + t, e, inner, BLACK, 0.5 * alpha)
  obm.hud.rect(x + s, y + t, e, inner, BLACK, 0.5 * alpha)
  obm.hud.rect(x + t, y + t, inner, inner, rgb, BADGE_FILL * alpha)
  obm.hud.rect(x + t, y, inner, t, rgb, alpha)
  obm.hud.rect(x + t, y + s - t, inner, t, rgb, alpha)
  obm.hud.rect(x, y + t, t, inner, rgb, alpha)
  obm.hud.rect(x + s - t, y + t, t, inner, rgb, alpha)
  quarter_disc(x + t, y + t, t, 180, rgb, alpha)
  quarter_disc(x + s - t, y + t, t, 270, rgb, alpha)
  quarter_disc(x + s - t, y + s - t, t, 0, rgb, alpha)
  quarter_disc(x + t, y + s - t, t, 90, rgb, alpha)
  if frisk then
    obm.hud.circle(x + s * 0.5, y + s * 0.2022, s * 0.0623, rgb, alpha, true, nil, 16)
    shape(x, y, s, FRISK, rgb, alpha)
  else
    shape(x, y, s, ALERT, rgb, alpha)
    shape(x, y, s, ALERT_DOT, rgb, alpha)
  end
end

-- The ammunition warning tag under the screen centre, 0.549 of the height
-- down: a steady one black on a yellow tag, a flashing one white on a red
-- tag, both pulsing (155 + 100 sin 6t) / 255. Sizes measured from
-- Reprisal's lossless Android screenshots, in ui. Reprisal's tags are
-- pictures in its packed data (RedWarningBackground,
-- YellowWarningBackground); these are plain boxes in their colours.
local WARNING_RED = 0xda0000
local function draw_reload_tag(hud, ui, text, flashing)
  local size = ui * 0.0384
  local tw = obm.hud.text_size(size, text, "heavy")
  local pad, box_h = ui * 0.006, ui * 0.0344
  local w = tw + pad * 2
  local x, y = hud.w * 0.5 - w * 0.5, hud.h * 0.549 - box_h * 0.5
  local rgb, alpha = BLACK, 1
  if flashing then
    alpha = Rules.ammo_flash_alpha(state.clock)
    obm.hud.rect(x, y, w, box_h, WARNING_RED, alpha)
    rgb = PURE
  else
    obm.hud.rect(x, y, w, box_h, RELOAD_YELLOW, 1)
  end
  -- The capitals' tops sit a quarter of the size below the line's top.
  local cap = size * 0.5833
  obm.hud.text(x + pad, y + (box_h - cap) * 0.5 - size * 0.25, size, rgb, alpha, text, "heavy", false)
end

-- Reprisal shows the ammunition warnings while the weapon display shows an
-- item; the game picks the text as ZWeaponDisplay does (RELOADING also with
-- no firearm in hand, and no other warning while 47 cannot reload).
local function draw_ammo_warning(hud, ui)
  if not SHOW_AMMO_WARNINGS then return end
  local display, item = obm.hud.weapon_display()
  if not (display and item) then return end
  local text, flashing = obm.player.ammo_warning()
  if text then draw_reload_tag(hud, ui, text, flashing) end
end

-- The weapon panel's layout, measured from Reprisal's 1080p Switch
-- screenshots in ui, against the bottom right corner. Touch keeps its own,
-- larger panel (the touch controls avoid it).
local function weapon_layout(hud, ui)
  local h = hud.h
  if hud.touch then
    local w, lower = h * 0.42, h * 0.066
    local upper = h * 0.092
    return {
      w = w, x = (hud.w - w) * 0.5, y = h * (0.795 + 0.009 * phone_width(hud)), upper = upper, lower = lower,
      icon_y = upper * 0.562, icon_w = w * 0.424, icon_h = upper * 0.768,
      badge = lower * 0.5485, badge_top = lower * 0.2428, badge_right = lower * 0.2102, badge_pitch = lower * 0.8069,
      ammo_x = lower * 0.347, digits = lower * 0.4118, digits_y = lower * 0.5209,
    }
  end
  local w = ui * 0.3454
  return {
    w = w, x = hud.w - w - ui * 0.0227, y = h - ui * 0.1625, upper = ui * 0.0815, lower = ui * 0.0574,
    -- The picture's box: its centre below the panel's top, its size.
    icon_y = ui * 0.044, icon_w = ui * 0.1463, icon_h = ui * 0.0657,
    -- The badges: side, below the lower band's top, from the panel's right,
    -- and apart.
    badge = ui * 0.0315, badge_top = ui * 0.01394, badge_right = ui * 0.01207, badge_pitch = ui * 0.0463,
    -- The ammunition: from the panel's left, the digits' height and their
    -- middle below the lower band's top.
    ammo_x = ui * 0.0199, digits = ui * 0.02364, digits_y = ui * 0.0299,
  }
end

-- The weapon panel, drawn while the game draws its weapon display
-- (ZOSD::ShowWeaponDisplay).
local function draw_weapon(hud, ui, player)
  local display = obm.hud.weapon_display()
  if not display then return end
  local holstered = false
  if not player.weapon or player.weapon == "" then
    if not state.holstered then return end
    player, holstered = state.holstered, true
  end
  local template = holstered and player.weapon or nil
  local P = weapon_layout(hud, ui)
  local x, y, w, upper, lower = P.x, P.y, P.w, P.upper, P.lower
  local fade = state.weapon_alpha
  obm.hud.rect(x, y, w, upper, 0x4d4d4d, 0.67 * fade)
  obm.hud.rect(x, y + upper, w, lower, BLACK, 0.66 * fade)
  -- The item's picture fitted into a box, as Reprisal fits each of its own.
  local ix, iy, iw, ih = x + w / 2, y + P.icon_y, P.icon_w, P.icon_h
  local function label()
    local text = player.weapon:gsub("_", " ")
    local tw, th = obm.hud.text_size(lower * 0.58, text, "heavy")
    obm.hud.text(x + (w - tw) / 2, y + (upper - th) / 2, lower * 0.58, WHITE, fade, text, "heavy")
  end
  -- Holstered, the picture stays clearer than the panel behind it. Every
  -- item as its own model in white; failing that, the wire, syringes and
  -- knives as Reprisal draws them, then the game's sprite.
  local icon_alpha = math.min(1, fade * 2)
  local shown, sw, sh = obm.hud.item_silhouette(ix, iy, iw, ih, player.weapon, icon_alpha)
  if shown then
    draw_syringe_mark(player.weapon, ix, iy, sw, sh, icon_alpha)
  elseif not draw_item_icon(player.weapon, ix, iy, w * 0.5, upper * 0.8, icon_alpha)
    and not obm.hud.weapon_icon(ix, iy, iw, ih, template, icon_alpha) then
    label()
  end
  local badge = P.badge
  local by = y + upper + P.badge_top
  local bx = x + w - P.badge_right - badge
  if player.weapon_disallowed then
    weapon_badge(bx, by, badge, BADGE_RED, false, fade, hud.pixel or 1)
    bx = bx - P.badge_pitch
  end
  if player.weapon_detectable then weapon_badge(bx, by, badge, BADGE_YELLOW, true, fade, hud.pixel or 1) end
  if player.firearm then
    local size = P.digits / 0.5833
    local prefix = tostring(player.ammo_mag) .. "/"
    local tw = obm.hud.text_size(size, prefix, "heavy")
    local tx = x + P.ammo_x
    -- The capitals' tops sit a quarter of the size below the line's top.
    local ty = y + upper + P.digits_y - P.digits * 0.5 - size * 0.25
    obm.hud.text(tx, ty, size, AMMO_MAGAZINE, fade, prefix, "heavy")
    obm.hud.text(tx + tw, ty, size, AMMO_RESERVE, AMMO_RESERVE_ALPHA * fade, tostring(player.ammo_reserve), "heavy")
  end
end

-- Without the minimap ------------------------------------------------------

local COMPASS = { "S", "W", "N", "E" }

-- Heading as the game's compass reads the camera: +x is south, -z west.
local function compass_heading(pose)
  return math.atan(-pose.fz, pose.fx)
end

-- The compass strip fills osd.xml's compass element (20% of the width, 80px
-- high, top right); the letters' middles sit 30px down (compass_text).
-- Details measured from Reprisal's 720p Switch screenshots.
local function draw_compass(L, pose)
  local C, ui = L.compass, L.ui
  local half = C.w * 0.5
  local cx = C.x + half
  local top, base = C.y, C.y + C.h * 0.976
  local quarter = half * 0.4803
  -- A faint rule along the top, a shade under the letters, and a white
  -- base line with the pointer standing on it.
  obm.hud.rect(cx - half, top, 2 * half, base - top, BLACK, 0.3)
  obm.hud.line(cx - half, top, cx + half, top, WHITE, 0.16, math.max(1, ui * 0.0014))
  obm.hud.line(cx - half, base, cx + half, base, WHITE, 1, math.max(1, ui * 0.0028))
  local tri_w, tri_h = ui * 0.0201, ui * 0.0181
  obm.hud.polygon({ cx, base - tri_h, cx + tri_w, base, cx - tri_w, base }, WHITE, 1)
  local heading = compass_heading(pose)
  local size = ui * 0.0417
  for i, letter in ipairs(COMPASS) do
    local offset = (i - 1) * PI * 0.5 - heading
    offset = (offset + PI) % (2 * PI) - PI
    local x = cx + offset / (PI * 0.5) * quarter
    local edge = math.abs(x - cx) / half
    if edge < 1 then
      local alpha = edge < 0.55 and 1 or math.max(0, 1 - (edge - 0.55) / 0.45)
      local tw = obm.hud.text_size(size, letter, "heavy")
      obm.hud.text(x - tw * 0.5, L.compass_text_y - size * 0.5417, size, 0xe6e6e6, alpha, letter, "heavy", false)
    end
  end
end

local BAR_TRACK = 0x777775
local BAR_RED = 0xc22e1f

-- The bars inside osd.xml's original_bars element, in fractions of its width
-- and height, measured from Reprisal's 1080p Switch screenshots: the dark
-- backing's left, the bars' left and width, their height, the health and
-- suspicion bars' tops, the icons' column, and the icons' sizes.
local BARS_BACK, BARS_LEFT, BARS_WIDTH = 0.0405, 0.1132, 0.8618
local BARS_HEIGHT, BARS_HEALTH_Y, BARS_SUSPICION_Y = 0.2125, 0.1500, 0.5936
local BARS_GLYPH_X, BARS_PLUS, BARS_BANG, BARS_BANG_DY = 0.0769, 1.390, 1.540, 0.011
-- The trespass and camera glyphs in fractions of their icon's side.
local ICON_NO_ENTRY, ICON_CAMERA = 0.337, 0.428

-- The health and suspicion bars, mirrored where Reprisal mirrors the picture
-- (top right, with touch controls), with the status icons beside them while
-- the alerts are on: lit while they apply, greyed otherwise.
local function draw_bars(L, player)
  local B = L.bars
  local function across(f)
    if B.mirrored then return B.x + B.w * (1 - f) end
    return B.x + B.w * f
  end
  local function span(f0, f1, y, height, rgb, alpha)
    local x0, x1 = across(f0), across(f1)
    obm.hud.rect(math.min(x0, x1), y, math.abs(x1 - x0), height, rgb, alpha)
  end
  local bar = B.h * BARS_HEIGHT
  local edge = math.max(1, B.h * 0.0278)
  local edge_f = edge / B.w
  local value = suspicion_value()
  local rows = {
    { B.y + B.h * BARS_HEALTH_Y, BAR_RED, Rules.health_fill(player.health_frac) },
    { B.y + B.h * BARS_SUSPICION_Y, suspicion_rgb(value), Rules.suspicion_fill(value) },
  }
  for _, row in ipairs(rows) do
    local y, rgb, frac = row[1], row[2], row[3]
    -- A dark backing round the bar and under its glyph.
    span(BARS_BACK, BARS_LEFT + BARS_WIDTH + edge_f, y - edge, bar + 2 * edge, BLACK, 0.45)
    span(BARS_LEFT, BARS_LEFT + BARS_WIDTH, y, bar, BAR_TRACK, 0.95)
    if frac > 0 then span(BARS_LEFT, BARS_LEFT + BARS_WIDTH * frac, y, bar, rgb, 1) end
  end
  -- The minimap notch's cross and exclamation mark, smaller.
  local gx = across(BARS_GLYPH_X)
  draw_plus(gx, rows[1][1] + bar * 0.5, B.h * BARS_PLUS, PURE, 1)
  draw_bang(gx, rows[2][1] + bar * 0.5 + B.h * BARS_BANG_DY, B.h * BARS_BANG, PURE, 1)
  if not enabled("reprisal_warnings") then return end
  local preview = obm.hud.preview()
  local trespassing = player.trespassing or preview
  local camera = player.recorded or preview
  local T, C = L.trespass_icon, L.camera_icon
  draw_no_entry(T.x + T.w * 0.5, T.y + T.h * 0.5, T.w * ICON_NO_ENTRY, 1, not trespassing and GLYPH_OFF or nil)
  draw_camera_glyph(C.x + C.w * 0.5, C.y + C.h * 0.5, C.w * ICON_CAMERA, 1, not camera and GLYPH_OFF or nil)
end

-- Interaction prompts -------------------------------------------------------

-- Sizes from Reprisal's Switch keyhole prompt, in ui: the
-- lettering, the button disc's radius, and the gap between them.
local PROMPT_TEXT = 0.0406
local PROMPT_DISC = 0.0193
local PROMPT_GAP = 0.0099
local PROMPT_WHITE = 0xf2f2f0
local TAP_RED = 0xc2222c        -- InGame.Tap's colour, 0xffc2222c

-- Reprisal's mark for a held button: a white triangle pointing down onto the
-- top of the disc, its tip cut into the disc with a dark gap. Measured from
-- Reprisal's Android screenshot (EQUIP ... DISGUISE, DRAG BODY), in disc radii
-- from the disc's centre: the flat top 1.19 above, the tip 0.84 above, 1.16
-- wide.
local function hold_mark(x, y, r, alpha)
  local top, tip, half = y - r * 1.19, y - r * 0.84, r * 0.58
  local g = r * 0.12
  obm.hud.polygon({ x - half - g * 1.6, top, x + half + g * 1.6, top, x, tip + g * 1.8 }, 0x161616, 0.9 * alpha)
  obm.hud.polygon({ x - half, top, x + half, top, x, tip }, PROMPT_WHITE, alpha)
end

-- The input that performs a prompt: a key cap, a lettered button or a
-- PlayStation symbol on a white disc. Returns its width.
local function prompt_glyph(x, y, r, e, alpha)
  if e.key then
    local size = r * 1.6
    local tw, th = obm.hud.text_size(size, e.key, "heavy")
    local w = math.max(r * 2, tw + r * 0.9)
    obm.hud.rect(x - r, y - r, w, r * 2, PROMPT_WHITE, alpha)
    obm.hud.text(x - r + (w - tw) * 0.5, y - size * 0.5417, size, BLACK, alpha, e.key, "heavy", false)
    -- The modern keyboard and mouse layout's held keys, marked as its buttons are.
    if e.hold then hold_mark(x - r + w * 0.5, y, r, alpha) end
    return w
  end
  obm.hud.circle(x, y, r, PROMPT_WHITE, alpha, true, nil, 28)
  if e.hold then hold_mark(x, y, r, alpha) end
  local t = math.max(1.5, r * 0.2)
  local symbol = ({ CROSS = "cross", CIRCLE = "circle", SQUARE = "square", TRIANGLE = "triangle" })[e.button or ""]
  if symbol then e = { pad = symbol } end
  if e.button then
    -- The capitals centred on the disc.
    local size = r * (#e.button == 1 and 1.75 or 1.05)
    local tw = obm.hud.text_size(size, e.button, "heavy")
    obm.hud.text(x - tw * 0.5, y - size * 0.5417, size, BLACK, alpha, e.button, "heavy", false)
  elseif e.pad == "cross" then
    local d = r * 0.42
    obm.hud.line(x - d, y - d, x + d, y + d, BLACK, alpha, t)
    obm.hud.line(x - d, y + d, x + d, y - d, BLACK, alpha, t)
  elseif e.pad == "circle" then
    obm.hud.circle(x, y, r * 0.45, BLACK, alpha, false, t, 20)
  elseif e.pad == "square" then
    obm.hud.rect_outline(x - r * 0.42, y - r * 0.42, r * 0.84, r * 0.84, BLACK, alpha, t)
  elseif e.pad == "triangle" then
    obm.hud.polygon({ x, y - r * 0.5, x + r * 0.5, y + r * 0.36, x - r * 0.5, y + r * 0.36 }, BLACK, alpha, false, t)
  end
  return r * 2
end

-- The width of a prompt's verb ("HOLD", InGame.Hold) and the gap after it.
local function prompt_verb(h, e, touch)
  if touch or not e.verb then return 0 end
  local size = h * PROMPT_TEXT
  return obm.hud.text_size(size, e.verb, "heavy") + h * PROMPT_GAP
end

-- How far a prompt's text starts from its left edge.
local function prompt_lead(h, e, touch)
  local size, r = h * PROMPT_TEXT, h * PROMPT_DISC
  if touch then return obm.hud.text_size(size, e.touch_verb or "TAP", "heavy") + size * 0.28 end
  local verb = prompt_verb(h, e, touch)
  if e.key then
    return verb + math.max(r * 2, obm.hud.text_size(r * 1.6, e.key, "heavy") + r * 0.9) + h * PROMPT_GAP
  end
  return verb + r * 2 + h * PROMPT_GAP
end

local function prompt_width(h, e, touch)
  return prompt_lead(h, e, touch) + obm.hud.text_size(h * PROMPT_TEXT, e.text, "heavy")
end

-- One prompt from its left edge x, its middle on cy: the verb if any and
-- the button, or TAP in red on touch, then the text.
local function prompt_row_at(hud, x, cy, e, touch, alpha)
  local h = hud.ui
  local size = h * PROMPT_TEXT
  local ty = cy - size * 0.5417
  if touch then
    obm.hud.text(x, ty, size, TAP_RED, alpha, e.touch_verb or "TAP", "heavy", true)
  else
    if e.verb then obm.hud.text(x, ty, size, PROMPT_WHITE, alpha, e.verb, "heavy", true) end
    prompt_glyph(x + prompt_verb(h, e, touch) + h * PROMPT_DISC, cy, h * PROMPT_DISC, e, alpha)
  end
  obm.hud.text(x + prompt_lead(h, e, touch), ty, size, PROMPT_WHITE, alpha, e.text, "heavy", true)
end

-- The same centred on cx, kept on screen.
local function prompt_row(hud, cx, cy, e, touch, alpha)
  local h = hud.ui
  local w = prompt_width(h, e, touch)
  local x = math.max(h * 0.03, math.min(cx - w * 0.5, hud.w - h * 0.03 - w))
  prompt_row_at(hud, x, cy, e, touch, alpha)
end

-- Where a prompt about an object goes: beside the person or item, else low
-- and right of centre, where Reprisal shows the keyhole and closet prompts.
local function prompt_anchor(hud, e)
  if e.x then
    local lift = e.person and 125 or 25
    local sx, sy, on = obm.hud.world_to_screen(e.x, e.y + lift, e.z)
    if on and sx > hud.w * 0.08 and sx < hud.w * 0.92 and sy > hud.h * 0.12 and sy < hud.h * 0.8 then
      return sx + hud.ui * 0.03, sy, true
    end
  end
  return hud.w * 0.577, hud.h * 0.899, false
end

-- Reprisal's choice list, measured against its cap height c: entries a
-- little under three heights apart, the chosen one between two white rules,
-- and the confirm and cancel buttons below, starting left of the list.
local function draw_chooser(hud, entries, touch)
  local h = hud.ui
  local cancel
  if not touch then
    for i, e in ipairs(entries) do
      local input = e.key or e.button
      if e.action == "cancel" and input and input ~= (entries[1].key or entries[1].button) then
        cancel = table.remove(entries, i)
        break
      end
    end
  end
  local size = h * PROMPT_TEXT
  local c = size * 0.5833
  local pitch = c * 2.9
  local x = hud.w * 0.5
  local rule = c * 12.2
  for _, e in ipairs(entries) do
    rule = math.max(rule, obm.hud.text_size(size, e.text, "heavy") + c * 1.5)
  end
  local top = hud.h * 0.4 - (#entries - 1) * pitch * 0.5 - c * 0.5
  local thick = math.max(1, h * 0.0018)
  for i, e in ipairs(entries) do
    local cap_top = top + (i - 1) * pitch
    obm.hud.text(x, cap_top - size * 0.25, size, PROMPT_WHITE, 1, e.text, "heavy", true)
    if e.selected then
      for _, ry in ipairs({ cap_top - c * 0.44, cap_top + c * 1.78 }) do
        obm.hud.line(x, ry, x + rule, ry, PROMPT_WHITE, 0.8, thick)
      end
    end
  end
  if touch then return end
  local cy = top + (#entries - 1) * pitch + c * 5.67 + c * 0.5
  local confirm = { text = "CONFIRM", key = entries[1].key, button = entries[1].button, pad = entries[1].pad }
  local left = x - c * 1.33
  prompt_row_at(hud, left, cy, confirm, false, 1)
  if cancel then
    local next_x = left + prompt_width(h, confirm, false) + c * 0.8
    prompt_row_at(hud, next_x, cy, { text = "CANCEL", key = cancel.key, button = cancel.button, pad = cancel.pad }, false, 1)
  end
end

local function draw_prompts(hud)
  local entries = obm.hud.actions()
  if #entries == 0 then
    -- On a ladder, drainpipe or climbing wall Reprisal prompts JUMP DOWN
    -- (InGame.FastDismount) with HOLD (InGame.Hold) before the FastDescend
    -- button (0x1718bf4); on touch HOLD in place of TAP, for the crouch
    -- button.
    -- The modern keyboard and mouse layout's is Ctrl, a key cap.
    local button, is_key = obm.input.fast_descend_prompt()
    if not button then return end
    entries = { { text = "JUMP DOWN", button = not is_key and button or nil, key = is_key and button or nil, verb = "HOLD",
      touch_verb = "HOLD" } }
  end
  local h = hud.ui
  local touch = hud.touch
  if entries[1].open then
    -- Only the open menu's own entries: the pickup menu's prompt (its first
    -- item) is another menu that this list cannot choose, and after it the
    -- action menu's CANCEL showed in the middle of the list.
    local open = {}
    for _, e in ipairs(entries) do
      if e.open and e.kind == entries[1].kind then open[#open + 1] = e end
    end
    draw_chooser(hud, open, touch)
    return
  end
  -- The modern layout's prompts in Reprisal's order: the disguise (Y), the
  -- drag (B), placing (X), then A's.
  local RANK = { change_clothes = 1, drag_body = 2, drop_body = 2, place = 3, retrieve = 3 }
  for i, e in ipairs(entries) do e.order = i end
  table.sort(entries, function(a, b)
    local ra, rb = RANK[a.action] or 4, RANK[b.action] or 4
    if ra ~= rb then return ra < rb end
    return a.order < b.order
  end)
  local pitch = h * PROMPT_TEXT * 1.5
  local cx, cy, on_object = prompt_anchor(hud, entries[1])
  local rows = #entries
  local top = on_object and (cy - (rows - 1) * pitch * 0.5) or (cy - (rows - 1) * pitch)
  for i, e in ipairs(entries) do
    local y = top + (i - 1) * pitch
    if on_object then
      -- Left-aligned beside the object rather than centred on it.
      prompt_row_at(hud, cx, y, e, touch, 1)
    else
      prompt_row(hud, cx, y, e, touch, 1)
    end
  end
end

-- Alerts ---------------------------------------------------------------------

-- Reprisal's status alerts (Rules.update_alerts): GUARDS ALERTED past three
-- quarters of the suspicion bar, GUARDS SUSPICIOUS past half (no new text
-- when it falls back from ALERTED), else TRESPASSING or CAUGHT ON CAMERA
-- when either flag changes, TRESPASSING whenever the camera flag is clear.
-- Each text shows for 5 s; the ring and the screen-edge flash take the
-- alert's colour, and the game's OSD sounds play as Reprisal plays them.
local function update_alerts(player, dt)
  local warn = enabled("reprisal_warnings") and not in_hideout()
  local preview = obm.hud.preview()
  local flags = 0
  if player.trespassing or preview then flags = flags | Rules.FLAG_TRESPASSING end
  if player.recorded or preview then flags = flags | Rules.FLAG_CAMERA end
  local sound = Rules.update_alerts(state.alerts, warn, suspicion_value(), flags, dt)
  if sound then obm.hud.osd_sound(sound) end
end

-- The screen-edge flash: strips stepping down in opacity from each edge.
-- Reprisal flashes its full-screen StatusHighlightFrame picture (in its
-- packed data, so the port draws this gradient in its place). The window
-- is placed 8 units down, but on Reprisal the glow still reaches the top
-- edge, so it is drawn from the top here; drawn 8 units down it left the top
-- rows (five pixels on a 960-line handheld) without it.
local function draw_edge_glow(hud, rgb, alpha)
  local depth_x, depth_y = hud.w * 0.11, hud.h * 0.14
  obm.hud.gradient_rect(0, 0, depth_x, hud.h, rgb, alpha, 0)
  obm.hud.gradient_rect(hud.w - depth_x, 0, depth_x, hud.h, rgb, 0, alpha)
  local strips = 14
  for i = 0, strips - 1 do
    local a = alpha * (1 - (i + 0.5) / strips) ^ 1.6
    local hgt = depth_y / strips
    obm.hud.rect(0, i * hgt, hud.w, hgt + 0.5, rgb, a)
    obm.hud.rect(0, hud.h - (i + 1) * hgt, hud.w, hgt + 0.5, rgb, a)
  end
end

-- A red triangle with a dark red fill and a red mark, filling the box from
-- top to bottom and half each side of x (its outer edge, stroke included).
local function draw_warning_triangle(x, top, bottom, half, alpha)
  local t = (bottom - top) * 0.085
  local apex, base, side = top + t * 0.6, bottom - t * 0.45, half - t * 0.55
  local pts = { x, apex, x + side, base, x - side, base }
  obm.hud.polygon(pts, 0x5a0606, 0.72 * alpha)
  for i = 0, 2 do
    local ax, ay = pts[i * 2 + 1], pts[i * 2 + 2]
    local bx, by = pts[((i + 1) % 3) * 2 + 1], pts[((i + 1) % 3) * 2 + 2]
    obm.hud.line(ax, ay, bx, by, 0xf01818, alpha, t)
    obm.hud.circle(ax, ay, t * 0.5, 0xf01818, alpha, true, nil, 10)
  end
  local mid, h = (apex + base) * 0.5, base - apex
  obm.hud.polygon({ x - t * 0.62, apex + h * 0.3, x + t * 0.62, apex + h * 0.3, x + t * 0.45, mid + h * 0.2, x - t * 0.45, mid + h * 0.2 }, 0xf01818, alpha)
  obm.hud.rect(x - t * 0.55, base - h * 0.27, t * 1.1, t * 1.1, 0xf01818, alpha)
end

-- The flash and the status text. Reprisal's status display (as its info
-- display) is anchored at the screen's centre 0.16 of the height down (0.18
-- on a phone), the symbol there and the text pushed down below it; its
-- sizes measured from Reprisal's iPhone screenshot, in ui.
local STATUS_Y = 0.16
local STATUS_SYMBOL = 0.0789
local function draw_banner(hud)
  local A = state.alerts
  local flash_rgb, flash_alpha = argb(A.flash)
  if flash_alpha > 0 then draw_edge_glow(hud, flash_rgb, flash_alpha) end
  local key = A.text
  if not key then return end
  local text = BANNERS[key]
  local alpha = 1
  local ui = hud.ui
  local cx = hud.w * 0.5
  local top = hud.h * STATUS_Y - ui * STATUS_SYMBOL * 0.5
  local bottom = top + ui * STATUS_SYMBOL
  if key == "trespassing" then
    draw_no_entry(cx, (top + bottom) * 0.5, (bottom - top) * 0.363, alpha)
  elseif key == "camera" then
    draw_camera_glyph(cx, (top + bottom) * 0.5, (bottom - top) * 0.42, alpha)
  else
    draw_warning_triangle(cx, top, bottom, ui * 0.0451, alpha)
  end
  local size = ui * 0.0677
  local tw = obm.hud.text_size(size, text, "heavy")
  local ty = top + ui * 0.115 - size * 0.25
  obm.hud.text(cx - tw * 0.5 + size * 0.04, ty + size * 0.05, size, BLACK, 0.55 * alpha, text, "heavy", false)
  obm.hud.text(cx - tw * 0.5, ty, size, 0xe8e8e6, alpha, text, "heavy", false)
end

-- VIEW RETICLE (UseAimIndicator, on): a small mark at the screen centre for
-- the point 47 looks at, while no weapon crosshair shows. Reprisal's picture
-- (pointer_camera_new, placed 16 pixels either side of the centre) is in its
-- packed data; the port draws a thin ring and dot in that space.
local function draw_view_reticle(hud, s)
  if not enabled("reprisal_reticle") or not obm.hud.view_reticle() then return end
  local cx, cy = hud.w * 0.5, hud.h * 0.5
  local r, t = 7 * s, math.max(1, 1.6 * s)
  obm.hud.circle(cx, cy, r + 1, BLACK, 0.35, false, t + 2, 32)
  obm.hud.circle(cx, cy, r, PURE, 0.85, false, t, 32)
  obm.hud.circle(cx, cy, math.max(1, 1.6 * s), PURE, 0.85, true, nil, 12)
end

-- The weapon 47 last held, kept for the greyed panel while it is holstered
-- and still in his inventory.
local function update_weapon_fade(player, dt)
  if player.weapon and player.weapon ~= "" then
    state.holstered = {
      weapon = player.weapon, firearm = player.firearm, ammo_mag = player.ammo_mag,
      ammo_reserve = player.ammo_reserve, weapon_detectable = player.weapon_detectable,
      weapon_disallowed = player.weapon_disallowed,
    }
  elseif state.holstered then
    local carried = false
    for _, item in ipairs(obm.player.inventory()) do
      if item.template == state.holstered.weapon then carried = true break end
    end
    if not carried then state.holstered = nil end
  end
  local target = (player.weapon and player.weapon ~= "") and 1 or WEAPON_DIM
  state.weapon_alpha = approach(state.weapon_alpha, target, 6, dt)
end

function Reprisal.reset_map()
  state.previous_icons, state.map_icons = nil, nil
end

function Reprisal.frame(game_dt)
  -- Keep only consecutive minimap frames. The alert and weapon fades use
  -- real time independently of the map's game time.
  state.map_dt = game_dt
  state.previous_icons, state.map_icons = state.map_icons, nil
  apply_vanilla()
  local player = obm.world.player()
  local dt = obm.time.real_dt()
  state.clock = state.clock + dt
  if not player or not player.alive then
    state.weapon_alpha = 1
    state.alerts = Rules.new_alerts()
    return
  end
  -- The alerts wait, as they are, while the game's HUD is away.
  if not obm.hud.game_hud_shown() then
    state.weapon_alpha = 1
    return
  end
  update_weapon_fade(player, dt)
  update_alerts(player, dt)
end

function Reprisal.hud_draw()
  if not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local hud = obm.hud.size()
  local L = layout(hud)
  hud.ui = L.ui
  local hideout = in_hideout()
  draw_view_reticle(hud, L.s)
  if enabled("reprisal_warnings") and not hideout then draw_banner(hud) end
  draw_prompts(hud)
  draw_weapon(hud, L.ui, player)
  draw_ammo_warning(hud, L.ui)
  -- Reprisal draws neither the minimap nor the bars and compass in the
  -- hideout.
  if hideout then return end
  if enabled("reprisal_minimap") then
    draw_minimap(L, player)
    local show_rating, details = obm.rating.display()
    if show_rating and enabled("reprisal_rating", false) then
      local m, ui = L.minimap, L.ui
      if hud.touch then
        draw_rating_beside(ui, m.x, m.y + m.h + ui * 0.15, details)
      else
        draw_rating_beside(ui, m.x + m.w + ui * 0.014, m.y + m.h - ui * 0.01, details)
      end
    end
  else
    local pose = obm.camera.get_pose()
    if pose then draw_compass(L, pose) end
    draw_bars(L, player)
  end
end

return Reprisal
