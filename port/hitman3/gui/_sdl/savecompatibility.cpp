#include "hitman3/gui/_sdl/saveinternal.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "engine/globals/globals.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/system/sysinterface.h"

namespace SaveStorage {

static uint32 s_lSessionProfileCRC;
static uint64 s_lSessionProfileFileTime;
static char s_szCampaignKey[160];
static uint64 s_Session;

enum { LOADOUT_KEY_MAX = OBM_AVAILABLE_ITEMS_MAX * 48 };

// A slot belongs to a profile, difficulty and campaign starting point. Only
// stable progression fields belong in its key: save counts, options and the
// index assigned while listing profiles can all change during a mission.
static void CampaignKey(const sProfileHeader &profile, char (&key)[160])
{
    const int32 difficulty = SDL_clamp(profile.lDifficulty, 0, OBM_DIFFICULTY_COUNT - 1);
    const sHeader &h = profile.aHeaders[difficulty];
    SDL_snprintf(key, sizeof(key), "%d/%d/%d/%d/%u/%u", difficulty, h.lCompletedLevelsFlags,
        h.lUnlockedLevelsFlags, h.lLastCompletedLevel, h.lMoney, h.lNotoriety);
}

void BeginCampaign(const sProfileHeader &profile, uint32 crc, uint64 fileTime)
{
    ++s_Session;
    CampaignKey(profile, s_szCampaignKey);
    s_lSessionProfileCRC = crc;
    s_lSessionProfileFileTime = fileTime;
}

// Legacy slots stored only a checksum of the in-memory profile. The newest
// save's profile is embedded alongside the slots. Remember that association
// before a later write replaces the embedded profile with newer progress.
void IdentifyLegacyCampaign(SModJson *doc)
{
    if (ModJsonGet(doc, "legacy_campaign_key"))
        return;
    const SModJson *latest = ModJsonGet(doc, "quicksave");
    const SModJson *slots = ModJsonGet(doc, "saves");
    if (slots && slots->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < slots->lCount; ++i) {
            const SModJson *slot = slots->ppItems[i];
            if (slot->eType == MOD_JSON_OBJECT && (!latest || latest->eType != MOD_JSON_OBJECT || JsonReadU64(slot, "file_time", 0) > JsonReadU64(latest, "file_time", 0)))
                latest = slot;
        }
    }
    if (!latest || !ModJsonGet(latest, "profile_crc") || ModJsonGet(latest, "campaign_key"))
        return;
    sProfileHeader stored;
    if (!ReadProfileHeaderFields(doc, stored))
        return;
    char key[160];
    CampaignKey(stored, key);
    SaveSet(doc, "legacy_campaign_key", ModJsonNewString(key));
    SaveSet(doc, "legacy_profile_crc", ModJsonNewNumber(JsonReadU32(latest, "profile_crc", 0)));
}

static sHeader &CampaignHeader(sProfileHeader &profile)
{
    return profile.aHeaders[SDL_clamp(profile.lDifficulty, 0, OBM_DIFFICULTY_COUNT - 1)];
}

// The items 47 started the mission with. Loading restarts the mission with the
// packed ones and then reads each saved item back into them, so a different
// set reads past the items it finds and crashes. Upgrades and counts matter
// too: they add clips, a second weapon, a case or more copies of an item.
static bool LoadoutKey(const sHeader &h, char *key, size_t size)
{
    const int32 count = SDL_clamp(h.lNumAvailableItems, 0, OBM_AVAILABLE_ITEMS_MAX);
    size_t used = 0;
    key[0] = 0;
    for (int32 i = 0; i < count; ++i) {
        const sSuitcaseItem &item = h.aAvailableItems[i];
        if (!item.bInSuitcase)
            continue;
        const int written = SDL_snprintf(key + used, size - used, "%s%d:%d:%" SDL_PRIx64, used ? "/" : "",
            static_cast<int>(item.ItemType), static_cast<int>(item.lNumAmmo), static_cast<Uint64>(item.lUpgradeMask));
        if (written < 0 || static_cast<size_t>(written) >= size - used)
            return false;
        used += written;
    }
    return true;
}

