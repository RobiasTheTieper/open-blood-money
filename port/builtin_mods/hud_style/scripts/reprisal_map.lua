-- Optional local artwork from tools/port/reprisal_minimap.py. One atlas
-- keeps adjacent icons in the same draw batch and uses one HUD image slot.
local Map = {}
local image

function Map.available()
  if image == nil then
    local atlas = obm.hud.image_region and obm.hud.load_image("hud/reprisal_minimap_v1.png")
    image = atlas and atlas.w == 4032 and atlas.h == 3024 and atlas.id or false
  end
  return image ~= false
end

local function sprite(cell, x, y, side, degrees, alpha, tint)
  local size = cell < 30 and 420 or 500
  obm.hud.image_region(image, x - side / 2, y - side / 2, side, side,
    cell % 6 * 504 + 2, cell // 6 * 504 + 2, size, size, degrees, alpha, tint)
end

function Map.layer(cell, m, alpha, tint)
  sprite(cell, m.x + m.w / 2, m.y + m.w / 2, m.w, 0, alpha, tint)
end

local status = { camera = 0, trespass = 6, trespass_off = 7 }
function Map.status(m, icon)
  sprite(status[icon.kind], icon.x, icon.y, m.w * icon.scale)
end

-- The mask's alpha increases from the head of the arc to its foot. Each
-- cutoff has a 36-row transition strip and an unchanged section below it.
function Map.bar(m, health, fraction, tint)
  local level = math.floor((1 - fraction) * 256)
  if level >= 256 then return end
  local cell = health and 35 or 34
  if level <= 0 then return Map.layer(cell, m, 1, tint) end
  local left = health and 348 or 20
  local top = 222 + math.floor(220 * math.sin((level - 124) / 128) + 0.5)
  local slot = (health and 256 or 0) + level
  local s = m.w / 500
  obm.hud.image_region(image, m.x + left * s, m.y + top * s, 132 * s, 36 * s,
    3024 + slot % 7 * 144 + 6, slot // 7 * 40 + 2, 132, 36, 0, 1, tint)
  local y = top + 36
  obm.hud.image_region(image, m.x + left * s, m.y + y * s, 132 * s, (500 - y) * s,
    cell % 6 * 504 + 2 + left, 2522 + y, 132, 500 - y, 0, 1, tint)
end

-- The exit tile occupies 336/420 of the texture and 0.379 disc radii.
-- CMapIconDraw applies the large and small flags even to placeholders.
local function size(id, r)
  local side = r * 0.474
  if id == 6 or id == 7 or id == 22 then return side * 1.5 end
  if id == 9 or id >= 11 then return side * 0.75 end
  return side
end

function Map.player(x, y, r, facing)
  -- The ring centre is 63 pixels above the centre of its 420px texture.
  local side = size(10, r)
  local offset = side * 63 / 420
  sprite(10, x + offset * math.sin(facing), y - offset * math.cos(facing), side, math.deg(facing) + 180)
end

function Map.reach(id, r)
  return size(id, r) * 0.707107
end

-- Both FeralMapIcon_Placeholder and FeralMapIcon_Neutral bind texture 820.
local placeholder = { [0] = true, [6] = true, [7] = true, [9] = true, [15] = true, [19] = true, [22] = true }

function Map.marker(m, r, alpha)
  local id = m.id
  local degrees = 0
  if (0x2e4f43df >> id) & 1 == 0 then
    -- People point down in the texture. The car's nose points up, but the
    -- map object uses the opposite forward axis, so both need a half turn.
    degrees = math.deg(m.angle) + 180
  end
  sprite(placeholder[id] and 12 or id, m.x, m.y, size(id, r), degrees, alpha)
end

return Map
