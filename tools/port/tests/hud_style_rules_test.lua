-- Host test of the Reprisal HUD's rules (port/builtin_mods/hud_style/scripts/reprisal_rules.lua)
-- against docs/development/reprisal-differences/hud.md. Run with
-- lua5.4 tools/port/tests/hud_style_rules_test.lua from the repository root.

package.path = "port/builtin_mods/hud_style/scripts/?.lua;" .. package.path
local Rules = require("reprisal_rules")

local failures = 0

local function check(cond, what)
  if not cond then
    failures = failures + 1
    io.stderr:write("FAIL: " .. what .. "\n")
  end
end

local function near(a, b, what, eps)
  check(math.abs(a - b) <= (eps or 1e-4), string.format("%s: %g, expected %g", what, a, b))
end

-- The hotel limousine faces the camera when its map object's -Z points
-- away from us. A quarter turn should rotate its nose around the centre.
local car = Rules.vehicle_polygon({ 0, -1, 0, 1 }, 30, 40, 10, 0)
near(car[2], 50, "hotel car nose")
near(car[4], 30, "hotel car tail")
car = Rules.vehicle_polygon({ 0, -1, 0, 1 }, 30, 40, 10, math.pi / 2)
near(car[1], 20, "turned car nose")
near(car[2], 40, "turned car height")
near(car[3], 40, "turned car tail")

local function vehicle(ref, x, fx, current)
  return { type_id = 5, kind = "vehicle", ref = ref, x = x, z = 10, fx = fx, fz = fx == 0 and 1 or 0, current = current }
