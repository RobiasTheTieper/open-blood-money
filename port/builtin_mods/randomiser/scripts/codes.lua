-- Presets, the settings a contract is made from, and shareable seed codes.
--
-- A code names everything a contract depends on, so pasting it gives the
-- same contract: BM-M05-7F3A9C-P is preset Professional on A New Life, and a
-- custom contract spells its settings out (BM-M05-7F3A9C-U3C2210121).

local Codes = {}

Codes.PRESETS = {
  { id = "remix", letter = "R", title = "Remix",
    blurb = "The story targets plus extra ones, and shuffled weapons.",
    settings = { targets = 2, mode = "extra", conditions = "off", complications = 0, start = false, exit = false,
                 loadout = false, items = "shuffle", weapons = false } },
  { id = "contract", letter = "C", title = "Contract",
    blurb = "New targets with bonus kill conditions, one complication and a set exit.",
    settings = { targets = 3, mode = "contract", conditions = "bonus", complications = 1, start = false, exit = true,
                 loadout = false, items = "extras", weapons = false } },
  { id = "mystery", letter = "M", title = "Mystery",
    blurb = "One target hidden among suspects; observe suspects to match the clues.",
    settings = { targets = 1, mode = "mystery", conditions = "bonus", complications = 1, start = true, exit = true,
                 loadout = false, items = "extras", weapons = false } },
  { id = "professional", letter = "P", title = "Professional",
    blurb = "Required kill conditions, two complications, a random start, exit and loadout.",
    settings = { targets = 3, mode = "contract", conditions = "required", complications = 2, start = true,
                 exit = true, loadout = true, items = "extras", weapons = false } },
  { id = "chaos", letter = "X", title = "Chaos",
    blurb = "Four targets, three complications, random loadout, shuffled items and guards' guns.",
    settings = { targets = 4, mode = "contract", conditions = "required", complications = 3, start = true,
                 exit = true, loadout = true, items = "extras", weapons = true } },
}

Codes.CUSTOM = { id = "custom", letter = "U", title = "Custom", blurb = "Your own settings." }

Codes.MODE_CHOICES = { "New targets", "Story targets + extra", "Mystery" }
Codes.CONDITION_CHOICES = { "Off", "Bonus", "Required" }
Codes.ITEM_CHOICES = { "Off", "Shuffle", "Shuffle + extras" }
Codes.MARKER_CHOICES = { "Map and markers", "Map only", "None" }

local MODES = { contract = "C", extra = "E", mystery = "M" }
local CONDITIONS = { off = "0", bonus = "1", required = "2" }
local ITEMS = { off = "0", shuffle = "1", extras = "2" }

local MODE_TO_LABEL = { contract = "New targets", extra = "Story targets + extra", mystery = "Mystery" }
local CONDITION_TO_LABEL = { off = "Off", bonus = "Bonus", required = "Required" }
local ITEM_TO_LABEL = { off = "Off", shuffle = "Shuffle", extras = "Shuffle + extras" }

local function invert(map)
  local out = {}
  for k, v in pairs(map) do out[v] = k end
  return out
end

function Codes.preset(id)
  for _, preset in ipairs(Codes.PRESETS) do
    if preset.id == id then return preset end
  end
  return id == "custom" and Codes.CUSTOM or nil
end

function Codes.preset_by_title(title)
  for _, preset in ipairs(Codes.PRESETS) do
    if preset.title == title then return preset end
  end
  return Codes.CUSTOM
end

local function preset_by_letter(letter)
  for _, preset in ipairs(Codes.PRESETS) do
    if preset.letter == letter then return preset end
  end
  return letter == "U" and Codes.CUSTOM or nil
end

local function copy(t)
  local out = {}
  for k, v in pairs(t) do out[k] = v end
  return out
end

function Codes.read_custom_settings(config)
  local modes = { ["New targets"] = "contract", ["Story targets + extra"] = "extra", ["Mystery"] = "mystery" }
  local conditions = { Off = "off", Bonus = "bonus", Required = "required" }
  local items = { Off = "off", Shuffle = "shuffle", ["Shuffle + extras"] = "extras" }
  return {
    targets = math.max(1, math.min(5, math.floor(config.get("targets", 3)))),
    mode = modes[config.get("target_mode", "New targets")] or "contract",
    conditions = conditions[config.get("kill_conditions", "Bonus")] or "bonus",
    complications = math.max(0, math.min(3, math.floor(config.get("complications", 1)))),
    start = config.get("start_point", false) == true,
    exit = config.get("exit", true) == true,
    loadout = config.get("loadout", false) == true,
    items = items[config.get("items", "Shuffle + extras")] or "extras",
    weapons = config.get("npc_weapons", false) == true,
  }
end

function Codes.write_custom_settings(settings, config)
  config.set("targets", math.max(1, math.min(5, math.floor(settings.targets or 3))))
  config.set("target_mode", MODE_TO_LABEL[settings.mode] or "New targets")
  config.set("kill_conditions", CONDITION_TO_LABEL[settings.conditions] or "Bonus")
  config.set("complications", math.max(0, math.min(3, math.floor(settings.complications or 1))))
  config.set("start_point", settings.start == true)
  config.set("exit", settings.exit == true)
  config.set("loadout", settings.loadout == true)
  config.set("items", ITEM_TO_LABEL[settings.items] or "Shuffle + extras")
  config.set("npc_weapons", settings.weapons == true)
end

-- The settings of a preset, or the mod's own settings for Custom.
function Codes.settings_for(preset_id, config)
  local preset = Codes.preset(preset_id)
  if preset and preset.settings then return copy(preset.settings) end
  return Codes.read_custom_settings(config)
end

local function bit(b) return b and "1" or "0" end

function Codes.encode(level, seed, preset_id, settings)
  local preset = Codes.preset(preset_id) or Codes.CUSTOM
  local tail = preset.letter
  if preset == Codes.CUSTOM then
    tail = tail .. tostring(settings.targets) .. MODES[settings.mode] .. CONDITIONS[settings.conditions]
      .. tostring(settings.complications) .. bit(settings.start) .. bit(settings.exit) .. bit(settings.loadout)
      .. ITEMS[settings.items] .. bit(settings.weapons)
  end
  return string.format("BM-%s-%06X-%s", level, seed & 0xffffff, tail)
end

-- level, seed, preset id, settings; or nil and why the code is not valid.
function Codes.decode(code)
  if type(code) ~= "string" then return nil, "no code" end
  code = code:upper():gsub("%s", "")
  local level, hex, tail = code:match("^BM%-(M%d%d)%-(%x+)%-(%u[%w]*)$")
  if not level then return nil, "a code looks like BM-M05-7F3A9C-P" end
  local preset = preset_by_letter(tail:sub(1, 1))
  if not preset then return nil, "unknown preset letter " .. tail:sub(1, 1) end
  local seed = tonumber(hex, 16)
  if preset ~= Codes.CUSTOM then
    return level, seed, preset.id, copy(preset.settings)
  end
  local t, m, c, x, s, e, l, i, w = tail:match("^U([1-5])([CEM])([012])([0-3])([01])([01])([01])([012])([01])$")
  if not t then return nil, "a custom code has nine settings after the U" end
  local modes, conditions, items = invert(MODES), invert(CONDITIONS), invert(ITEMS)
  return level, seed, "custom", {
    targets = tonumber(t), mode = modes[m], conditions = conditions[c], complications = tonumber(x),
    start = s == "1", exit = e == "1", loadout = l == "1", items = items[i], weapons = w == "1",
  }
end

return Codes
