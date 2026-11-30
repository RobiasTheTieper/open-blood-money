-- Reprisal's "Standard" aim: while the crosshair is shown and rests on a
-- living person, mouse and right-stick look input drops to 45 %. The game's
-- own auto-aim option is unchanged.

local SLOWDOWN = 0.45
local EASE_IN = 14
local EASE_OUT = 6

local scale = 1

local function approach(value, target, rate, dt)
  local step = rate * dt
  if value < target then return math.min(value + step, target) end
  return math.max(value - step, target)
end

obm.on("frame", function()
  local dt = math.min(obm.time.real_dt(), 0.1)
  local player = obm.world.player()
  local slow = obm.hud.game_hud_shown() and player and player.alive and obm.player.aim_target() ~= nil
  scale = approach(scale, slow and SLOWDOWN or 1, slow and EASE_IN or EASE_OUT, dt)
  obm.input.set_look_scale(scale)
end)
