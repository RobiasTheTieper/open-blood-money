-- Instinct mode, as Feral's Hitman: Blood Money - Reprisal shows it. While
-- the binding is held (a tap of the touch button toggles it) time runs at
-- 70 % at once, the picture fades to grey over half a second and the music
-- quietens. Everything within 1000 units of 47 is highlighted at once, each
-- kind in its own colours: targets and VIPs in dark red, guards and police in
-- dark grey, and the objects he can use (doors, switches, elevator panels,
-- the places to put a bomb or an item, items to pick up) in pale khaki, each
-- covered with its colour inside a lighter outline. The windows and
-- drainpipes he can climb are covered as objects too. As in
-- Reprisal it shows only what 47 can see: nothing through walls, and no
-- labels.
--
-- The highlights are the port's highlight renderer (obm.fx.highlight_overlay),
-- drawn after the grey picture so they keep their colours; this mod chooses
-- what, and in which colours.

-- Root units are centimetres (47 is about 190 tall).
local RANGE = 1000
local TIME_SCALE = 0.7
-- The picture greys and comes back linearly over this long.
local FADE_SECONDS = 0.5
-- A faint darkening of the picture's corners.
local VIGNETTE = 0.12
-- The music while Instinct is on, and the music the level's emitters play
-- (a club's or a radio's), eased over a twentieth of a second.
local MUSIC = 0.5
-- The highs of the game's sounds (InstinctModeLowpassPercent).
local HIGHS = 0.67
local MUSIC_EMITTERS = 0.4
local DUCK_SECONDS = 0.05

-- Reprisal's colours, red, green, blue and alpha from 0 to 1.
local TARGET = { fill = { 0.176, 0.071, 0.063, 0.851 }, outline = { 0.549, 0.118, 0.110, 1.0 } }
local GUARD = { fill = { 0.133, 0.133, 0.133, 0.851 }, outline = { 0.812, 0.812, 0.812, 1.0 } }
local OBJECT = { fill = { 0.522, 0.502, 0.384, 0.851 }, outline = { 0.776, 0.765, 0.678, 1.0 } }
-- OBJECT as 0xRRGGBB and alpha, for the windows drawn on the HUD.
local OBJECT_FILL_RGB, OBJECT_FILL_ALPHA = 0x858062, 0.851
local OBJECT_OUTLINE_RGB = 0xc6c3ad

-- Whether Instinct is on, how grey the picture is (0 to 1) and how far the
-- music is lowered (0 to 1).
local active = false
local level = 0
local duck = 0
local ducked = false
local highs_low = false

local function approach(value, target, rate, dt)
  local step = rate * dt
  if value < target then return math.min(value + step, target) end
  return math.max(value - step, target)
end

local function distance(a, b)
  local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
  return math.sqrt(dx * dx + dy * dy + dz * dz)
end

local function overlay(ref, colours)
  obm.fx.highlight_overlay(ref, colours.fill, colours.outline)
end

-- Targets first, then guards, then objects: the first highlight of an
-- object is the one drawn, and the renderer takes only so many.
local function highlight(player)
  local guards = {}
  for _, actor in ipairs(obm.world.actors()) do
    if actor.alive and distance(actor, player) <= RANGE then
      local role = actor.role
      if role == "target" or role == "optional_target" or role == "vip" then
        overlay(actor.ref, TARGET)
      elseif (role == "guard" or role == "police") and actor.species == "human" then
        guards[#guards + 1] = actor.ref
      end
    end
  end
  for _, ref in ipairs(guards) do overlay(ref, GUARD) end
  local objects = obm.world.interactables(RANGE)
  table.sort(objects, function(a, b) return a.dist < b.dist end)
  for _, object in ipairs(objects) do overlay(object.ref, OBJECT) end
  -- Climbable windows and drainpipes, as Reprisal's Climbable category: their
  -- models in the objects' colours.
  for _, guide in ipairs(obm.world.traversal_guides()) do
    if distance(guide, player) <= RANGE then
      for _, ref in ipairs(guide.models) do overlay(ref, OBJECT) end
    end
  end
end

obm.on("frame", function()
  local dt = math.min(obm.time.real_dt(), 0.1)
  local player = obm.world.player()
  local playing = obm.hud.game_hud_shown() and player and player.alive
  active = playing and obm.input.binding_down("instinct") or false
  level = approach(level, active and 1 or 0, 1 / FADE_SECONDS, dt)
  if not player then level = 0 end
  -- The slowdown is a ceiling against other mods' scales, and leaves the
  -- sound's pitch alone.
  obm.time.set_scale_cap(active and TIME_SCALE or 1)
  duck = approach(duck, active and 1 or 0, 1 / DUCK_SECONDS, dt)
  -- Every frame while lowered, so music that starts meanwhile is lowered too.
  -- The highs drop to 67% (InstinctModeLowpassPercent), eased by the mixer.
  if active ~= highs_low then
    obm.audio.set_high_gain(active and HIGHS or 1)
    highs_low = active
  end
  if duck > 0 or ducked then
    obm.audio.duck_music(1 - (1 - MUSIC) * duck, 1 - (1 - MUSIC_EMITTERS) * duck)
    ducked = duck > 0
  end
  if level > 0 then
    obm.fx.set_highlight_style({
      saturation = 1 - level,
      vignette = VIGNETTE * level,
      occluder = player.ref,
      pulse = 0,
    })
  end
  if active then highlight(player) end
end)

-- Whether the camera sees the point, nothing solid in between.
local function in_sight(pose, x, y, z)
  local hit = obm.world.raycast(pose.x, pose.y, pose.z, x, y, z)
  if not hit then return true end
  local dx, dy, dz = hit.x - x, hit.y - y, hit.z - z
  return dx * dx + dy * dy + dz * dz < 60 * 60
end

-- A climbable window, or a drainpipe with no model of its own (the guide is
-- all there is): its face covered in the objects' colours inside their
-- outline, as a model's highlight looks, when in reach and in sight.
obm.on("hud_draw", function()
  if not active or not obm.hud.game_hud_shown() then return end
  local player = obm.world.player()
  if not player or not player.alive then return end
  local hud = obm.hud.size()
  -- The renderer's outline: 2 pixels of a 1080-line picture.
  local outline = math.max(1, hud.h * 2 / 1080)
  local pose = obm.camera.get_pose()
  for _, guide in ipairs(obm.world.traversal_guides()) do
    if #guide.models == 0 and #guide.corners == 4 and distance(guide, player) <= RANGE
        and (not pose or in_sight(pose, guide.x, guide.y, guide.z)) then
      local points = {}
      for _, corner in ipairs(guide.corners) do
        local px, py, visible = obm.hud.world_to_screen(corner.x, corner.y, corner.z)
        if not visible then points = nil break end
        points[#points + 1] = px
        points[#points + 1] = py
      end
      if points then
        obm.hud.polygon(points, OBJECT_FILL_RGB, OBJECT_FILL_ALPHA)
        obm.hud.polygon(points, OBJECT_OUTLINE_RGB, 1, false, outline)
      end
    end
  end
end)
