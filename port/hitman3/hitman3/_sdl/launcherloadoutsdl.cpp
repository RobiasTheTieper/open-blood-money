#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "hitman3/gui/menu/elements/weaponupgradeselector.h"
#include "imgui.h"
#include <SDL3/SDL_stdinc.h>

namespace {
constexpr uint64 Bit(EUpgradeType type)
{
    return uint64(1) << type;
}

struct WeaponUpgrade {
    EUpgradeType type;
    const char *name;
    EUpgradeType prerequisite = UT_Dummy;
    uint64 excludes = 0;
};

// The launcher runs before the scene owns a ZHM3WeaponUpgradeControl. These
// are its five authored upgrade lists, in briefing tier order.
static const WeaponUpgrade Sniper[] = {
    { UT_AmmoLowVelocity, "Low-velocity ammo", UT_Dummy, Bit(UT_AmmoArmorPiercing) },
    { UT_DoubleCapMag, "Double capacity clip", UT_Dummy, Bit(UT_BoltAction) },
    { UT_ScopeType1, "Scope type 1", UT_Dummy, Bit(UT_ScopeType2) },
    { UT_Lightweight, "Lightweight frame" },
    { UT_ClipX2, "Extra ammo (+1)", UT_Dummy, Bit(UT_ClipX3) },
    { UT_AmmoArmorPiercing, "Armor-piercing ammo", UT_Dummy, Bit(UT_AmmoLowVelocity) },
    { UT_Silencer1, "Silencer type 1", UT_Dummy, Bit(UT_Silencer2) },
    { UT_CarbonBarrel, "Carbon-fiber barrel" },
    { UT_BoltAction, "Bolt action", UT_Lightweight, Bit(UT_DoubleCapMag) },
    { UT_ClipX3, "Extra ammo (+2)", UT_Dummy, Bit(UT_ClipX2) },
    { UT_Silencer2, "Silencer type 2", UT_Dummy, Bit(UT_Silencer1) },
    { UT_ScopeType2, "Scope type 2", UT_Dummy, Bit(UT_ScopeType1) },
};

static const WeaponUpgrade Silverballer[] = {
    { UT_AmmoLowVelocity, "Low-velocity ammo", UT_Dummy, Bit(UT_AmmoMagnum) },
    { UT_Silencer1, "Silencer type 1", UT_Dummy, Bit(UT_Silencer2) | Bit(UT_LongSlide) },
    { UT_LaserSight, "Laser sight" },
    { UT_RailMount, "Rail mount" },
    { UT_ClipX3, "Extra ammo (+2)" },
    { UT_AmmoMagnum, "Magnum ammo", UT_Dummy, Bit(UT_AmmoLowVelocity) },
    { UT_DualAction, "Dual Silverballers" },
    { UT_LongSlide, "Long slide", UT_Dummy, Bit(UT_Silencer1) | Bit(UT_Silencer2) },
    { UT_DoubleCapMag, "Large clip" },
    { UT_RedDotSight, "Red dot sight", UT_RailMount, Bit(UT_ScopeType1) },
    { UT_Silencer2, "Silencer type 2", UT_Dummy, Bit(UT_Silencer1) | Bit(UT_LongSlide) },
    { UT_FullAuto, "Full auto fire", UT_DoubleCapMag },
    { UT_ScopeType1, "Scope type 1", UT_RailMount, Bit(UT_RedDotSight) },
};

static const WeaponUpgrade Assault[] = {
    { UT_AmmoLowVelocity, "Low-velocity ammo", UT_Dummy, Bit(UT_AmmoArmorPiercing) },
    { UT_Buttstock, "Buttstock" },
    { UT_HandGuard, "R.I.S. handguard" },
    { UT_AmmoArmorPiercing, "Armor-piercing ammo", UT_Dummy, Bit(UT_AmmoLowVelocity) },
    { UT_LaserSight, "Laser sight", UT_HandGuard },
    { UT_RailMount, "Rail mount" },
    { UT_ClipX3, "Extra ammo (+2)" },
    { UT_Silencer1, "Silencer type 1", UT_Dummy, Bit(UT_Silencer2) },
    { UT_PistolGrip, "Pistol grip", UT_HandGuard },
    { UT_ReloadBoost, "Double clip", UT_Dummy, Bit(UT_BeltFeeding) },
    { UT_RedDotSight, "Red dot sight", UT_RailMount, Bit(UT_ScopeType1) },
    { UT_Silencer2, "Silencer type 2", UT_Dummy, Bit(UT_Silencer1) },
    { UT_BeltFeeding, "Drum magazine", UT_Dummy, Bit(UT_ReloadBoost) },
    { UT_ScopeType1, "Scope type 1", UT_RailMount, Bit(UT_RedDotSight) },
};

static const WeaponUpgrade Smg[] = {
    { UT_AmmoLowVelocity, "Low-velocity ammo", UT_Dummy, Bit(UT_AmmoMagnum) },
    { UT_Buttstock, "Buttstock", UT_Dummy, Bit(UT_DefaultButtStock) },
    { UT_DefaultButtStock, "Standard buttstock", UT_Dummy, Bit(UT_Buttstock) },
    { UT_AmmoMagnum, "Magnum ammo", UT_Dummy, Bit(UT_AmmoLowVelocity) },
    { UT_RailMount, "Rail mount" },
    { UT_ClipX3, "Extra ammo (+2)" },
    { UT_Silencer1, "Silencer type 1", UT_Dummy, Bit(UT_Silencer2) },
    { UT_ShortBarrel, "Short barrel" },
    { UT_RapidFire, "Rapid fire" },
    { UT_LaserSight, "Laser sight" },
    { UT_ReloadBoost, "Double clip" },
    { UT_Silencer2, "Silencer type 2", UT_Dummy, Bit(UT_Silencer1) },
    { UT_RedDotSight, "Red dot sight", UT_RailMount },
};

static const WeaponUpgrade Shotgun[] = {
    { UT_AmmoFlechetteSlugs, "Flechette ammo", UT_Dummy, Bit(UT_AmmoGaugesSlugs) },
    { UT_Buttstock, "Buttstock" },
    { UT_AmmoGaugesSlugs, "12 gauge slugs", UT_Dummy, Bit(UT_AmmoFlechetteSlugs) },
    { UT_ReloadBoost, "Reload boost" },
    { UT_ClipX3, "Extra ammo (+2)" },
    { UT_RailMount, "Rail mount" },
    { UT_ShortBarrel, "Short barrel", UT_Dummy, Bit(UT_Silencer1) },
    { UT_Magazine, "Magazine" },
    { UT_LaserSight, "Laser sight" },
    { UT_Silencer1, "Silencer type 1", UT_Dummy, Bit(UT_AmmoFlechetteSlugs) | Bit(UT_AmmoGaugesSlugs) | Bit(UT_ShortBarrel) },
    { UT_RedDotSight, "Red dot sight", UT_RailMount },
};

struct Weapon {
    const char *name;
    EHM3ItemType item;
    const WeaponUpgrade *upgrades;
    int count;
    uint64 selected = 0;
};

static Weapon weapons[] = {
    { "Silverballer", eHM3CustomHardballer, Silverballer, IM_ARRAYSIZE(Silverballer) },
    { "SP12 Shotgun", eHM3CustomSG, Shotgun, IM_ARRAYSIZE(Shotgun) },
    { "SMG Tactical", eHM3CustomSMG, Smg, IM_ARRAYSIZE(Smg) },
    { "M4", eHM3CustomMG, Assault, IM_ARRAYSIZE(Assault) },
    { "W2000", eHM3CustomSniper, Sniper, IM_ARRAYSIZE(Sniper) }
};

struct ExtraWeapon {
    const char *name;
    EHM3ItemType item;
};

// Collectible non-custom weapons (ZLevelLinking::IsItemAllowedAvailable).
static const ExtraWeapon extraWeapons[] = {
    { "None", eHM3NoType },
    { "Desert Eagle", eHM3Gun_DesertEagle_01 },
    { "SLP .40", eHM3Gun_HKusp_01 },
    { "SLP .40 .S", eHM3Gun_HKusp_Silenced_01 },
    { "Bull .480", eHM3Gun_Taurus_01 },
    { "Six Shooter", eHM3Gun_SixShooter_01 },
    { "Snub Nosed", eHM3Gun_StubNosed_01 },
    { "Nailer", eHM3Gun_NailGun_01 },
    { "MP5", eHM3SMG_MP5_01 },
    { "MP7", eHM3SMG_MP7_01 },
    { "MP9", eHM3SMG_RugerMP9_01 },
    { "SAF SMG", eHM3SMG_FamaeSAF_01 },
    { "TMP", eHM3SMG_SteyrTMP_01 },
    { "Shotgun", eHM3Rifle_Remington_01 },
    { "Air Rifle", eHM3Rifle_Airrifle_Tranquilizer_01 },
    { "Elephant Rifle", eHM3Rifle_Enfield_01 },
    { "FN-2000", eHM3Rifle_FN2000_01 },
    { "M14", eHM3Rifle_M14_01 },
    { "SG552", eHM3Rifle_SG552_01 },
    { "Kazo TRG", eHM3SniperRifle_SakoTRG_01 },
    { "Dragunov SVD", eHM3SniperRifle_Dragunov_01 },
    { "Browning Sniper", eHM3SniperRifle_Browning_01 },
};

static bool carrySilverballer;
static int longGun; // Zero means no additional weapon.
static int extraWeapon; // Zero means no collectible extra weapon.
static uint64 equipmentMask;
static const char *const equipmentNames[] = {
    "Painkillers", "7x50 zoom binoculars", "Improved lockpick", "Kevlar vest",
    "Enhanced detonator", "Adrenaline", "Flak vest", "Extra mine",
    "Cratt Schultz lockpick", "Foil-padded suitcase", "Flexible flak vest"
};

static ZItemUpgrades &Catalogue()
{
    static ZItemUpgrades s_Catalogue;
    return s_Catalogue;
}

static void PackWeapon(ZLevelLinking *level, const Weapon &weapon)
{
    sSuitcaseItem item;
    if (level->GetAvailableItem(weapon.item, item) < 0)
        return;
    item.lUpgradeMask = weapon.selected;
    item.lUpgradesAvailable |= weapon.selected;
    level->AddAvailableItem(item, true);
    if (weapon.item == eHM3CustomHardballer && (weapon.selected & Bit(UT_DualAction))) {
        // The briefing packs the dual pickup so inventory creates both pistols.
        item.ItemType = eHM3CustomHardballerPickup;
        item.bInSuitcase = true;
        level->AddAvailableItem(item, true);
    } else {
        level->PutItemInSuitcase(weapon.item);
    }
}
} // namespace

