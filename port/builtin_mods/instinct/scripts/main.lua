-- Instinct mode, as Feral's Hitman: Blood Money - Reprisal shows it: while
-- the binding is held time slows a little and the picture turns grey.
-- Targets turn red, their shading showing through, inside a red outline, and
-- guards and police get a white outline. Objects 47 can use nearby, the ones in the action and pickup
-- lists, keep a gold tint, and the windows and drainpipes he can climb are
-- marked with a gold diamond. As in Reprisal it shows only what 47 can see:
-- nothing through walls, and no labels.
--
-- The outlines are the port's highlight renderer (obm.fx.highlight), drawn
-- after the grey picture so they keep their colours; this mod chooses who, in
-- which colour, and how strongly.

-- Root units are centimetres (47 is about 190 tall).
local RANGE = 2500
local TIME_SCALE = 0.8
local FADE_IN = 5
local FADE_OUT = 3
-- A faint darkening of the picture's corners.
local VIGNETTE = 0.12

local TARGET = 0xd42a26
local GUARD = 0xf4f4f0
local GOLD = 0xe8c86a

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
  -- Filled highlights tint what they cover, so they fade in with `fill`
  -- rather than with a darker colour.
  obm.fx.set_highlight_style({
    saturation = 1 - level,
    vignette = VIGNETTE * level,
    occluder = player.ref,
    pulse = 0,
    fill = level,
  })
  for _, ref in ipairs(obm.player.interaction_targets()) do
    obm.fx.highlight(ref, GOLD, { fill = true })
  end
  for _, actor in ipairs(obm.world.actors()) do
    if actor.alive then
      local target = actor.role == "target" or actor.role == "optional_target"
      local guard = actor.role == "guard" or actor.role == "police"
      local d = distance(actor, player)
      if target then
        obm.fx.highlight(actor.ref, TARGET, { fill = true })
      elseif guard and d <= RANGE then
        -- Fade out towards the edge of its reach.
        local strength = level * math.max(0, math.min(1, (RANGE - d) / (RANGE * 0.2)))
        obm.fx.highlight(actor.ref, scale_color(GUARD, strength))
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

-- Whether the camera sees the point, nothing solid in between.
local function in_sight(pose, x, y, z)
  local hit = obm.world.raycast(pose.x, pose.y, pose.z, x, y, z)
  if not hit then return true end
  local dx, dy, dz = hit.x - x, hit.y - y, hit.z - z
  return dx * dx + dy * dy + dz * dz < 60 * 60
end

-- The climbable windows and drainpipes in reach and in sight: a gold diamond
-- on each.
obm.on("hud_draw", function()
  if level <= 0 or not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local hud = obm.hud.size()
  local d = math.max(5, hud.h * 0.009)
  local pose = obm.camera.get_pose()
  for _, guide in ipairs(obm.world.traversal_guides()) do
    if distance(guide, player) <= RANGE then
      local px, py, visible = obm.hud.world_to_screen(guide.x, guide.y, guide.z)
      if visible and (not pose or in_sight(pose, guide.x, guide.y, guide.z)) then
        local e = d + 2
        obm.hud.polygon({ px, py - e, px + e, py, px, py + e, px - e, py }, 0x0d0d0d, 0.8 * level)
        obm.hud.polygon({ px, py - d, px + d, py, px, py + d, px - d, py }, GOLD, level)
      end
    end
  end
end)