end
local layers, cache = Rules.map_icons({ vehicle(9, 0, 0, true), vehicle(7, 10, 1, true), vehicle(1, 0, 0, false) }, nil, 0)
check(layers[5][1].ref == 9 and layers[5][2].ref == 7, "same-type icon order")
check(not cache[1] and #layers[5] == 2, "exclude other floors")
layers, cache = Rules.map_icons({ vehicle(9, 100, 1, true) }, cache, 0.1)
near(cache[9].x, 20, "map movement")
near(cache[9].fx, math.sin(math.pi / 10), "map facing")
layers, cache = Rules.map_icons({ vehicle(9, 100, 1, true), vehicle(7, 100, 1, true) }, cache, 0)
near(cache[9].x, 20, "map paused")
near(cache[7].x, 100, "returning icon starts at current position")
layers, cache = Rules.map_icons({ vehicle(7, 100, -1, true) }, cache, 0.25)
near(math.abs(cache[7].fz), 1, "halfway through a U-turn")

-- Exercise the optional atlas without distributing its pixels with the tests.
do
  local draws, loads = {}, 0
  obm = { hud = {
    load_image = function()
      loads = loads + 1
      return { id = 5, w = 4032, h = 3024 }
    end,
    image_region = function(...)
      local d = { ... }
      check(d[1] == 5 and d[6] >= 0 and d[7] >= 0 and d[6] + d[8] <= 4032 and d[7] + d[9] <= 3024,
        "sprite inside atlas")
      draws[#draws + 1] = d
    end,
  } }
  local Map = require("reprisal_map")
  check(Map.available() and Map.available() and loads == 1, "load local artwork once")
  Map.marker({ id = 5, x = 70, y = 40, angle = math.pi / 2 }, 100, 1)
  near(draws[1][10], 270, "vehicle sprite follows +Z")
  near(draws[1][2] + draws[1][4] / 2, 70, "vehicle stays centred")
  Map.marker({ id = 8, x = 70, y = 40, angle = math.pi / 2 }, 100, 1)
  near(draws[2][10], 0, "exit stays upright")
  Map.marker({ id = 12, x = 0, y = 0, angle = 0 }, 100, 1)
  Map.marker({ id = 9, x = 0, y = 0, angle = 0 }, 100, 1)
  check(draws[3][6] == draws[4][6] and draws[3][7] == draws[4][7], "placeholder uses neutral artwork")
  near(draws[3][4], 0.75 * draws[1][4], "small icon scale")
  for _, health in ipairs({ false, true }) do
    for level = 0, 256 do
      draws = {}
      Map.bar({ x = 0, y = 0, w = 500 }, health, 1 - level / 256, 0xffffff)
      check(#draws == (level == 256 and 0 or level == 0 and 1 or 2), "arc draw count")
      if #draws == 2 then
        near(draws[1][3] + draws[1][5], draws[2][3], "arc strip meets rest of bar")
      end
    end
  end
  obm = nil
end

-- UI scale: W / 1920 up to 16:9, else H / 1080 ((int)(1920.0f / 1.7777778f) in
-- single precision).
near(Rules.ui_scale(1920, 1080), 1, "scale 1080p")
near(Rules.ui_scale(1280, 960), 1280 / 1920, "scale 4:3")
near(Rules.ui_scale(2560, 1080), 1, "scale 21:9")
near(Rules.ui_scale(2400, 1080), 1, "scale 20:9")

-- osd.xml at 1920 x 1080 with 1 unit per dp: the minimap is clamped up to 23%.
local L = Rules.layout(1920, 1080, 1, 1, false, false)
near(L.minimap.w, 0.23 * 1080, "minimap size at 200dp")
near(L.minimap.x, 40, "minimap left")
near(L.minimap.y + L.minimap.h, 1040, "minimap bottom")
L = Rules.layout(1920, 1080, 1, 2, false, false)
near(L.minimap.w, 0.33 * 1080, "minimap size clamped down")
L = Rules.layout(1920, 1080, 1, 1.5, true, false)
near(L.minimap.x + L.minimap.w, 1880, "touch minimap right")
near(L.minimap.y, 40, "touch minimap top")
-- The bars: 7.2% of the height, aspect 3.973, centred in a group 10px in.
L = Rules.layout(1920, 1080, 1, 1, false, false)
near(L.bars.h, 77.76, "bars height")
near(L.bars.x, 10 + (384 - 3.973 * 77.76) * 0.5, "bars left")
near(L.bars.y + L.bars.h, 1058.4, "bars bottom")
near(L.trespass_icon.x, 29.2, "trespass icon left")
near(L.camera_icon.x, 125.2, "camera icon left")
near(L.trespass_icon.y + L.trespass_icon.h, L.bars.y, "icons stand on the bars")
near(L.compass.x, 1536, "compass left")
near(L.compass.h, 80, "compass height")

-- Status icons on the minimap.
local icons = Rules.minimap_status_icons(0, 0, 100, true, true)
check(#icons == 2 and icons[1].kind == "trespass" and icons[2].kind == "camera", "both status icons")
near(icons[1].x, 44.5, "pair left")
near(icons[2].x, 55.5, "pair right")
near(icons[1].y, 89, "pair height")
icons = Rules.minimap_status_icons(0, 0, 100, false, false)
check(#icons == 1 and icons[1].kind == "trespass_off", "grey trespass icon")
near(icons[1].y, 88.7, "single height")

-- Arc fills.
near(Rules.suspicion_fill(0), 0, "suspicion empty")
near(Rules.suspicion_fill(49.9), 0.49, "suspicion floored")
near(Rules.suspicion_fill(100), 1, "suspicion full")
near(Rules.health_fill(0.4), 0.4, "health")

-- Colour blending.
check(Rules.lerp_colour(0, Rules.ALERTED, 1) == Rules.ALERTED, "lerp end")
check(Rules.lerp_colour(Rules.ALERTED, 0, 0) == Rules.ALERTED, "lerp start")
check(Rules.lerp_colour(0, 0x7f000000, 0.5) == 0x40000000, "lerp alpha")

-- Alerts: trespassing, then the camera, then the camera clears.
local T, C = Rules.FLAG_TRESPASSING, Rules.FLAG_CAMERA
local s = Rules.new_alerts()
check(Rules.update_alerts(s, true, 0, 0, 0.016) == nil, "quiet start")
check(Rules.update_alerts(s, true, 0, T, 0.016) == Rules.SOUND_NOTICE, "trespass sound")
check(s.text == "trespassing" and s.timer == Rules.TEXT_TIME, "trespass text")
Rules.update_alerts(s, true, 0, T, 0.1)
check(s.colour == Rules.NOTICE, "ring blended in")
check(Rules.update_alerts(s, true, 0, T | C, 0.016) == Rules.SOUND_NOTICE, "camera forces an alert")
check(s.text == "camera", "camera text while trespassing goes on")
Rules.update_alerts(s, true, 0, T, 0.016)
check(s.text == "trespassing", "trespassing as soon as the camera flag clears")
-- The camera alone, then trespassing begins with it.
s = Rules.new_alerts()
Rules.update_alerts(s, true, 0, C, 0.016)
check(s.text == "camera", "camera alone")
Rules.update_alerts(s, true, 0, C | T, 0.016)
check(s.text == "trespassing", "trespassing begins with the camera on")
-- The text lasts 5 s.
for _ = 1, 51 do Rules.update_alerts(s, true, 0, C | T, 0.1) end
check(s.text == nil, "text gone after 5 s")
-- Suspicion: ALERTED, then falling to SUSPICIOUS writes no text but flashes.
s = Rules.new_alerts()
check(Rules.update_alerts(s, true, 80, 0, 0.016) == Rules.SOUND_SUSPICION, "alerted sound")
check(s.text == "alerted", "alerted text")
Rules.update_alerts(s, true, 80, 0, 1)
check(Rules.update_alerts(s, true, 60, 0, 0.016) == Rules.SOUND_SUSPICION, "falling to suspicious")
check(s.text == "alerted" and s.flash_to == Rules.SUSPICIOUS and s.flash_time == 0, "no new text, a new flash")
-- Rising from SUSPICIOUS to ALERTED writes the text.
s = Rules.new_alerts()
Rules.update_alerts(s, true, 60, 0, 1)
check(s.text == "suspicious", "suspicious text")
Rules.update_alerts(s, true, 90, 0, 0.016)
check(s.text == "alerted", "rising to alerted")
-- Clearing: the text goes and the ring and flash blend out in 0.05 s.
Rules.update_alerts(s, true, 90, 0, 1)
check(Rules.update_alerts(s, true, 10, 0, 0.016) == Rules.SOUND_CLEAR, "clear sound")
check(s.text == nil, "cleared text")
Rules.update_alerts(s, true, 10, 0, 0.06)
check(s.colour == 0 and s.flash == 0, "ring and flash out")
-- The flash: in over 0.05 s, held to 1.85 s, out by 2.65 s.
s = Rules.new_alerts()
Rules.update_alerts(s, true, 0, T, 0)
Rules.update_alerts(s, true, 0, T, 0.025)
check(s.flash == Rules.lerp_colour(0, Rules.NOTICE, 0.5), "flash half in")
Rules.update_alerts(s, true, 0, T, 1.0)
check(s.flash == Rules.NOTICE, "flash held")
Rules.update_alerts(s, true, 0, T, 1.225)
near(s.flash >> 24, 0x7f * 0.5, "flash half out", 1)
Rules.update_alerts(s, true, 0, T, 1)
check(s.flash == 0, "flash over")
-- With the alerts off nothing shows and nothing sounds.
s = Rules.new_alerts()
check(Rules.update_alerts(s, false, 90, T, 0.016) == nil and s.text == nil, "alerts off")

-- The flashing ammunition warning.
near(Rules.ammo_flash_alpha(0), 155 / 255, "flash alpha")

if failures > 0 then
  io.stderr:write(failures .. " failure(s)\n")
  os.exit(1)
end
print("hud_style rules: all passed")
