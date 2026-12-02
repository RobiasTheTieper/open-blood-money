local function targets()
  if obm.hud.game_hud_shown() then return obm.player.interaction_targets() end
end

obm.on("frame", function()
  if not obm.config.get("outline") then return end
  for _, ref in ipairs(targets() or {}) do
    obm.fx.highlight(ref, 0xffda72, { outline_only = true })
  end
end)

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