// The launcher's mission page shows the loadout as rows (launchersdl.cpp).
int LoadoutWeaponCount()
{
    return IM_ARRAYSIZE(weapons);
}

const char *LoadoutWeaponName(int weapon)
{
    return weapons[weapon].name;
}

bool *LoadoutCarrySilverballer()
{
    return &carrySilverballer;
}

int *LoadoutLongGun()
{
    return &longGun;
}

int LoadoutExtraWeaponCount()
{
    return IM_ARRAYSIZE(extraWeapons);
}

const char *LoadoutExtraWeaponName(int weapon)
{
    return extraWeapons[weapon].name;
}

int *LoadoutExtraWeapon()
{
    return &extraWeapon;
}

int LoadoutUpgradeCount(int weapon)
{
    return weapons[weapon].count;
}

const char *LoadoutUpgradeName(int weapon, int upgrade)
{
    return weapons[weapon].upgrades[upgrade].name;
}

bool LoadoutUpgradeOn(int weapon, int upgrade)
{
    return (weapons[weapon].selected & Bit(weapons[weapon].upgrades[upgrade].type)) != 0;
}

void LoadoutSetUpgrade(int weapon, int upgrade, bool enabled)
{
    Weapon &item = weapons[weapon];
    const WeaponUpgrade &option = item.upgrades[upgrade];
    uint64 bit = Bit(option.type);
    if (enabled) {
        item.selected &= ~option.excludes;
        item.selected |= bit;
        if (option.prerequisite != UT_Dummy)
            item.selected |= Bit(option.prerequisite);
    } else {
        item.selected &= ~bit;
    }
    for (int j = 0; j < item.count; ++j) {
        const WeaponUpgrade &other = item.upgrades[j];
        // Some exclusions are listed on only one of the two scene objects.
        if ((enabled && (other.excludes & bit)) || (other.prerequisite != UT_Dummy && !(item.selected & Bit(other.prerequisite))))
            item.selected &= ~Bit(other.type);
    }
}

