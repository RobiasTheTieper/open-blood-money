-- On the HUD: the dossier, the target markers and the exit guide.

local Names = require("names")

local Ui = {}

local BLACK = 0x060607
local WHITE = 0xf2eee6
local MUTED = 0x9e9890
local RED = 0xc81822
local TARGET = 0xf04040
local YELLOW = 0xeeca4c
local GREEN = 0x40c878
local FLOOR_HEIGHT = 250

local function condition_text(t, contract)
  local parts = {}
  if t.method ~= "any" then parts[#parts + 1] = t.method_label end
  if t.disguise.kind ~= "any" then parts[#parts + 1] = t.disguise.label end
  if #parts == 0 then return nil end
  return table.concat(parts, ", ") .. (contract.settings.conditions == "required" and "  (required)" or "  (bonus)")
end

local function format_time(seconds)
  seconds = math.max(0, math.floor(seconds))
  return string.format("%d:%02d", seconds // 60, seconds % 60)
end

local function distance_metres(a, b)
  local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
  return math.floor(math.sqrt(dx * dx + dy * dy + dz * dz) / 100 + 0.5)
end

-- The dossier at the top right, under the compass and clear of the game's
-- action hints at the top left: the targets with their live area and
-- distance, the kill conditions and the complications.
function Ui.dossier(state, player, markers)
  local c = state.contract
  local size = obm.hud.size()
  local h = size.h
  local pad, title, row, small = h * 0.012, h * 0.021, h * 0.0185, h * 0.0145
  local lines = {}
  local function add(text, rgb, sz, alpha)
    lines[#lines + 1] = { text = text, rgb = rgb, size = sz or row, alpha = alpha or 1 }
  end

  -- For the first half minute: whose clothes 47 starts in, and where.
  if c.start and c.start.outfit and state.elapsed < 30 then
    add("START: " .. string.upper(c.start.outfit_label) .. " - " .. c.start.area, YELLOW, small)
  end
  for _, t in ipairs(c.targets) do
    local status = t.dead and (t.ok == false and "  [MISSED]" or "  [DONE]") or ""
    add(t.codename:upper() .. status, t.dead and (t.ok == false and TARGET or GREEN) or WHITE)
    if not t.dead then
      local a = obm.world.actor(t.ref)
      local area = (a and a.room ~= "") and Names.area(a.room) or t.area
      local metres = (a and player and markers ~= "none") and ("  " .. distance_metres(a, player) .. "M") or ""
      add(t.outfit_label .. " - " .. area .. metres, MUTED, small)
      local cond = condition_text(t, c)
      if cond then add(cond, c.settings.conditions == "required" and TARGET or YELLOW, small) end
    end
  end
  for _, comp in ipairs(c.complications) do
    local rgb = comp.state == "broken" and TARGET or YELLOW
    local text = comp.label
    if comp.seconds then
      local left = math.max(0, comp.seconds - state.elapsed)
      text = string.format("%s  %s", comp.label, format_time(left))
      if left < 60 then rgb = TARGET end
    end
    add((comp.state == "broken" and "X " or "") .. text, rgb, small)
  end
  if state.all_dead then add("ALL TARGETS DOWN - REACH THE EXIT", GREEN, small) end
  local bind = obm.input.binding_info("dossier")
  add(string.format("[%s] HIDE", bind and bind.keys[1] and string.upper(bind.keys[1]) or "TAB"), MUTED, small * 0.9, 0.72)

  local header = "RANDOMISER  " .. c.code
  local width = (obm.hud.text_size(title, header))
  for _, l in ipairs(lines) do width = math.max(width, (obm.hud.text_size(l.size, l.text))) end
  width = math.max(width, h * 0.28) + pad * 2
  local height = pad * 2 + title * 1.35
  for _, l in ipairs(lines) do height = height + l.size * 1.28 end

  -- Placed under the compass with the other mods' boxes there.
  local x, y = obm.hud.place(width, height, "top_right")
  obm.hud.band(x, y, width, height, 0.88)
  obm.hud.text(x + pad, y + pad, title, RED, 1, header)
  local cy = y + pad + title * 1.35
  for _, l in ipairs(lines) do
    obm.hud.text(x + pad, cy, l.size, l.rgb, l.alpha, l.text)
    cy = cy + l.size * 1.28
  end
end

-- A Reprisal-style marker chip, with an arrow when the point is on another floor.
local function draw_chip(sx, sy, h, accent_rgb, label, dist_text, icon_kind, dy, alpha)
  local sz = h * 0.0175
  local pad, icon_r, gap = sz * 0.38, sz * 0.45, sz * 0.35
  local lw, lh = obm.hud.text_size(sz, label)
  local dw = obm.hud.text_size(sz, dist_text)
  local arrow_w = math.abs(dy) > FLOOR_HEIGHT and (sz * 0.7) or 0
  local width = pad + icon_r * 2 + pad + lw + gap + dw + arrow_w + pad
  local height = lh + pad * 1.1
  local rule = math.max(2, sz * 0.1)
  local x = sx - width * 0.5
  local y = sy - height - rule - h * 0.008

  obm.hud.rect(x, y, width, height, BLACK, 0.78 * alpha)
  obm.hud.rect(x, y + height, width, rule, accent_rgb, 0.95 * alpha)
  local ix, iy = x + pad + icon_r, y + height * 0.5
  if icon_kind == "target" then
    obm.hud.icon_target(ix, iy, icon_r * 0.85, alpha)
  else
    obm.hud.icon("exit", ix, iy, icon_r * 0.9, { alpha = alpha })
  end
  local tx = x + pad + icon_r * 2 + pad
  local ty = y + (height - lh) * 0.5
  obm.hud.text(tx, ty, sz, WHITE, alpha, label, true, false)
  obm.hud.text(tx + lw + gap, ty, sz, YELLOW, alpha, dist_text, true, false)
  if arrow_w > 0 then
    local ax, ay, a = tx + lw + gap + dw + arrow_w * 0.55, y + height * 0.5, sz * 0.24
    if dy > 0 then
      obm.hud.polygon({ ax, ay - a, ax + a, ay + a, ax - a, ay + a }, WHITE, 0.9 * alpha, true)
    else
      obm.hud.polygon({ ax, ay + a, ax + a, ay - a, ax - a, ay - a }, WHITE, 0.9 * alpha, true)
    end
  end
end

-- Markers over the living targets within 45 m.
function Ui.markers(state, player)
  local h = obm.hud.size().h
  for _, t in ipairs(state.contract.targets) do
    local a = not t.dead and obm.world.actor(t.ref)
    if a and a.alive then
      local dx, dy, dz = a.x - player.x, a.y - player.y, a.z - player.z
      local metres = math.sqrt(dx * dx + dy * dy + dz * dz) / 100
      local sx, sy, visible = obm.hud.world_to_screen(a.x, a.y + 205, a.z)
      if metres <= 45 and visible then
        draw_chip(sx, sy, h, TARGET, t.codename:upper(), string.format("%dM", math.floor(metres + 0.5)), "target", dy, 0.95)
      end
    end
  end
end

-- The exit to reach once the targets are down, with an edge guide when it is
-- off-screen.
function Ui.exit_marker(state, player)
  local size = obm.hud.size()
  local h = size.h
  local pose = obm.camera.get_pose()
  for _, e in ipairs(state.contract.exits) do
    local dx, dy, dz = e.x - player.x, e.y - player.y, e.z - player.z
    local metres = string.format("%dM", math.floor(math.sqrt(dx * dx + dz * dz) / 100 + 0.5))
    local sx, sy, visible = obm.hud.world_to_screen(e.x, e.y + 120, e.z)
    if visible then
      draw_chip(sx, sy, h, GREEN, "EXIT", metres, "exit", dy, 0.95)
    elseif pose then
      local rx, fz = dx * pose.rx + dz * pose.rz, dx * pose.fx + dz * pose.fz
      local len = math.sqrt(rx * rx + fz * fz)
      if len > 1 then
        local ex = size.w * 0.5 + rx / len * size.w * 0.42
        local ey = size.h * 0.5 - fz / len * size.h * 0.40
        ex = math.max(h * 0.10, math.min(size.w - h * 0.10, ex))
        ey = math.max(h * 0.12, math.min(size.h - h * 0.10, ey))
        draw_chip(ex, ey, h, GREEN, "EXIT", metres, "exit", dy, 0.8)
      end
    end
  end
end

return Ui
