-- HUD style dispatcher: switches cleanly between Original Blood Money (mod
-- inactive), Reprisal (scripts/reprisal.lua) and World of Assassination
-- (scripts/woa.lua), restoring stock HUD visibility on switch or shutdown.

local Reprisal = require("reprisal")
local Woa = require("woa")

local active_style = nil

local function restore_vanilla()
  obm.hud.set_vanilla_visible("health", true)
  obm.hud.set_vanilla_visible("compass", true)
  obm.hud.set_vanilla_visible("weapon", true)
  obm.hud.set_vanilla_visible("actions", true)
  obm.hud.set_vanilla_visible("rating", true)
  obm.hud.set_vanilla_visible("info", true)
end

local function current_style()
  return obm.config.get("style", "Original")
end

obm.on("frame", function(dt)
  local style = current_style()
  if style ~= active_style then
    restore_vanilla()
    active_style = style
  end
  if style == "Reprisal" then
    Reprisal.frame(dt)
  elseif style == "World of Assassination" then
    Woa.frame(dt)
  end
end)

obm.on("hud_draw", function()
  local style = current_style()
  if style == "Reprisal" then
    Reprisal.hud_draw()
  elseif style == "World of Assassination" then
    Woa.hud_draw()
  end
end)

obm.on("shutdown", function()
  restore_vanilla()
end)

require("reprisal_prompts") -- the Reprisal weapons mod's skip prompt and popups, over the HUD
