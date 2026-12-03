-- The objects in the action and pickup lists, the one the prompt is for first.
local function targets()
  if obm.hud.game_hud_shown() then return obm.player.interaction_targets() end
end

-- As Reprisal highlights the object its prompt is for: a faint white cover
-- inside a white outline.
local FILL = { 1, 1, 1, 0.247 }
local OUTLINE = { 1, 1, 1, 1 }

obm.on("frame", function()
  if not obm.config.get("outline") then return end
  local refs = targets()
  if refs and refs[1] then obm.fx.highlight_overlay(refs[1], FILL, OUTLINE) end
end)

-- A small ring on the same object (the port's own hint).
obm.on("hud_draw", function()
  if not obm.config.get("reticle") then return end
  local refs = targets()
  if not refs or not refs[1] then return end
  local x, y, z = obm.world.get_pos(refs[1], true)
  if not x then return end
  local sx, sy, visible = obm.hud.world_to_screen(x, y, z)
  if visible then
    local r = math.max(3, obm.hud.size().h * 0.005)
    obm.hud.circle(sx, sy, r + 1, 0x151515, 0.9, false, 1.5, 20)
    obm.hud.circle(sx, sy, r, 0xffffff, 0.95, false, 1.5, 20)
  end
end)
