-- Reprisal HUD: the minimap and warnings of Feral Interactive's
-- Hitman: Blood Money - Reprisal (2023).
--
-- Minimap: the pause map's live icons around 47, turned with the camera,
-- 20 metres across each way. Its arcs show suspicion and health, its rim
-- glows with the area or alert state, and the glyphs in the bottom notch show
-- suspicion, trespassing or camera footage, and health. The live rating, when
-- enabled, moves beside the minimap.
--
-- Without the minimap, Reprisal shows health and suspicion bars at the lower
-- left, its warning symbols above them, and a compass strip at the top right.
-- With the weapon holstered, the weapon panel stays up, greyed out.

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
local FLOOR_HEIGHT = 250
local MAP_RADIUS = 0.15167
local WEAPON_DIM = 0.3         -- the panel's opacity with the weapon holstered

local PI = math.pi
local DEG = 180 / PI

local state = {
  holstered = nil,
  weapon_alpha = 1,
  banner = nil,
  banner_time = 0,
  flags = {},
}

local BANNER_TIME = 3.2
-- Reprisal's alerts: a symbol over a line of capitals at the top centre, and
-- a highlight round the picture's edges, when the state begins.
local BANNERS = {
  alerted = { text = "GUARDS ALERTED", glow = 0xd2201c },
  suspicious = { text = "GUARDS SUSPICIOUS", glow = 0xd8c22a },
  recorded = { text = "CAUGHT ON CAMERA", glow = 0xf2eee6 },
  trespassing = { text = "TRESPASSING", glow = 0xf2eee6 },
}
local BANNER_ORDER = { "alerted", "suspicious", "recorded", "trespassing" }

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
  obm.hud.set_vanilla_visible("health", false)
  obm.hud.set_vanilla_visible("compass", false)
  obm.hud.set_vanilla_visible("weapon", false)
  obm.hud.set_vanilla_visible("actions", false)
  obm.hud.set_vanilla_visible("rating", not (minimap and show_rating))
end

local function diamond(x, y, s, rgb, alpha, thickness)
  obm.hud.polygon({ x, y - s, x + s, y, x, y + s, x - s, y }, rgb, alpha, false, thickness)
end

-- Interpolate between the 16:9 store stills and the wider phone preview.
local function phone_width(hud)
  return math.max(0, math.min(1, (hud.w / hud.h - 16/9) / (1920/886 - 16/9)))
end

local function map_corner()
  local hud = obm.hud.size()
  local diameter = 2 * MAP_RADIUS * hud.h
  if hud.touch then
    local margin = hud.h * (0.064 + 0.027 * phone_width(hud))
    return hud.left_handed and margin or hud.w - margin - diameter, hud.h * 0.061
  end
  -- The disc's centre in the 1080p Switch screenshots at 16:9, (218.3, 854.5),
  -- and in the 960p Android ones at 4:3, (195.65, 756.75); blended between.
  local t = math.max(0, math.min(1, (hud.w / hud.h - 4 / 3) / (16 / 9 - 4 / 3)))
  return hud.h * (0.2038 - 0.0017 * t) - diameter * 0.5, hud.h * (0.7883 + 0.0029 * t) - diameter * 0.5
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
-- screenshots. MAP_RADIUS reaches the arcs' outer edge; these are fractions
-- of that outer radius.
local DISC_R = 0.8504          -- the map disc
local BAND_R = 0.8761          -- the dark band round the disc ends here
local ARC_R = 0.9017           -- the arcs run from here out to the edge
local HALO_R = 1.0531          -- the faint shadow behind the whole radar
-- Where the arcs end, in degrees from straight up and from straight down.
local ARC_TOP = 30.5
local ARC_FOOT = 28.5
-- Fractions of the disc's radius.
local NOTCH_TOP = 0.845        -- the bottom notch's flat edge
local NOTCH_HALF = 0.21        -- half that edge's width
local NOTCH_FOOT = 0.949       -- where the notch's 45-degree sides meet the rim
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
local ARC_SUSPICION = 0xeacc1c
local TENSION_LOW = 0x02b20c
local GLOW = { [RED] = 0xc81822, [YELLOW] = 0xe6c430, [WHITE] = 0xf4f6f6 }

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