// Packs the items of a loadout key into h, in the key's order. A purchase
// changes the campaign key (its money), so a campaign's save never takes an
// upgrade away here: only what is packed and fitted changes. False, with h
// partly changed, for a damaged key or an item the campaign does not have.
static bool PackLoadoutKey(const char *key, sHeader &h, bool campaign)
{
    int32 count = SDL_clamp(h.lNumAvailableItems, 0, OBM_AVAILABLE_ITEMS_MAX);
    for (int32 i = 0; i < count; ++i) {
        h.aAvailableItems[i].bInSuitcase = false;
        // Quick Play's upgrades are only the launcher's choice for this start,
        // and GiveDefaultWeapons packs equipment that has one.
        if (!campaign)
            h.aAvailableItems[i].lUpgradeMask = 0;
    }
    int32 packed = 0;
    int32 last = -1;
    bool ordered = true;
    sSuitcaseItem saved[OBM_AVAILABLE_ITEMS_MAX];
    while (*key) {
        char *end = nullptr;
        const long type = SDL_strtol(key, &end, 10);
        if (end == key || *end != ':' || packed == OBM_AVAILABLE_ITEMS_MAX)
            return false;
        key = end + 1;
        const long ammo = SDL_strtol(key, &end, 10);
        if (end == key || *end != ':')
            return false;
        key = end + 1;
        const uint64 upgrades = SDL_strtoull(key, &end, 16);
        if (end == key || (*end && *end != '/'))
            return false;
        key = *end ? end + 1 : end;
        int32 row = 0;
        while (row < count && h.aAvailableItems[row].ItemType != type)
            ++row;
        if (row == count) {
            if (campaign || count == OBM_AVAILABLE_ITEMS_MAX)
                return false;
            h.aAvailableItems[count++].set(static_cast<EHM3ItemType>(type), 0, 0, 0, false);
        }
        sSuitcaseItem &item = h.aAvailableItems[row];
        if (item.bInSuitcase)
            return false;
        item.bInSuitcase = true;
        item.lNumAmmo = static_cast<int32>(ammo);
        item.lUpgradeMask = upgrades;
        item.lUpgradesAvailable |= upgrades;
        ordered = ordered && row > last;
        last = row;
        saved[packed++] = item;
    }
    // The mission hands the items out in the order of their rows.
    for (int32 i = 0, next = 0; !ordered && i < count; ++i) {
        if (h.aAvailableItems[i].bInSuitcase)
            h.aAvailableItems[i] = saved[next++];
    }
    h.lNumAvailableItems = count;
    h.lNumSuitcaseItems = packed;
    return true;
}

// Whether the running game can start the mission with the items a save was
// made with; with apply, it packs them. Saves from before the key was recorded
// cannot be checked: they load with whatever is packed.
static bool SavedLoadout(const SModJson *slot, sProfileHeader *profile, bool apply)
{
    char key[LOADOUT_KEY_MAX];
    if (!profile || !ModJsonGet(slot, "loadout_key"))
        return true;
    sHeader &h = CampaignHeader(*profile);
    const char *saved = ModJsonString(slot, "loadout_key", "");
    if (LoadoutKey(h, key, sizeof(key)) && SDL_strcmp(saved, key) == 0)
        return true;
    sHeader packed = h;
    if (!PackLoadoutKey(saved, packed, profile->sProfileName[0] != 0))
        return false;
    if (apply) {
        SDL_Log("load: packed the items the save was made with (%s, was %s)", saved, key);
        h = packed;
    }
    return true;
}

void PackSavedLoadout(const SModJson *slot, ZLevelLinking *level)
{
    if (!level || !SavedLoadout(slot, level->GetProfileHeader(), true))
        return;
    // The restarted mission reads the profile from the globals.
    level->WriteGlobals();
}

bool SlotEntryValid(const SModJson *pSlot)
{
    if (!pSlot || pSlot->eType != MOD_JSON_OBJECT)
        return false;
    const int32 lLevel = JsonReadI32(pSlot, "level", -1);
    const uint32 lControlSize = JsonReadU32(pSlot, "control_size", 0);
    const uint32 lDataSize = JsonReadU32(pSlot, "data_size", 0);
    return lLevel >= 0 && lLevel < CAMPAIGN_LEVEL_COUNT && lControlSize > 0 && lControlSize <= static_cast<uint32>(OBM_SAVE_MAX_STREAM_SIZE) &&
        lDataSize > 0 && lDataSize <= static_cast<uint32>(OBM_SAVE_MAX_STREAM_SIZE) && ModJsonString(pSlot, "control_zlib_b64", "")[0] &&
        ModJsonString(pSlot, "data_zlib_b64", "")[0];
}

