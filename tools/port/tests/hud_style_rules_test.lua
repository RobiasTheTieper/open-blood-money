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
