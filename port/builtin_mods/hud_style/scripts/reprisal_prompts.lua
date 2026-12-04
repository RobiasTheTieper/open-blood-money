-- The Reprisal weapons mod's prompts, which Reprisal draws as menus and HUD
-- elements: the last stand's skip prompt, and the first-time popups of the
-- last stand (LastStandTutorialPopup) and of the out-of-ammo hot-swap
-- (OutOfAmmoHotSwapPopup). The game decides when they show
-- (port/hitman3/hitman3/_sdl/reprisaloptionssdl.cpp); this keeps which popups
-- were shown, as Reprisal keeps it in the profile, and draws them. Their look
-- lives in Reprisal's encrypted menus and pictures, so the boxes are plain.

local Prompts = {}

local WHITE = 0xffffff
local GREY = 0xb4b4b4
local BLACK = 0x060607

local STORAGE_KEY = "reprisal_popups"

-- Reprisal's English texts (Localizable_Game.strings).
local LAST_STAND_HEADER = "LAST STAND" -- InGame.LastStandTutorialHeader
local LAST_STAND_TEXT = "When your health drops to zero you enter Last Stand and must fight to survive.\n\n" ..
  "Land %d headshots before bleeding out to gain a second wind. Success will grant five seconds of invincibility."
local LAST_STAND_TEXT_ONE = "When your health drops to zero you enter Last Stand and must fight to survive.\n" ..
  "Land a headshot before bleeding out to gain a second wind. Success will grant five seconds of invincibility."
local HOT_SWAP_HEADER = "OUT OF AMMO HOT-SWAP" -- InGame.OutOfAmmoHotSwap
local HOT_SWAP_TEXT = "Once you have used all the ammunition for the equipped weapon, the Inventory will open " ..
  "automatically, allowing you to quickly change to another weapon.\n" ..
  "This setting can be turned off at any point via the Gameplay Options menu." -- InGame.OutOfAmmoPopupText
local SKIP_TEXT = "%s: SKIP LAST STAND" -- InGame.LastStandSkip, {ZW_START}
local CLOSE_TEXT = "%s CLOSE" -- InGame.Close, {ZW_CANCEL}

-- A popup stays up at least this long (real seconds), so that a held button
-- does not close it at once.
local MIN_SHOW = 0.5

local seen = nil
local popup = nil

local function load_seen()
  local stored = obm.storage.read(STORAGE_KEY)
  seen = {
    last_stand = type(stored) == "table" and stored.last_stand == true,
    hot_swap = type(stored) == "table" and stored.hot_swap == true,
  }
  obm.player.set_popups_seen(seen.last_stand, seen.hot_swap)
end

local function open_popup(kind, headshots)
  if kind == "last_stand" then
    local text = headshots == 1 and LAST_STAND_TEXT_ONE or string.format(LAST_STAND_TEXT, headshots or 1)
    popup = { header = LAST_STAND_HEADER, text = text, shown = 0 }
  else
    popup = { header = HOT_SWAP_HEADER, text = HOT_SWAP_TEXT, shown = 0 }
  end
  seen[kind] = true
  obm.storage.write(STORAGE_KEY, seen)
  obm.time.pause(true)
end

local function close_popup()
  popup = nil
  obm.time.pause(false)
  obm.player.close_popup()
end

-- The pad's B or A, Esc, Enter or Space, a click or a tap anywhere.
local function close_down()
  return obm.input.pad_down("b") or obm.input.pad_down("a") or obm.input.is_down("Escape") or
    obm.input.is_down("Return") or obm.input.is_down("Space") or obm.input.pointer_down()
end

obm.on("frame", function()
  if not seen then load_seen() end
  if popup then
    -- Closed when a press made while it shows is let go, so that neither a
    -- button held from play (firing) closes it nor the press reaches 47.
    popup.shown = popup.shown + obm.time.real_dt()
    local down = close_down()
    if not popup.was_up then
      popup.was_up = not down
    elseif down then
      popup.armed = popup.armed or popup.shown >= MIN_SHOW
    elseif popup.armed then
      close_popup()
    end
    return
  end
  local kind, headshots = obm.player.take_popup()
  if kind then open_popup(kind, headshots) end
end)

-- Lines of text no wider than max_w, breaking at the text's own line breaks.
local function wrap(text, size, font, max_w)
  local lines = {}
  for paragraph in (text .. "\n"):gmatch("(.-)\n") do
    local line = ""
    for word in paragraph:gmatch("%S+") do
      local try = line == "" and word or line .. " " .. word
      if line ~= "" and obm.hud.text_size(size, try, font) > max_w then
        lines[#lines + 1] = line
        line = word
      else
        line = try
      end
    end
    lines[#lines + 1] = line
  end
  return lines
end

local function draw_popup(hud)
  local h = hud.h
  local w = math.min(hud.w * 0.8, h * 1.0)
  local pad = h * 0.03
  local header_size, body_size = h * 0.045, h * 0.03
  local lines = wrap(popup.text, body_size, "body", w - pad * 2)
  local line_h = body_size * 1.3
  local box_h = pad * 3 + header_size + #lines * line_h + body_size * 1.6
  local x, y = (hud.w - w) * 0.5, (h - box_h) * 0.5
  obm.hud.rect(0, 0, hud.w, h, BLACK, 0.5)
  obm.hud.rect(x, y, w, box_h, BLACK, 0.92)
  obm.hud.rect_outline(x, y, w, box_h, GREY, 0.6, 1)
  obm.hud.text(x + pad, y + pad, header_size, WHITE, 1, popup.header, "heavy", false)
  local ty = y + pad * 2 + header_size
  for _, line in ipairs(lines) do
    obm.hud.text(x + pad, ty, body_size, WHITE, 1, line, "body", false)
    ty = ty + line_h
  end
  -- {ZW_CANCEL}: B on the pad, Esc on the keyboard; on touch a tap closes it.
  local close = hud.touch and "CLOSE" or string.format(CLOSE_TEXT, obm.input.pad_connected() and "B" or "ESC")
  local cw = obm.hud.text_size(body_size, close, true)
  obm.hud.text(x + w - pad - cw, y + box_h - pad - body_size, body_size, GREY, 1, close, true, false)
end

-- ZFeralSkipLastStandUIGamepad: the text over its background, centred at half
-- the width and 0.8 of the height, from 716 ms after the start. Reprisal draws
-- it only for a pad; on touch the touch controls' SKIP button stands in.
local function draw_skip(hud, last_stand)
  local h = hud.h
  local size = h * 0.03
  local text = string.format(SKIP_TEXT, last_stand.skip_key)
  local tw = obm.hud.text_size(size, text, true)
  local pad = h * 8 / 720
  local x, y = hud.w * 0.5 - tw * 0.5 - pad, h * 0.8
  obm.hud.rect(x, y, tw + pad * 2, size + pad * 2, BLACK, 0.6)
  obm.hud.text(x + pad, y + pad, size, WHITE, 1, text, true, false)
end

obm.on("hud_draw", function()
  local hud = obm.hud.size()
  if popup then
    draw_popup(hud)
    return
  end
  if obm.scene.menu_open() then return end
  local last_stand = obm.player.last_stand()
  if last_stand and last_stand.skip_shown and not hud.touch then draw_skip(hud, last_stand) end
end)

-- A new scene ends the pause, so the popup goes with it.
obm.on("scene_unload", function()
  if popup then close_popup() end
end)

obm.on("shutdown", function()
  if popup then close_popup() end
  -- Without this mod nothing draws the popups, so the game asks for none.
  obm.player.set_popups_seen(true, true)
end)

return Prompts