static bool SlotMatchesCampaign(const SModJson *slot, const SModJson *profileDoc)
{
    const char *key = ModJsonString(slot, "campaign_key", "");
    if (*key)
        return SDL_strcmp(key, s_szCampaignKey) == 0;
    // Old slots only have a checksum over the raw in-memory profile header.
    if (!ModJsonGet(slot, "profile_crc") || !ModJsonGet(slot, "profile_file_time"))
        return false;
    if (JsonReadU32(slot, "profile_crc", 0) == s_lSessionProfileCRC)
        return true;
    return JsonReadU32(slot, "profile_crc", 0) == JsonReadU32(profileDoc, "legacy_profile_crc", 0) &&
        SDL_strcmp(ModJsonString(profileDoc, "legacy_campaign_key", ""), s_szCampaignKey) == 0;
}

void WriteSaveIdentity(SModJson *entry, int32 number, const char *name, uint64 fileTime, const sProfileHeader *profile)
{
    SaveSet(entry, "file_time", JsonNewU64Dec(fileTime));
    SaveSet(entry, "campaign_key", ModJsonNewString(s_szCampaignKey));
    SaveSet(entry, "profile_crc", ModJsonNewNumber(static_cast<double>(s_lSessionProfileCRC)));
    SaveSet(entry, "profile_file_time", JsonNewU64Dec(s_lSessionProfileFileTime));
    char loadout[LOADOUT_KEY_MAX];
    if (profile && LoadoutKey(profile->aHeaders[SDL_clamp(profile->lDifficulty, 0, OBM_DIFFICULTY_COUNT - 1)], loadout, sizeof(loadout)))
        SaveSet(entry, "loadout_key", ModJsonNewString(loadout));
    SaveSet(entry, "level", ModJsonNewNumber(number));
    SaveSet(entry, "level_name", ModJsonNewString(name ? name : ""));
    if (const SModLevelDef *custom = ModManagerActiveCustomLevel()) {
        SaveSet(entry, "mod_id", ModJsonNewString(custom->szModId));
        SaveSet(entry, "level_id", ModJsonNewString(custom->szId));
    }
}

bool MatchesWorld(const SModJson *entry)
{
    const SModLevelDef *custom = ModManagerActiveCustomLevel();
    // Legacy slots have no reliable custom identity. Keep them available
    // in the original campaign only, even when campaign filtering is off.
    if (!custom)
        return !ModJsonGet(entry, "mod_id") && !ModJsonGet(entry, "level_id");
    return SDL_strcasecmp(ModJsonString(entry, "mod_id", ""), custom->szModId) == 0 &&
        SDL_strcasecmp(ModJsonString(entry, "level_id", ""), custom->szId) == 0;
}

bool CanLoadSlot(const SModJson *entry, const SModJson *doc, ZLevelLinking *level, bool quick)
{
    if (!SlotEntryValid(entry) || !MatchesWorld(entry))
        return false;
    if (level && level->GetProfileHeader()) {
        const char *owner = level->GetProfileHeader()->sProfileName;
        if ((!*owner) != QuickSaveOnly(doc) || (*owner && !ProfileNamesCollide(owner, ModJsonString(doc, "profile_name", ""))))
            return false;
    }
    const bool disabled = g_pSysInterface && g_pSysInterface->GetOption("DisableSaveGameFilter", 0);
    if (!quick && disabled)
        return true;
    if (level) {
        if (JsonReadI32(entry, "level", -1) != level->GetCurrentLevelNum())
            return false;
        const char *saved = ModJsonString(entry, "level_name", "");
        const char *current = level->GetCurrentLevelName();
        if (*saved && current && *current && SDL_strcasecmp(saved, current) != 0)
            return false;
    }
    if (disabled)
        return true;
    return SlotMatchesCampaign(entry, doc) && SavedLoadout(entry, level ? level->GetProfileHeader() : nullptr, false);
}

} // namespace SaveStorage

uint64 SaveSessionId()
{
    return SaveStorage::s_Session;
}

const char *SaveCampaignKey()
{
    return SaveStorage::s_szCampaignKey;
}