void LoadoutSetAllUpgrades(int weapon, bool enabled)
{
    weapons[weapon].selected = 0;
    if (!enabled)
        return;
    // Enabling top-to-bottom lets the lower option win any conflict.
    for (int i = 0; i < weapons[weapon].count; ++i)
        LoadoutSetUpgrade(weapon, i, true);
}

int LoadoutEquipmentCount()
{
    return Catalogue().GetSize();
}

const char *LoadoutEquipmentName(int index)
{
    return equipmentNames[index];
}

bool LoadoutEquipmentOn(int index)
{
    return (equipmentMask & (uint64(1) << Catalogue().GetUpgrade(index)->iBitShift)) != 0;
}

void LoadoutSetEquipment(int index, bool enabled)
{
    const ZItemUpgrades::SItemUpgrade &option = *Catalogue().GetUpgrade(index);
    const uint64 bit = uint64(1) << option.iBitShift;
    equipmentMask &= ~bit;
    if (!enabled)
        return;
    // Only one model of a vest or lockpick can be worn or carried.
    for (int j = 0; j < Catalogue().GetSize(); ++j) {
        const ZItemUpgrades::SItemUpgrade &other = *Catalogue().GetUpgrade(j);
        if (other.eItemType == option.eItemType)
            equipmentMask &= ~(uint64(1) << other.iBitShift);
    }
    equipmentMask |= bit;
}