-- Tension runs from green through yellow to red (Reprisal's tutorial).
local function tension_rgb(fraction, is_hostile)
  if is_hostile or fraction >= 0.67 then return ARC_HEALTH end
  if fraction >= 0.34 then return ARC_SUSPICION end
  return TENSION_LOW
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
    local half = NOTCH_HALF + (y0 - NOTCH_TOP)
    local height = (i == strips and (1.01 - y0) or step) * r
    clips[#clips + 1] = { cx - r - 2, cy + y0 * r, r + 2 - half * r, height }
    clips[#clips + 1] = { cx + half * r, cy + y0 * r, r + 2 - half * r, height }
  end
  return clips
end

-- The band round the disc and its notch, outside the shape.
local function draw_band(cx, cy, r, band)
  local foot_x = (NOTCH_HALF + NOTCH_FOOT - NOTCH_TOP) * r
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

-- The rim glow of Reprisal's states: white while trespassing, yellow while
-- suspected and red when hostile, rising over the outer quarter of the disc.
local function draw_glow(cx, cy, r, state, strength)
  if strength <= 0 then return end
  local rgb = GLOW[state]
  local k = (state == RED and 1.1 or 1) * strength
  obm.hud.radial_gradient(cx, cy, r * 0.72, r * 0.84, rgb, 0, 0.13 * k)
  obm.hud.radial_gradient(cx, cy, r * 0.84, r * 0.92, rgb, 0.13 * k, 0.36 * k)
  obm.hud.radial_gradient(cx, cy, r * 0.92, r, rgb, 0.36 * k, 0.55 * k)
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

-- The map's room and area names on 47's floor, upright; the disc's edge cuts
-- them off.
local function draw_room_labels(frame, player, labels, h)
  local size = h * 0.0244
  for _, label in ipairs(labels) do
    if label.current then
      local ox, oy = frame.offset(label.x - player.x, label.z - player.z)
      local tw, th = obm.hud.text_size(size, label.text, "heavy")
      if ox * ox + oy * oy < (frame.radius + tw) ^ 2 then
        obm.hud.text(frame.cx + ox - tw * 0.5, frame.cy + oy - th * 0.5, size, WHITE, 1, label.text, "heavy", true)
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

local function draw_navigation(m, r)
  local x, y, alpha = m.x, m.y, m.other_floor and 0.5 or 1
  local k = m.kind
  local s, edge = r * STAIRS_TILE, r * TILE_EDGE
  local t = math.max(1.2, s * 0.17)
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
local PLACES = { point_of_interest = true, exit = true, pickup = true }
-- Vehicles and helicopters are left off: no Reprisal capture shows them on
-- the radar.
local NAVIGATION = {
  stairs = true, stairs_up = true, stairs_down = true, ladder = true, elevator = true, sewer = true,
  power_switch = true, guard_quarters = true,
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
      local ang = PI * 0.25 + k * PI * 0.5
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
  local alpha = m.other_floor and 0.45 or 1
  if m.nav then
    draw_navigation(m, r)
  elseif m.kind == "point_of_interest" then
    -- A white exclamation mark stepping in twice down to its foot, over a
    -- square dot. In fractions of the half diagonal.
    local s = r * POI_SIZE
    black_diamond(m.x, m.y, s, 0.083, alpha)
    shape(m.x, m.y, s, { -0.141, -0.541, 0.141, -0.541, 0.141, -0.448, 0.108, -0.38, 0.108, -0.139, 0.072, -0.053,
      0.072, 0.146, -0.072, 0.146, -0.072, -0.053, -0.108, -0.139, -0.108, -0.38, -0.141, -0.448 }, PURE, alpha)
    shape(m.x, m.y, s, { -0.1086, 0.2546, 0.1086, 0.2546, 0.1086, 0.4725, -0.1086, 0.4725 }, PURE, alpha)
  elseif m.kind == "pickup" then
    -- The agency's pickups: a smaller diamond lettered ICA.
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
      local dx, dy = math.cos(k * PI * 0.5), math.sin(k * PI * 0.5)
      obm.hud.line(m.x + dx * a0, m.y + dy * a0, m.x + dx * a1, m.y + dy * a1, TARGET_RED, alpha, t)
    end
    obm.hud.circle(m.x, m.y, r * 0.0154, TARGET_RED, alpha, true, nil, 12)
  elseif m.kind == "dead" then
    draw_body(m, r, alpha)
  elseif m.rgb == GREY then
    -- Bystanders: pale see-through discs with a small pointer.
    local c = r * 0.079
    local a = (m.other_floor and 0.24 or 0.48)
    pointer(m, c * 0.9, c * 1.6, c * 0.45, 0xffffff, a)
    obm.hud.circle(m.x, m.y, c, 0xffffff, a, true, nil, 20)
  else
    local face = COIN_FACE[m.rgb] or COIN_FACE[YELLOW]
    draw_coin_base(m, r, face, alpha, { base = r * 0.1565, tip = r * 0.2133, half = r * 0.0487 })
    if m.other_floor then
      obm.hud.circle(m.x, m.y, r * COIN_FACE_R, face, alpha, false, math.max(1, r * 0.015), 24)
    else
      obm.hud.circle(m.x, m.y, r * COIN_FACE_R, face, alpha, true, nil, 24)
    end
  end
end

-- The radar's state: which glow and which glyph the notch shows.
local function radar_state(player, preview)
  if hostile(player.suspicion_level) then return RED end
  if player.suspicion_level == "suspicious" or player.suspicion_level == "strange" or preview then return YELLOW end
  if player.trespassing then return WHITE end
  return nil
end

local glow = { rgb = nil, strength = 0 }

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

local function draw_minimap(h, player)
  local pose = obm.camera.get_pose()
  if not pose then return end
  local outer = MAP_RADIUS * h
  local r = DISC_R * outer
  local band = (BAND_R - DISC_R) * outer
  local arc = (1 - ARC_R) * outer
  local left, top = map_corner()
  local cx, cy = left + outer, top + outer
  local frame = make_frame(cx, cy, r, pose)
  local preview = obm.hud.preview()

  local state = radar_state(player, preview)
  if state then glow.rgb = state end
  glow.strength = approach(glow.strength, state and 1 or 0, 3, obm.time.real_dt())

  obm.hud.circle(cx, cy, outer * HALO_R, HALO_RGB, 0.375, true, nil, 128)
  local labels = obm.world.map_labels()
  for _, c in ipairs(disc_clips(cx, cy, r)) do
    obm.hud.push_clip(c[1], c[2], c[3], c[4])
    obm.hud.circle(cx, cy, r + 1, DISC_RGB, 0.95, true, nil, 128)
    obm.hud.floorplan(cx, cy, r, MAP_RANGE, FLOOR_RGB, 0.9, 0, frame.look)
    draw_grid(frame, player, r)
    draw_room_labels(frame, player, labels, h)
    obm.hud.pop_clip()
  end
  draw_band(cx, cy, r, band)

  local facing = frame.angle(player.fx, player.fz)
  local suspicion = player.tension / 100
  if preview then suspicion = math.max(suspicion, 0.6) end
  local is_hostile = hostile(player.suspicion_level)
  local ring_radius = outer - arc * 0.5
  ring_arc(cx, cy, ring_radius, arc, true, is_hostile and 1 or suspicion, tension_rgb(suspicion, is_hostile), 1)
  ring_arc(cx, cy, ring_radius, arc, false, player.health_frac, ARC_HEALTH, 1)

  local unit = r * 0.0915
  local markers = {}
  local notch_y = cy + r * NOTCH_TOP
  for _, icon in ipairs(obm.world.map_icons({ navigation = true })) do
    local ox, oy = frame.offset(icon.x - player.x, icon.z - player.z)
    local len = math.sqrt(ox * ox + oy * oy)
    local is_target = icon.kind == "target"
    local nav = NAVIGATION[icon.kind]
    local is_place = PLACES[icon.kind] or nav
    local edge = r - unit * (is_target and 2.8 or (nav and 2.2 or 2.0))
    local keep = true
    if len > edge then
      if is_target then
        ox, oy = ox * edge / len, oy * edge / len
      else
        keep = false
      end
    end
    -- Nothing but a target pinned to the rim sits in the notch.
    if keep and not is_target and cy + oy > notch_y - unit and math.abs(ox) < r * (NOTCH_HALF + 0.12) then keep = false end
    local rise = icon.y - player.y
    local other_floor = rise > FLOOR_HEIGHT or rise < -FLOOR_HEIGHT
    if keep and not (other_floor and PLACES[icon.kind]) then
      local layer = is_place and 1 or (other_floor and 2 or 3)
      if is_target then layer = 4 end
      markers[#markers + 1] = {
        x = cx + ox, y = cy + oy, kind = icon.kind, layer = layer, other_floor = other_floor, nav = nav,
        rgb = icon.kind == "dead" and (DEAD_RGB[icon.role] or GREY) or (PERSON_RGB[icon.role] or WHITE),
        angle = frame.angle(icon.fx, icon.fz),
      }
    end
  end
  for layer = 1, 4 do
    for _, m in ipairs(markers) do
      if m.layer == layer then draw_marker(m, r) end
    end
  end
  -- Reprisal lays the rim glow over the markers, tinting those near the edge.
  if glow.rgb then
    for _, c in ipairs(disc_clips(cx, cy, r)) do
      obm.hud.push_clip(c[1], c[2], c[3], c[4])
      draw_glow(cx, cy, r + 1, glow.rgb, glow.strength)
      obm.hud.pop_clip()
    end
  end

  draw_hitman(cx, cy + frame.look, r, facing)

  -- The glyphs in and beside the notch: suspicion, the area or camera
  -- warning, health.
  local gy = cy + r * GLYPH_Y
  draw_bang(cx - r * 0.3986, gy, r, PURE, 1)
  local warn = enabled("reprisal_warnings")
  if warn and (player.recorded or preview) then
    draw_camera_glyph(cx, gy, r * 0.14, 1)
  else
    local on = warn and player.trespassing
    draw_no_entry(cx, gy, r * 0.1436, 1, not on and GLYPH_OFF or nil)
  end
  draw_plus(cx + r * 0.4034, gy, r, PURE, 1)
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
local PANEL_TEXT = 0xdedddd
local AMMO_YELLOW = 0xdaba15
local BADGE_YELLOW = 0xfdca00
local BADGE_RED = 0xfd0000
local RELOAD_YELLOW = 0xfbc900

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

-- Reprisal's ammunition reminder under the crosshair while the magazine runs
-- low: RELOAD with rounds left to load, LOW AMMO without. Measured from its
-- lossless Android screenshots.
local function draw_reload_tag(hud, text, alpha)
  local h = hud.h
  local size = h * 0.0384
  local tw = obm.hud.text_size(size, text, "heavy")
  local pad, box_h = h * 0.006, h * 0.0344
  local w = tw + pad * 2
  local x, y = hud.w * 0.5 - w * 0.5, h * 0.5589 - box_h * 0.5
  obm.hud.rect(x, y, w, box_h, RELOAD_YELLOW, alpha)
  -- The capitals' tops sit a quarter of the size below the line's top.
  local cap = size * 0.5833
  obm.hud.text(x + pad, y + (box_h - cap) * 0.5 - size * 0.25, size, BLACK, alpha, text, "heavy", false)
end

-- The weapon panel's layout. Reprisal shapes it for the screen: measured
-- from its 1080p Switch screenshots at 16:9 and its 960p Android ones at 4:3,
-- in screen heights, and blended between for the shapes between. Touch
-- keeps its own, larger panel.
local function weapon_layout(hud)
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
  local t = math.max(0, math.min(1, (hud.w / h - 4 / 3) / (16 / 9 - 4 / 3)))
  local function at(four_three, sixteen_nine) return h * (four_three + (sixteen_nine - four_three) * t) end
  local w = at(0.3125, 0.3454)
  return {
    w = w, x = hud.w - w - at(0.0219, 0.0227), y = at(0.8604, 0.8375), upper = at(0.0677, 0.0815), lower = at(0.049, 0.0574),
    -- The picture's box: its centre below the panel's top, its size.
    icon_y = at(0.0286, 0.044), icon_w = at(0.125, 0.1463), icon_h = at(0.0552, 0.0657),
    -- The badges: side, below the lower band's top, from the panel's right,
    -- and apart.
    badge = at(0.0332, 0.0315), badge_top = at(0.00115, 0.01394), badge_right = at(0.01354, 0.01207),
    badge_pitch = at(0.049, 0.0463),
    -- The ammunition: from the panel's left, the digits' height and their
    -- middle below the lower band's top.
    ammo_x = at(0.0199, 0.0199), digits = at(0.025, 0.02364), digits_y = at(0.01875, 0.0299),
  }
end

local function draw_weapon(hud, player)
  local holstered = false
  if not player.weapon or player.weapon == "" then
    if not state.holstered then return end
    player, holstered = state.holstered, true
  end
  local template = holstered and player.weapon or nil
  local h = hud.h
  local L = weapon_layout(hud)
  local x, y, w, upper, lower = L.x, L.y, L.w, L.upper, L.lower
  local fade = state.weapon_alpha
  obm.hud.rect(x, y, w, upper, 0x4d4d4d, 0.67 * fade)
  obm.hud.rect(x, y + upper, w, lower, BLACK, 0.66 * fade)
  -- The item's picture fitted into a box, as Reprisal fits each of its own.
  local ix, iy, iw, ih = x + w / 2, y + L.icon_y, L.icon_w, L.icon_h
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
  local badge = L.badge
  local by = y + upper + L.badge_top
  local bx = x + w - L.badge_right - badge
  if player.weapon_disallowed then
    weapon_badge(bx, by, badge, BADGE_RED, false, fade, hud.pixel or 1)
    bx = bx - L.badge_pitch
  end
  if player.weapon_detectable then weapon_badge(bx, by, badge, BADGE_YELLOW, true, fade, hud.pixel or 1) end
  if player.firearm then
    local size = L.digits / 0.5833
    local prefix = tostring(player.ammo_mag) .. "/"
    local tw = obm.hud.text_size(size, prefix, "heavy")
    local tx = x + L.ammo_x
    -- The capitals' tops sit a quarter of the size below the line's top.
    local ty = y + upper + L.digits_y - L.digits * 0.5 - size * 0.25
    obm.hud.text(tx, ty, size, PANEL_TEXT, fade, prefix, "heavy")
    obm.hud.text(tx + tw, ty, size, AMMO_YELLOW, fade, tostring(player.ammo_reserve), "heavy")
    local capacity = player.ammo_capacity or 0
    local low = player.ammo_mag == 0 or (capacity > 0 and player.ammo_mag <= capacity * 0.3)
    if low and not holstered and (player.ammo_reserve > 0 or player.ammo_mag > 0) then
      draw_reload_tag(hud, player.ammo_reserve > 0 and "RELOAD" or "LOW AMMO", fade)
    end
  end
end

-- Without the minimap ------------------------------------------------------

local COMPASS = { "S", "W", "N", "E" }

-- Heading as the game's compass reads the camera: +x is south, -z west.
local function compass_heading(pose)
  return math.atan(-pose.fz, pose.fx)
end

-- Measured from Reprisal's 720p Switch screenshots, in screen heights.
local function draw_compass(hud, pose)
  local h = hud.h
  local half = h * 0.178
  local cx = hud.touch and hud.w * 0.5 or hud.w - half
  local top, base = h * 0.0201, h * 0.0924
  local quarter = h * 0.0855
  -- A faint rule along the top, a shade under the letters, and a white
  -- base line with the pointer standing on it.
  obm.hud.rect(cx - half, top, 2 * half, base - top, BLACK, 0.3)
  obm.hud.line(cx - half, top, cx + half, top, WHITE, 0.16, math.max(1, h * 0.0014))
  obm.hud.line(cx - half, base, cx + half, base, WHITE, 1, math.max(1, h * 0.0028))
  local tri_w, tri_h = h * 0.0201, h * 0.0181
  obm.hud.polygon({ cx, base - tri_h, cx + tri_w, base, cx - tri_w, base }, WHITE, 1)
  local heading = compass_heading(pose)
  local size = h * 0.0417
  for i, letter in ipairs(COMPASS) do
    local offset = (i - 1) * PI * 0.5 - heading
    offset = (offset + PI) % (2 * PI) - PI
    local x = cx + offset / (PI * 0.5) * quarter
    local edge = math.abs(x - cx) / half
    if edge < 1 then
      local alpha = edge < 0.55 and 1 or math.max(0, 1 - (edge - 0.55) / 0.45)
      local tw = obm.hud.text_size(size, letter, "heavy")
      -- The capitals' middle on the measured line.
      obm.hud.text(x - tw * 0.5, h * 0.0469 - size * 0.5417, size, 0xe6e6e6, alpha, letter, "heavy", false)
    end
  end
end

local BAR_TRACK = 0x777775
local BAR_RED = 0xc22e1f
local BAR_YELLOW = 0xe8ca1b

-- The warning glyphs above the bars show while they apply and fade out
-- greyed for a few seconds after.
local glyph_fade = { trespassing = 0, recorded = 0 }

local function draw_bars(hud, player)
  local h = hud.h
  local x, w, bar = h * 0.0764, h * 0.2465, h * 0.0153
  local health_y, suspicion_y = h * 0.9188, h * 0.9507
  local back = h * 0.0556
  if hud.touch then
    -- Touch keeps the lower corners for the thumbs: the bars go under the compass.
    x = hud.w * 0.5 - w * 0.5
    back = x - (h * 0.0764 - h * 0.0556)
    health_y, suspicion_y = h * 0.108, h * 0.139
  end
  local edge = math.max(1, h * 0.002)
  local glyph_x = x - h * 0.0104
  local tension = math.max(0, math.min(1, player.tension / 100))
  if obm.hud.preview() then tension = math.max(tension, 0.6) end
  local is_hostile = hostile(player.suspicion_level)
  local fill = (is_hostile or tension >= 0.67) and BAR_RED or (tension >= 0.34 and BAR_YELLOW or TENSION_LOW)
  for _, row in ipairs({ { health_y, BAR_RED, player.health_frac }, { suspicion_y, fill, is_hostile and 1 or tension } }) do
    local y, rgb, frac = row[1], row[2], math.max(0, math.min(1, row[3]))
    -- A dark backing round the bar and under its glyph.
    obm.hud.rect(back, y - edge, x + w + edge - back, bar + 2 * edge, BLACK, 0.45)
    obm.hud.rect(x, y, w, bar, BAR_TRACK, 0.95)
    obm.hud.rect(x, y, w * frac, bar, rgb, 1)
  end
  -- The minimap notch's cross and exclamation mark, smaller.
  draw_plus(glyph_x, health_y + bar * 0.5, h * 0.1001, PURE, 1)
  draw_bang(glyph_x, suspicion_y + bar * 0.5 + h * 0.0008, h * 0.1109, PURE, 1)
  if enabled("reprisal_warnings") then
    local preview = obm.hud.preview()
    local dt = obm.time.real_dt()
    local wy = health_y - h * 0.042
    local g = h * 0.0235
    for _, key in ipairs({ "trespassing", "recorded" }) do
      local on = player[key] or preview
      glyph_fade[key] = on and 1 or math.max(0, glyph_fade[key] - dt / 3)
      if on or glyph_fade[key] > 0 then
        local alpha = on and 1 or math.min(1, glyph_fade[key] * 3)
        local rgb = not on and GLYPH_OFF or nil
        if key == "trespassing" then
          draw_no_entry(x - h * 0.02, wy, g * 0.865, alpha, rgb)
        else
          draw_camera_glyph(x + h * 0.069, wy, g * 1.1, alpha, rgb)
        end
      end
    end
  end
end

-- Interaction prompts -------------------------------------------------------

-- Sizes from Reprisal's Switch keyhole prompt, in screen heights: the
-- lettering, the button disc's radius, and the gap between them.
local PROMPT_TEXT = 0.0406
local PROMPT_DISC = 0.0193
local PROMPT_GAP = 0.0099
local PROMPT_WHITE = 0xf2f2f0
local TAP_RED = 0xc4373c

-- The input that performs a prompt: a key cap, a lettered button or a
-- PlayStation symbol on a white disc. Returns its width.
local function prompt_glyph(x, y, r, e, alpha)
  if e.key then
    local size = r * 1.6
    local tw, th = obm.hud.text_size(size, e.key, "heavy")
    local w = math.max(r * 2, tw + r * 0.9)
    obm.hud.rect(x - r, y - r, w, r * 2, PROMPT_WHITE, alpha)
    obm.hud.text(x - r + (w - tw) * 0.5, y - size * 0.5417, size, BLACK, alpha, e.key, "heavy", false)
    return w
  end
  obm.hud.circle(x, y, r, PROMPT_WHITE, alpha, true, nil, 28)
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

-- How far a prompt's text starts from its left edge.
local function prompt_lead(h, e, touch)
  local size, r = h * PROMPT_TEXT, h * PROMPT_DISC
  if touch then return obm.hud.text_size(size, "TAP", "heavy") + size * 0.28 end
  if e.key then
    return math.max(r * 2, obm.hud.text_size(r * 1.6, e.key, "heavy") + r * 0.9) + h * PROMPT_GAP
  end
  return r * 2 + h * PROMPT_GAP
end

local function prompt_width(h, e, touch)
  return prompt_lead(h, e, touch) + obm.hud.text_size(h * PROMPT_TEXT, e.text, "heavy")
end

-- One prompt from its left edge x, its middle on cy: the button, or TAP in
-- red on touch, then the text.
local function prompt_row_at(hud, x, cy, e, touch, alpha)
  local h = hud.h
  local size = h * PROMPT_TEXT
  local ty = cy - size * 0.5417
  if touch then
    obm.hud.text(x, ty, size, TAP_RED, alpha, "TAP", "heavy", true)
  else
    prompt_glyph(x + h * PROMPT_DISC, cy, h * PROMPT_DISC, e, alpha)
  end
  obm.hud.text(x + prompt_lead(h, e, touch), ty, size, PROMPT_WHITE, alpha, e.text, "heavy", true)
end

-- The same centred on cx, kept on screen.
local function prompt_row(hud, cx, cy, e, touch, alpha)
  local h = hud.h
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
      return sx + hud.h * 0.03, sy, true
    end
  end
  return hud.w * 0.577, hud.h * 0.899, false
end

-- Reprisal's choice list, measured against its cap height c: entries a
-- little under three heights apart, the chosen one between two white rules,
-- and the confirm and cancel buttons below, starting left of the list.
local function draw_chooser(hud, entries, touch)
  local h = hud.h
  local cancel
  if not touch then
    for i, e in ipairs(entries) do
      if e.action == "cancel" and e.button and e.button ~= entries[1].button then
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
  local top = h * 0.4 - (#entries - 1) * pitch * 0.5 - c * 0.5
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
    prompt_row_at(hud, next_x, cy, { text = "CANCEL", button = cancel.button, pad = cancel.pad }, false, 1)
  end
end

local function draw_prompts(hud)
  local entries = obm.hud.actions()
  if #entries == 0 then return end
  local h = hud.h
  local touch = hud.touch
  if entries[1].open then
    draw_chooser(hud, entries, touch)
    return
  end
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

local function update_banner(player, dt)
  if obm.hud.preview() then
    state.banner, state.banner_time = "suspicious", BANNER_TIME * 0.5
    return
  end
  local flags = {
    alerted = hostile(player.suspicion_level),
    suspicious = player.suspicion_level == "suspicious",
    recorded = player.recorded,
    trespassing = player.trespassing,
  }
  for _, key in ipairs(BANNER_ORDER) do
    if flags[key] and not state.flags[key] then
      local current = state.banner
      local rank = { alerted = 1, suspicious = 2, recorded = 3, trespassing = 4 }
      if not current or state.banner_time <= 0 or rank[key] <= rank[current] then
        state.banner, state.banner_time = key, BANNER_TIME
      end
    end
  end
  state.flags = flags
  state.banner_time = math.max(0, state.banner_time - dt)
  if state.banner_time <= 0 then state.banner = nil end
end

-- The edge highlight: strips stepping down in opacity from each edge.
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

-- Measured from Reprisal's iPhone screenshot, in screen heights.
local function draw_banner(hud)
  local key = state.banner
  if not key then return end
  local def = BANNERS[key]
  local t = BANNER_TIME - state.banner_time
  local alpha = math.min(1, t / 0.2, state.banner_time / 0.6)
  local h = hud.h
  local glow = math.min(1, t / 0.25) * math.min(1, state.banner_time / 1.2)
  draw_edge_glow(hud, def.glow, (key == "alerted" or key == "suspicious") and 0.42 * glow or 0.22 * glow)
  local cx = hud.w * 0.5
  local top, bottom = h * 0.1398, h * 0.2187
  if key == "trespassing" then
    draw_no_entry(cx, (top + bottom) * 0.5, (bottom - top) * 0.363, alpha)
  elseif key == "recorded" then
    draw_camera_glyph(cx, (top + bottom) * 0.5, (bottom - top) * 0.42, alpha)
  else
    draw_warning_triangle(cx, top, bottom, h * 0.0451, alpha)
  end
  local size = h * 0.0677
  local tw = obm.hud.text_size(size, def.text, "heavy")
  local ty = h * 0.2548 - size * 0.25
  obm.hud.text(cx - tw * 0.5 + size * 0.04, ty + size * 0.05, size, BLACK, 0.55 * alpha, def.text, "heavy", false)
  obm.hud.text(cx - tw * 0.5, ty, size, 0xe8e8e6, alpha, def.text, "heavy", false)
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

function Reprisal.frame(dt)
  local show_rating = obm.rating.display()
  apply_vanilla(show_rating)
  local player = obm.world.player()
  if not player or not player.alive or not obm.hud.game_hud_shown() then
    state.weapon_alpha = 1
    state.banner, state.banner_time = nil, 0
    return
  end
  update_weapon_fade(player, obm.time.real_dt())
  update_banner(player, obm.time.real_dt())
end

function Reprisal.hud_draw()
  if not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local hud = obm.hud.size()
  local h = hud.h
  if enabled("reprisal_warnings") then draw_banner(hud) end
  draw_prompts(hud)
  draw_weapon(hud, player)
  if enabled("reprisal_minimap") then
    draw_minimap(h, player)
    local show_rating, details = obm.rating.display()
    if show_rating then
      local left, top = map_corner()
      local diameter = MAP_RADIUS * h * 2
      local gap = h * 0.01
      if hud.touch then
        draw_rating_beside(h, left, top + diameter + h * 0.15, details)
      else
        draw_rating_beside(h, left + diameter + gap * 1.4, top + diameter - gap, details)
      end
    end
  else
    local pose = obm.camera.get_pose()
    if pose then draw_compass(hud, pose) end
    draw_bars(hud, player)
  end
end

return Reprisal
