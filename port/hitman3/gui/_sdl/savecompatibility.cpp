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

void WriteSaveIdentity(SModJson *entry, int32 number, const char *name, uint64 fileTime)
{
    SaveSet(entry, "file_time", JsonNewU64Dec(fileTime));
    SaveSet(entry, "campaign_key", ModJsonNewString(s_szCampaignKey));
    SaveSet(entry, "profile_crc", ModJsonNewNumber(static_cast<double>(s_lSessionProfileCRC)));
    SaveSet(entry, "profile_file_time", JsonNewU64Dec(s_lSessionProfileFileTime));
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
    return disabled || SlotMatchesCampaign(entry, doc);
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