void LoadoutSetAllEquipment(bool enabled)
{
    equipmentMask = 0;
    if (!enabled)
        return;
    // Enabling top-to-bottom lets the lower vest/lockpick win any conflict.
    for (int i = 0; i < LoadoutEquipmentCount(); ++i)
        LoadoutSetEquipment(i, true);
}

void ApplyLauncherLoadout(ZLevelLinking *level)
{
    if (carrySilverballer)
        PackWeapon(level, weapons[0]);
    if (longGun)
        PackWeapon(level, weapons[longGun]);
    if (extraWeapon > 0 && extraWeapon < IM_ARRAYSIZE(extraWeapons)) {
        sSuitcaseItem item;
        item.set(extraWeapons[extraWeapon].item, 0, 0, 0, true);
        level->AddAvailableItem(item, true);
    }

    ZItemUpgrades catalogue;
    for (int i = 0; i < catalogue.GetSize(); ++i) {
        const ZItemUpgrades::SItemUpgrade &option = *catalogue.GetUpgrade(i);
        const uint64 bit = uint64(1) << option.iBitShift;
        sSuitcaseItem item;
        if (!(equipmentMask & bit) || level->GetAvailableItem(option.eItemType, item) < 0)
            continue;
        item.lUpgradeMask |= bit;
        item.lUpgradesAvailable |= bit;
        level->AddAvailableItem(item, true);
        // The lockpick timer reads the suitcase entry. The lined case is a
        // profile flag on the sniper case. GiveDefaultWeapons packs the rest.
        if (option.eItemType == eHM3Lockpick)
            level->PutItemInSuitcase(option.eItemType);
    }
}

// A loadout as one line of text for the launcher's saved slots
// (launcher.loadouts in obm.config.json): the Silverballer, the second weapon, each
// weapon's upgrade mask and the equipment mask, comma separated.
void LoadoutToText(char *pszText, int lSize)
{
    SDL_snprintf(pszText, lSize, "%d,%d", carrySilverballer ? 1 : 0, longGun);
    for (int i = 0; i < IM_ARRAYSIZE(weapons); ++i) {
        const size_t lUsed = SDL_strlen(pszText);
        SDL_snprintf(pszText + lUsed, lSize - lUsed, ",%llx", static_cast<unsigned long long>(weapons[i].selected));
    }
    const size_t lUsed = SDL_strlen(pszText);
    SDL_snprintf(pszText + lUsed, lSize - lUsed, ",%llx", static_cast<unsigned long long>(equipmentMask));
    if (extraWeapon > 0) {
        const size_t lEnd = SDL_strlen(pszText);
        SDL_snprintf(pszText + lEnd, lSize - lEnd, ",%d", extraWeapon);
    }
}

// An empty or unreadable line is an empty loadout.
void LoadoutFromText(const char *pszText)
{
    carrySilverballer = false;
    longGun = 0;
    extraWeapon = 0;
    equipmentMask = 0;
    for (int i = 0; i < IM_ARRAYSIZE(weapons); ++i)
        weapons[i].selected = 0;
    if (!pszText || !pszText[0])
        return;
    char *pszEnd = 0;
    carrySilverballer = SDL_strtol(pszText, &pszEnd, 10) != 0;
    if (*pszEnd != ',')
        return;
    const int lLongGun = static_cast<int>(SDL_strtol(pszEnd + 1, &pszEnd, 10));
    longGun = SDL_clamp(lLongGun, 0, static_cast<int>(IM_ARRAYSIZE(weapons)) - 1);
    for (int i = 0; i < IM_ARRAYSIZE(weapons) && *pszEnd == ','; ++i)
        weapons[i].selected = SDL_strtoull(pszEnd + 1, &pszEnd, 16);
    if (*pszEnd == ',')
        equipmentMask = SDL_strtoull(pszEnd + 1, &pszEnd, 16);
    if (*pszEnd == ',') {
        const int lExtra = static_cast<int>(SDL_strtol(pszEnd + 1, &pszEnd, 10));
        extraWeapon = SDL_clamp(lExtra, 0, static_cast<int>(IM_ARRAYSIZE(extraWeapons)) - 1);
    }
}
