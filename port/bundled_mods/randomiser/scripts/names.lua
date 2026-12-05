-- Readable names for what the engine calls Clothbundles!HMAS_ChileanGuard_02
-- or M01_YardReception_01a: the briefing and dossier describe people, rooms
-- and items cleanly for players.

local Names = {}

-- "YardReception_01a" -> { "Yard", "Reception" }: words of a CamelCase or
-- snake_case name, without numbers and variant suffixes.
local function words(text)
  local out = {}
  text = text:gsub("(%l)(%u)", "%1 %2"):gsub("(%u)(%u%l)", "%1 %2"):gsub("_", " "):gsub("%-", " ")
  for word in text:gmatch("%S+") do
    local is_number = word:match("^%d+%a?$") or word:match("^%a?%d+$") or word:match("^#%d+$")
    if not is_number and #word > 0 then
      out[#out + 1] = word:sub(1, 1):upper() .. word:sub(2)
    end
  end
  return out
end

local function leaf(path)
  return (path or ""):match("([^!]+)$") or ""
end

local OUTFIT_WORDS = { Hmas = true, HMAS = true, Male = true, Female = true }

-- 47's own suit, or a disguise's name ("HM3AS_OperaActor_02-Mauser" -> "Opera
-- Actor").
function Names.outfit(raw)
  if not raw or raw == "" then return "Civilian clothes" end
  if raw == "HitmanTemplate" then return "47's suit" end
  local name = leaf(raw):gsub("^HM3AS_", ""):gsub("^HMAS_?", ""):gsub("^HmAs_?", ""):gsub("%-.*$", ""):gsub("#%d+$", "")
  local kept = {}
  for _, word in ipairs(words(name)) do
    if not OUTFIT_WORDS[word] then kept[#kept + 1] = word end
  end
  return #kept > 0 and table.concat(kept, " ") or "Disguise"
end

-- Exact room aliases for developer room names that abbreviate heavily.
local AREA_ALIASES = {
  M05_Bottom_A = "Street West",
  M05_Bottom_B = "Street North",
  M05_Bottom_C = "Street East",
  M05_Bottom_D = "Main Street",
  EW_out_front = "East Wing Front",
  M12_EW_ArrivelHall = "East Wing Arrival Hall",
  outside_part01 = "Lower Deck Bow",
  outside_part02 = "Mid Deck Outside",
  outside_part06 = "Lower Deck Stern",
}

local AREA_WORD_MAP = {
  EW = "East Wing",
  WW = "West Wing",
  MainBld = "Main Building",
  Out = "Outside",
  Bas = "Basement",
  Gar = "Garage",
  RP = "Red Party",
  BP = "Blue Party",
  BS = "Bookshop",
  SS = "Street",
  Arrivel = "Arrival",
  Corridor = "Corridor",
  Vip = "VIP",
  VIP = "VIP",
}

-- The area a room belongs to: cleaned of level prefixes, deck codes and
-- variant suffixes ("M08_5thD_VIP_Club" -> "5th Deck VIP Club").
function Names.area(room)
  if not room or room == "" then return "Unknown area" end
  if AREA_ALIASES[room] then return AREA_ALIASES[room] end
  local name = room:gsub("^M%d%d_", ""):gsub("^Hideout_", ""):gsub("#%d+$", "")
  name = name:gsub("(%d+)(%a%a)D_", "%1%2 Deck_")
  name = name:gsub("^(%d+)(%a%a)_", "%1%2 Floor_")
  local raw_words = words(name)
  local out = {}
  for _, w in ipairs(raw_words) do
    local mapped = AREA_WORD_MAP[w] or w
    if #out == 0 or out[#out] ~= mapped then
      out[#out + 1] = mapped
    end
  end
  return #out > 0 and table.concat(out, " ") or room
end

-- A person's codename from their scene name ("Guard_KitchenGarden_Patrol" ->
-- "Kitchen Garden Patrol"), for the dossier.
local GENERIC = { Male = true, Female = true, Man = true, Woman = true, Guard = true, Civilian = true }

function Names.person(raw)
  local list = words(leaf(raw))
  -- "PhotoGroup!WomanModel!Woman": a bare word takes its group's name.
  if #list == 1 and GENERIC[list[1]] then
    local parent = (raw or ""):match("([^!]+)![^!]+$")
    if parent then list = words(parent) end
  end
  if #list > 1 and (list[1] == "Guard" or list[1] == "Civilian") then table.remove(list, 1) end
  local text = table.concat(list, " ")
  if #text > 28 then text = text:sub(1, 27) .. "." end
  return text ~= "" and text or "Unknown"
end

local ITEM_LABELS = {
  Custom_Pistol = "Silverballer",
  Custom_SMG = "Custom SMG",
  Custom_Shotgun = "Custom Shotgun",
  Custom_M4 = "M4 Carbine",
  Custom_Sniper = "W2000 Sniper",
  CC_FiberWire_01 = "Fiber Wire",
  CC_Syringe_Poison_01 = "Poison Syringe",
  CC_Syringe_Anastetic_01 = "Sedative Syringe",
  CC_Knife_Kitchen_01 = "Kitchen Knife",
  CC_Knife_Bowie_01 = "Bowie Knife",
  CC_Knife_Stiletto_01 = "Stiletto",
  CC_Hammer_01 = "Hammer",
  CC_Screwdriver_01 = "Screwdriver",
  CC_BaseballBat_01 = "Baseball Bat",
  CC_Shovel_01 = "Shovel",
  CC_MeatCleaver_01 = "Meat Cleaver",
  CC_HedgeCutter_01 = "Hedge Cutter",
  CC_FireExtinguisher_01 = "Fire Extinguisher",
  CC_CaneSword_01 = "Sword Cane",
  Equip_Bomb_01 = "RU-AP Mine",
  Equip_BombRemote_01 = "Mine Detonator",
  Equip_LockPick_01 = "Lockpick",
  Equip_LockPick_02 = "Lockpick",
  Equip_LockPick_03 = "Lockpick",
  Gun_HKusp_Silenced_01 = "Silenced SLP .40",
  Gun_HKusp_01 = "SLP .40",
  Gun_Deagle_01 = "Desert Eagle",
  Gun_Bull_01 = "Bull .480",
  Gun_SixShooter_01 = "Six Shooter",
  Gun_TMP_01 = "TMP",
  Gun_MP5_01 = "MP5",
  Gun_MP7_01 = "MP7",
  Gun_MP9_01 = "MP9",
  Gun_SPAS12_01 = "SPAS-12",
  Gun_Shotgun_01 = "Shotgun",
  Gun_M4_01 = "M4",
  Gun_FN2000_01 = "FN-2000",
  Gun_W2000_01 = "W2000 Sniper",
  Gun_Dragunov_01 = "Dragunov SVD",
  Gun_AirRifle_01 = "Air Rifle",
  Gun_NailGun_01 = "Nail Gun",
}

-- An item template's name for people ("CC_Knife_Kitchen_01" -> "Kitchen Knife").
function Names.item(template)
  if ITEM_LABELS[template] then return ITEM_LABELS[template] end
  local list = words((template or ""):gsub("^CC_", ""):gsub("^Gun_", ""):gsub("^Equip_", ""):gsub("^Item_", ""))
  return #list > 0 and table.concat(list, " ") or template
end

local CLASS_LABELS = {
  pistol = "a pistol",
  smg = "a submachine gun",
  shotgun = "a shotgun",
  rifle = "an assault rifle",
  sniper = "a sniper rifle",
}

local CAUSE_LABELS = {
  fiber_wire = "fiber wire",
  poison = "poison",
  sedative = "sedative",
  explosive = "explosive",
  pistol = "pistol",
  smg = "submachine gun",
  shotgun = "shotgun",
  rifle = "assault rifle",
  sniper = "sniper rifle",
  melee = "melee weapon",
  accident = "accident",
  unknown = "unknown cause",
}

-- How someone died, from actor_killed's report ("pistol, headshot").
function Names.cause(info)
  local text = CAUSE_LABELS[info.cause] or info.cause or "unknown cause"
  if info.headshot then text = text .. ", headshot" end
  return text
end

function Names.armed(weapon_class)
  return CLASS_LABELS[weapon_class]
end

local ROLE_LABELS = {
  guard = "guard",
  police = "police officer",
  civilian = "civilian",
  vip = "VIP",
  target = "VIP",
  optional_target = "VIP",
}

function Names.role(role)
  return ROLE_LABELS[role] or "person"
end

return Names
