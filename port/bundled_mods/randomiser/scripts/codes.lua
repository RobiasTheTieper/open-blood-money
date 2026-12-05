-- Difficulties, the settings a contract is made from, and shareable codes.
--
-- A code names everything a contract depends on, so pasting it gives the
-- same contract: BM-M05-7F3A9C-N5 is Normal on A New Life with seed 7F3A9C,
-- and its last digit holds the switches (1 random start and exit, 2 random
-- loadout, 4 shuffled items).

local Codes = {}

Codes.DIFFICULTIES = {
  { id = "easy", letter = "E", title = "Easy", blurb = "One new target, killed any way you like.",
    targets = 1, conditions = "off", complications = 0 },
  { id = "normal", letter = "N", title = "Normal", blurb = "Two new targets with bonus kill conditions, and one complication.",
    targets = 2, conditions = "bonus", complications = 1 },
  { id = "hard", letter = "H", title = "Hard", blurb = "Three new targets: every kill condition and both complications must be met.",
    targets = 3, conditions = "required", complications = 2 },
}

function Codes.difficulty(id)
  for _, d in ipairs(Codes.DIFFICULTIES) do
    if d.id == id then return d end
  end
  return Codes.DIFFICULTIES[2]
end

local function by_field(field, value)
  for _, d in ipairs(Codes.DIFFICULTIES) do
    if d[field] == value then return d end
  end
  return nil
end

-- The settings of a contract: the difficulty's, and the three switches.
function Codes.settings(difficulty_id, start_exit, loadout, items)
  local d = Codes.difficulty(difficulty_id)
  return {
    difficulty = d.id, targets = d.targets, conditions = d.conditions, complications = d.complications,
    start_exit = start_exit == true, loadout = loadout == true, items = items == true,
  }
end

-- The settings the mod's settings page holds, at a given difficulty or its own.
function Codes.from_config(config, difficulty_id)
  local d = difficulty_id and Codes.difficulty(difficulty_id) or by_field("title", config.get("difficulty", "Normal"))
  return Codes.settings((d or Codes.DIFFICULTIES[2]).id, config.get("start_exit", true) == true,
    config.get("loadout", false) == true, config.get("items", true) == true)
end

function Codes.encode(level, seed, settings)
  local flags = (settings.start_exit and 1 or 0) + (settings.loadout and 2 or 0) + (settings.items and 4 or 0)
  return string.format("BM-%s-%06X-%s%d", level, seed & 0xffffff, Codes.difficulty(settings.difficulty).letter, flags)
end

-- level, seed, settings; or nil and why the code is not valid.
function Codes.decode(code)
  if type(code) ~= "string" then return nil, "no code" end
  code = code:upper():gsub("%s", "")
  local level, hex, letter, digit = code:match("^BM%-(M%d%d)%-(%x%x?%x?%x?%x?%x?)%-(%u)([0-7])$")
  if not level then return nil, "a code looks like BM-M05-7F3A9C-N5" end
  local d = by_field("letter", letter)
  if not d then return nil, "unknown difficulty letter " .. letter end
  local flags = tonumber(digit)
  return level, tonumber(hex, 16), Codes.settings(d.id, flags & 1 ~= 0, flags & 2 ~= 0, flags & 4 ~= 0)
end

return Codes
