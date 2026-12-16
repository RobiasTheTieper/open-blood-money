#include "hitman3/gui/_sdl/saveinternal.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "hitman3/levelcontrol/rating.h"

namespace SaveStorage {

static const char *const s_apszDifficultyNames[OBM_DIFFICULTY_COUNT] = {
    "rookie", "normal", "expert", "professional"
};

// --- 64-bit integer JSON helpers (lossless across double's 53-bit limit) ---

static SModJson *JsonNewU64Hex(uint64 lVal)
{
    char szBuf[32];
    SDL_snprintf(szBuf, sizeof(szBuf), "0x%llx", static_cast<unsigned long long>(lVal));
    return ModJsonNewString(szBuf);
}

SModJson *JsonNewU64Dec(uint64 lVal)
{
    char szBuf[32];
    SDL_snprintf(szBuf, sizeof(szBuf), "%llu", static_cast<unsigned long long>(lVal));
    return ModJsonNewString(szBuf);
}

static SModJson *JsonNewI64Dec(int64 lVal)
{
    char szBuf[32];
    SDL_snprintf(szBuf, sizeof(szBuf), "%lld", static_cast<long long>(lVal));
    return ModJsonNewString(szBuf);
}

static int32 JsonNumberToI32(const SModJson *pVal, int32 lDefault)
{
    if (!pVal || pVal->eType != MOD_JSON_NUMBER)
        return lDefault;
    const double f = pVal->fValue;
    if (SDL_isnan(f) || SDL_isinf(f))
        return lDefault;
    if (f < -2147483648.0)
        return -2147483647 - 1;
    if (f > 2147483647.0)
        return 2147483647;
    return static_cast<int32>(f);
}

uint64 JsonReadU64(const SModJson *pObj, const char *pszKey, uint64 lDefault)
{
    const SModJson *pVal = ModJsonGet(pObj, pszKey);
    if (!pVal)
        return lDefault;
    if (pVal->eType == MOD_JSON_STRING && pVal->pszValue)
        return static_cast<uint64>(SDL_strtoull(pVal->pszValue, 0, 0));
    if (pVal->eType == MOD_JSON_NUMBER) {
        const double f = pVal->fValue;
        if (SDL_isnan(f) || SDL_isinf(f) || f < 0.0)
            return lDefault;
        if (f >= 18446744073709551616.0)
            return ~static_cast<uint64>(0);
        return static_cast<uint64>(f);
    }
    return lDefault;
}

static int64 JsonReadI64(const SModJson *pObj, const char *pszKey, int64 lDefault)
{
    const SModJson *pVal = ModJsonGet(pObj, pszKey);
    if (!pVal)
        return lDefault;
    if (pVal->eType == MOD_JSON_STRING && pVal->pszValue)
        return static_cast<int64>(SDL_strtoll(pVal->pszValue, 0, 0));
    if (pVal->eType == MOD_JSON_NUMBER) {
        const double f = pVal->fValue;
        if (SDL_isnan(f) || SDL_isinf(f))
            return lDefault;
        if (f < -9223372036854775808.0)
            return static_cast<int64>(static_cast<uint64>(1) << 63);
        if (f >= 9223372036854775808.0)
            return static_cast<int64>((~static_cast<uint64>(0)) >> 1);
        return static_cast<int64>(f);
    }
    return lDefault;
}

uint32 JsonReadU32(const SModJson *pObj, const char *pszKey, uint32 lDefault)
{
    const SModJson *pVal = ModJsonGet(pObj, pszKey);
    if (!pVal)
        return lDefault;
    if (pVal->eType == MOD_JSON_NUMBER) {
        const double f = pVal->fValue;
        if (SDL_isnan(f) || SDL_isinf(f))
            return lDefault;
        if (f < 0.0)
            return 0;
        if (f > 4294967295.0)
            return 0xffffffffu;
        return static_cast<uint32>(f);
    }
    if (pVal->eType == MOD_JSON_STRING && pVal->pszValue)
        return static_cast<uint32>(SDL_strtoul(pVal->pszValue, 0, 0));
    return lDefault;
}

int32 JsonReadI32(const SModJson *pObj, const char *pszKey, int32 lDefault)
{
    const SModJson *pVal = ModJsonGet(pObj, pszKey);
    if (!pVal)
        return lDefault;
    if (pVal->eType == MOD_JSON_NUMBER)
        return JsonNumberToI32(pVal, lDefault);
    if (pVal->eType == MOD_JSON_STRING && pVal->pszValue)
        return static_cast<int32>(SDL_strtol(pVal->pszValue, 0, 0));
    return lDefault;
}

// --- sStatStruct / sSuitcaseItem / sHeader / sProfileHeader JSON codecs ---

static bool IsStatStructZero(const sStatStruct &S)
{
    const uint8 *p = reinterpret_cast<const uint8 *>(&S);
    for (size_t i = 0; i < sizeof(S); i++) {
        if (p[i] != 0)
            return false;
    }
    return true;
}

static SModJson *StatToJson(const sStatStruct &S)
{
    SModJson *pObj = ModJsonNewObject();
    if (IsStatStructZero(S))
        return pObj;
    ModJsonObjectSet(pObj, "rating_score", ModJsonNewNumber(S.lRatingScore));
    ModJsonObjectSet(pObj, "noise_rating", ModJsonNewNumber(S.eNoise));
    ModJsonObjectSet(pObj, "violence_rating", ModJsonNewNumber(S.eViolence));
    ModJsonObjectSet(pObj, "special_rating", ModJsonNewNumber(S.eSpecial));
    ModJsonObjectSet(pObj, "noise", ModJsonNewNumber(S.lNoise));
    ModJsonObjectSet(pObj, "violence", ModJsonNewNumber(S.lViolence));
    ModJsonObjectSet(pObj, "current_level", ModJsonNewNumber(S.lCurrentLevel));
    ModJsonObjectSet(pObj, "shots_fired", ModJsonNewNumber(S.lShotsFired));
    ModJsonObjectSet(pObj, "shots_hit", ModJsonNewNumber(S.lShotsHit));
    ModJsonObjectSet(pObj, "shots_missed", ModJsonNewNumber(S.lShotsMissed));
    ModJsonObjectSet(pObj, "head_shots", ModJsonNewNumber(S.lHeadShots));
    ModJsonObjectSet(pObj, "clean_kills", ModJsonNewNumber(S.lCleanKills));
    ModJsonObjectSet(pObj, "target_clean_kills", ModJsonNewNumber(S.lTargetCleanKills));
    ModJsonObjectSet(pObj, "accident_kills", ModJsonNewNumber(S.lAccidentKills));
    ModJsonObjectSet(pObj, "alarms", ModJsonNewNumber(S.lAlarms));
    ModJsonObjectSet(pObj, "witnesses", ModJsonNewNumber(S.lWitnesses));
    ModJsonObjectSet(pObj, "enemies_killed", ModJsonNewNumber(S.lEnemiesKilled));
    ModJsonObjectSet(pObj, "enemies_sedated", ModJsonNewNumber(S.lEnemiesSedated));
    ModJsonObjectSet(pObj, "enemies_wounded", ModJsonNewNumber(S.lEnemiesWounded));
    ModJsonObjectSet(pObj, "enemies_pushed_to_death", ModJsonNewNumber(S.lEnemiesPushedToDeath));
    ModJsonObjectSet(pObj, "policemen_killed", ModJsonNewNumber(S.lPoliceMenKilled));
    ModJsonObjectSet(pObj, "policemen_wounded", ModJsonNewNumber(S.lPoliceMenWounded));
    ModJsonObjectSet(pObj, "innocents_killed", ModJsonNewNumber(S.lInnocentsKilled));
    ModJsonObjectSet(pObj, "innocents_wounded", ModJsonNewNumber(S.lInnocentsWounded));
    ModJsonObjectSet(pObj, "vips_killed", ModJsonNewNumber(S.lVIPsKilled));
    ModJsonObjectSet(pObj, "vips_wounded", ModJsonNewNumber(S.lVIPsWounded));
    ModJsonObjectSet(pObj, "targets_sniped", ModJsonNewNumber(S.lTargetsSniped));
    ModJsonObjectSet(pObj, "targets_killed", ModJsonNewNumber(S.lTargetsKilled));
    ModJsonObjectSet(pObj, "targets_wounded", ModJsonNewNumber(S.lTargetsWounded));
    ModJsonObjectSet(pObj, "fiberwire_kills", ModJsonNewNumber(S.lFiberwireKills));
    ModJsonObjectSet(pObj, "close_combat_kills", ModJsonNewNumber(S.lCloseCombatKills));
    ModJsonObjectSet(pObj, "preferred_weapon", ModJsonNewNumber(static_cast<int32>(S.ePreferredWeapon)));
    ModJsonObjectSet(pObj, "preferred_weapon_kills", ModJsonNewNumber(S.lPreferredWeaponKills));
    ModJsonObjectSet(pObj, "noisy_shots", ModJsonNewNumber(S.lNoisyShots));
    ModJsonObjectSet(pObj, "num_saves", ModJsonNewNumber(S.lNumSaves));
    ModJsonObjectSet(pObj, "bodies_hidden", ModJsonNewNumber(S.lBodiesHidden));
    ModJsonObjectSet(pObj, "disguises_used", ModJsonNewNumber(S.lDisguisesUsed));
    ModJsonObjectSet(pObj, "impersonations", ModJsonNewNumber(S.lImpersonations));
    ModJsonObjectSet(pObj, "agency_pickups", ModJsonNewNumber(S.lAgencyPickups));
    ModJsonObjectSet(pObj, "time", ModJsonNewNumber(S.lTime));
    ModJsonObjectSet(pObj, "money", ModJsonNewNumber(S.lMoney));
    ModJsonObjectSet(pObj, "suit_left_on_level", ModJsonNewNumber(S.lSuitLeftOnLevel));
    SModJson *pKilledWith = ModJsonNewArray();
    for (int32 i = 0; i < 6; i++)
        ModJsonArrayPush(pKilledWith, ModJsonNewNumber(static_cast<int32>(S.alTargetKilledWith[i])));
    ModJsonObjectSet(pObj, "target_killed_with", pKilledWith);
    ModJsonObjectSet(pObj, "main_target_number", ModJsonNewNumber(S.lMainTargetNumber));
    ModJsonObjectSet(pObj, "targets_poisoned", ModJsonNewNumber(S.lTargetsPoisoned));
    ModJsonObjectSet(pObj, "frisk_failed", ModJsonNewNumber(S.lFriskFailed));
    ModJsonObjectSet(pObj, "ghost_failed", ModJsonNewNumber(S.bGhostFailed));
    ModJsonObjectSet(pObj, "bodies_found", ModJsonNewNumber(S.lBodiesFound));
    ModJsonObjectSet(pObj, "target_bodies_found", ModJsonNewNumber(S.lTargetBodiesFound));
    ModJsonObjectSet(pObj, "sedated_bodies_found", ModJsonNewNumber(S.lSedatedBodiesFound));
    ModJsonObjectSet(pObj, "cover_blown", ModJsonNewNumber(S.lCoverBlown));
    ModJsonObjectSet(pObj, "blood_trails_found", ModJsonNewNumber(S.lBloodTrailsFound));
    ModJsonObjectSet(pObj, "notoriety", ModJsonNewNumber(S.lNotoriety));
    ModJsonObjectSet(pObj, "total_notoriety", ModJsonNewNumber(S.lTotalNotoriety));
    ModJsonObjectSet(pObj, "caught_on_tape", ModJsonNewNumber(S.lCaughtOnTape));
    ModJsonObjectSet(pObj, "bribes_bought", ModJsonNewNumber(S.lBribesBought));
    ModJsonObjectSet(pObj, "custom_weapons_left_on_level", ModJsonNewNumber(S.lCustomWeaponsLeftOnLevel));
    ModJsonObjectSet(pObj, "custom_sniper_silenced", ModJsonNewNumber(S.lCustomSniperSilenced));
    ModJsonObjectSet(pObj, "custom_hardballer_silenced", ModJsonNewNumber(S.lCustomHardballerSilenced));
    ModJsonObjectSet(pObj, "custom_sg_silenced", ModJsonNewNumber(S.lCustomSGSilenced));
    ModJsonObjectSet(pObj, "custom_mg_silenced", ModJsonNewNumber(S.lCustomMGSilenced));
    ModJsonObjectSet(pObj, "custom_smg_silenced", ModJsonNewNumber(S.lCustomSMGSilenced));
    return pObj;
}

static void StatFromJson(const SModJson *pObj, sStatStruct &S)
{
    S = sStatStruct();
    if (!pObj || pObj->eType != MOD_JSON_OBJECT || pObj->lCount == 0)
        return;
    S.lRatingScore = JsonReadU32(pObj, "rating_score", 0);
    S.eNoise = static_cast<uint32>(SDL_clamp(JsonReadI32(pObj, "noise_rating", 0), 0, static_cast<int32>(NUM_NOISE_RATINGS) - 1));
    S.eViolence = static_cast<uint32>(SDL_clamp(JsonReadI32(pObj, "violence_rating", 0), 0, static_cast<int32>(NUM_VIOLENCE_RATINGS) - 1));
    S.eSpecial = static_cast<uint32>(SDL_clamp(JsonReadI32(pObj, "special_rating", 0), 0, static_cast<int32>(NUM_SPECIAL_RATINGS) - 1));
    S.lNoise = JsonReadU32(pObj, "noise", 0);
    S.lViolence = JsonReadU32(pObj, "violence", 0);
    S.lCurrentLevel = static_cast<uint32>(SDL_clamp(JsonReadI32(pObj, "current_level", 0), 0, static_cast<int32>(CAMPAIGN_LEVEL_COUNT) - 1));
    S.lShotsFired = JsonReadU32(pObj, "shots_fired", 0);
    S.lShotsHit = JsonReadU32(pObj, "shots_hit", 0);
    S.lShotsMissed = JsonReadU32(pObj, "shots_missed", 0);
    S.lHeadShots = JsonReadU32(pObj, "head_shots", 0);
    S.lCleanKills = JsonReadU32(pObj, "clean_kills", 0);
    S.lTargetCleanKills = JsonReadU32(pObj, "target_clean_kills", 0);
    S.lAccidentKills = JsonReadU32(pObj, "accident_kills", 0);
    S.lAlarms = JsonReadU32(pObj, "alarms", 0);
    S.lWitnesses = JsonReadU32(pObj, "witnesses", 0);
    S.lEnemiesKilled = JsonReadU32(pObj, "enemies_killed", 0);
    S.lEnemiesSedated = JsonReadU32(pObj, "enemies_sedated", 0);
    S.lEnemiesWounded = JsonReadU32(pObj, "enemies_wounded", 0);
    S.lEnemiesPushedToDeath = JsonReadU32(pObj, "enemies_pushed_to_death", 0);
    S.lPoliceMenKilled = JsonReadU32(pObj, "policemen_killed", 0);
    S.lPoliceMenWounded = JsonReadU32(pObj, "policemen_wounded", 0);
    S.lInnocentsKilled = JsonReadU32(pObj, "innocents_killed", 0);
    S.lInnocentsWounded = JsonReadU32(pObj, "innocents_wounded", 0);
    S.lVIPsKilled = JsonReadU32(pObj, "vips_killed", 0);
    S.lVIPsWounded = JsonReadU32(pObj, "vips_wounded", 0);
    S.lTargetsSniped = JsonReadU32(pObj, "targets_sniped", 0);
    S.lTargetsKilled = JsonReadU32(pObj, "targets_killed", 0);
    S.lTargetsWounded = JsonReadU32(pObj, "targets_wounded", 0);
    S.lFiberwireKills = JsonReadU32(pObj, "fiberwire_kills", 0);
    S.lCloseCombatKills = JsonReadU32(pObj, "close_combat_kills", 0);
    S.ePreferredWeapon = static_cast<EHM3ItemType>(SDL_clamp(JsonReadI32(pObj, "preferred_weapon", 0), 0, static_cast<int32>(eHM3NumItems) - 1));
    S.lPreferredWeaponKills = JsonReadU32(pObj, "preferred_weapon_kills", 0);
    S.lNoisyShots = JsonReadU32(pObj, "noisy_shots", 0);
    S.lNumSaves = JsonReadU32(pObj, "num_saves", 0);
    S.lBodiesHidden = JsonReadU32(pObj, "bodies_hidden", 0);
    S.lDisguisesUsed = JsonReadU32(pObj, "disguises_used", 0);
    S.lImpersonations = JsonReadU32(pObj, "impersonations", 0);
    S.lAgencyPickups = JsonReadU32(pObj, "agency_pickups", 0);
    S.lTime = JsonReadU32(pObj, "time", 0);
    S.lMoney = JsonReadU32(pObj, "money", 0);
    S.lSuitLeftOnLevel = JsonReadU32(pObj, "suit_left_on_level", 0);
    const SModJson *pKilledWith = ModJsonGet(pObj, "target_killed_with");
    if (pKilledWith && pKilledWith->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pKilledWith->lCount && i < 6; i++) {
            if (pKilledWith->ppItems[i] && pKilledWith->ppItems[i]->eType == MOD_JSON_NUMBER)
                S.alTargetKilledWith[i] = static_cast<EHM3ItemType>(
                    SDL_clamp(JsonNumberToI32(pKilledWith->ppItems[i], 0), 0, static_cast<int32>(eHM3NumItems) - 1));
        }
    }
    S.lMainTargetNumber = JsonReadU32(pObj, "main_target_number", 0);
    S.lTargetsPoisoned = JsonReadU32(pObj, "targets_poisoned", 0);
    S.lFriskFailed = JsonReadU32(pObj, "frisk_failed", 0);
    S.bGhostFailed = JsonReadU32(pObj, "ghost_failed", 0);
    S.lBodiesFound = JsonReadU32(pObj, "bodies_found", 0);
    S.lTargetBodiesFound = JsonReadU32(pObj, "target_bodies_found", 0);
    S.lSedatedBodiesFound = JsonReadU32(pObj, "sedated_bodies_found", 0);
    S.lCoverBlown = JsonReadU32(pObj, "cover_blown", 0);
    S.lBloodTrailsFound = JsonReadU32(pObj, "blood_trails_found", 0);
    S.lNotoriety = JsonReadU32(pObj, "notoriety", 0);
    S.lTotalNotoriety = JsonReadU32(pObj, "total_notoriety", 0);
    S.lCaughtOnTape = JsonReadU32(pObj, "caught_on_tape", 0);
    S.lBribesBought = JsonReadU32(pObj, "bribes_bought", 0);
    S.lCustomWeaponsLeftOnLevel = JsonReadU32(pObj, "custom_weapons_left_on_level", 0);
    S.lCustomSniperSilenced = JsonReadU32(pObj, "custom_sniper_silenced", 0);
    S.lCustomHardballerSilenced = JsonReadU32(pObj, "custom_hardballer_silenced", 0);
    S.lCustomSGSilenced = JsonReadU32(pObj, "custom_sg_silenced", 0);
    S.lCustomMGSilenced = JsonReadU32(pObj, "custom_mg_silenced", 0);
    S.lCustomSMGSilenced = JsonReadU32(pObj, "custom_smg_silenced", 0);
}

static SModJson *DifficultyHeaderToJson(const sHeader &H, int32 lDiffIndex)
{
    SModJson *pObj = ModJsonNewObject();
    ModJsonObjectSet(pObj, "difficulty", ModJsonNewString(s_apszDifficultyNames[SDL_clamp(lDiffIndex, 0, OBM_DIFFICULTY_COUNT - 1)]));
    ModJsonObjectSet(pObj, "time", JsonNewI64Dec(H.lTime));
    ModJsonObjectSet(pObj, "completed_levels_flags", ModJsonNewNumber(H.lCompletedLevelsFlags));
    ModJsonObjectSet(pObj, "unlocked_levels_flags", ModJsonNewNumber(H.lUnlockedLevelsFlags));
    SModJson *pIntels = ModJsonNewArray();
    for (int32 i = 0; i < CAMPAIGN_LEVEL_COUNT; i++)
        ModJsonArrayPush(pIntels, ModJsonNewNumber(H.lBoughtIntels[i]));
    ModJsonObjectSet(pObj, "bought_intels", pIntels);
    ModJsonObjectSet(pObj, "ingame_save", ModJsonNewBool(H.bIngameSave));
    ModJsonObjectSet(pObj, "enable_level_menu", ModJsonNewBool(H.bEnableLevelMenu));
    ModJsonObjectSet(pObj, "last_completed_level", ModJsonNewNumber(H.lLastCompletedLevel));
    ModJsonObjectSet(pObj, "current_level", ModJsonNewNumber(H.lCurrentLevel));
    ModJsonObjectSet(pObj, "num_stats", ModJsonNewNumber(H.lNumStats));
    ModJsonObjectSet(pObj, "num_suitcase_items", ModJsonNewNumber(H.lNumSuitcaseItems));
    ModJsonObjectSet(pObj, "num_available_items", ModJsonNewNumber(H.lNumAvailableItems));
    ModJsonObjectSet(pObj, "money", ModJsonNewNumber(H.lMoney));
    ModJsonObjectSet(pObj, "notoriety", ModJsonNewNumber(H.lNotoriety));
    ModJsonObjectSet(pObj, "next_scene_name_type", ModJsonNewNumber(static_cast<int32>(H.nextSceneNameType)));
    ModJsonObjectSet(pObj, "current_level_completed_before", ModJsonNewBool(H.m_bCurrentLevelCompletedBefore));

    SModJson *pStats = ModJsonNewArray();
    for (int32 i = 0; i < CAMPAIGN_LEVEL_COUNT; i++)
        ModJsonArrayPush(pStats, StatToJson(H.aStats[i]));
    ModJsonObjectSet(pObj, "stats", pStats);
    ModJsonObjectSet(pObj, "last_completed_level_stats", StatToJson(H.m_lastCompletedLevelStats));

    SModJson *pItems = ModJsonNewArray();
    const int32 lItemCount = SDL_clamp(H.lNumAvailableItems, 0, static_cast<int32>(OBM_AVAILABLE_ITEMS_MAX));
    for (int32 i = 0; i < lItemCount; i++) {
        const sSuitcaseItem &It = H.aAvailableItems[i];
        SModJson *pItem = ModJsonNewObject();
        ModJsonObjectSet(pItem, "item_type", ModJsonNewNumber(static_cast<int32>(It.ItemType)));
        ModJsonObjectSet(pItem, "num_ammo", ModJsonNewNumber(It.lNumAmmo));
        ModJsonObjectSet(pItem, "upgrade_mask", JsonNewU64Hex(It.lUpgradeMask));
        ModJsonObjectSet(pItem, "upgrades_available", JsonNewU64Hex(It.lUpgradesAvailable));
        ModJsonObjectSet(pItem, "in_suitcase", ModJsonNewBool(It.bInSuitcase));
        ModJsonArrayPush(pItems, pItem);
    }
    ModJsonObjectSet(pObj, "available_items", pItems);
    return pObj;
}

static void DifficultyHeaderFromJson(const SModJson *pObj, sHeader &H)
{
    H = sHeader();
    if (!pObj || pObj->eType != MOD_JSON_OBJECT)
        return;
    H.lTime = JsonReadI64(pObj, "time", 0);
    H.lCompletedLevelsFlags = JsonReadI32(pObj, "completed_levels_flags", 0);
    H.lUnlockedLevelsFlags = JsonReadI32(pObj, "unlocked_levels_flags", 0);
    const SModJson *pIntels = ModJsonGet(pObj, "bought_intels");
    if (pIntels && pIntels->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pIntels->lCount && i < static_cast<uint32>(CAMPAIGN_LEVEL_COUNT); i++) {
            if (pIntels->ppItems[i] && pIntels->ppItems[i]->eType == MOD_JSON_NUMBER)
                H.lBoughtIntels[i] = static_cast<int8>(SDL_clamp(JsonNumberToI32(pIntels->ppItems[i], 0), -128, 127));
        }
    }
    H.bIngameSave = ModJsonBool(pObj, "ingame_save", false);
    H.bEnableLevelMenu = ModJsonBool(pObj, "enable_level_menu", false);
    H.lLastCompletedLevel = SDL_clamp(JsonReadI32(pObj, "last_completed_level", 0), -1, static_cast<int32>(CAMPAIGN_LEVEL_COUNT) - 1);
    H.lCurrentLevel = SDL_clamp(JsonReadI32(pObj, "current_level", 0), 0, static_cast<int32>(CAMPAIGN_LEVEL_COUNT) - 1);
    H.lNumStats = SDL_clamp(JsonReadI32(pObj, "num_stats", 0), 0, static_cast<int32>(CAMPAIGN_LEVEL_COUNT));
    H.lNumSuitcaseItems = SDL_clamp(JsonReadI32(pObj, "num_suitcase_items", 0), 0, static_cast<int32>(OBM_AVAILABLE_ITEMS_MAX));
    H.lNumAvailableItems = SDL_clamp(JsonReadI32(pObj, "num_available_items", 0), 0, static_cast<int32>(OBM_AVAILABLE_ITEMS_MAX));
    H.lMoney = JsonReadU32(pObj, "money", 0);
    H.lNotoriety = JsonReadU32(pObj, "notoriety", 0);
    H.nextSceneNameType = static_cast<ELevelNameType>(
        SDL_clamp(JsonReadI32(pObj, "next_scene_name_type", 0), static_cast<int32>(NAME), static_cast<int32>(M00_SAVE_AND_CONTINUE)));
    H.m_bCurrentLevelCompletedBefore = ModJsonBool(pObj, "current_level_completed_before", false);

    const SModJson *pStats = ModJsonGet(pObj, "stats");
    if (pStats && pStats->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pStats->lCount && i < static_cast<uint32>(CAMPAIGN_LEVEL_COUNT); i++)
            StatFromJson(pStats->ppItems[i], H.aStats[i]);
    }
    StatFromJson(ModJsonGet(pObj, "last_completed_level_stats"), H.m_lastCompletedLevelStats);

    const SModJson *pItems = ModJsonGet(pObj, "available_items");
    if (pItems && pItems->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pItems->lCount && i < static_cast<uint32>(OBM_AVAILABLE_ITEMS_MAX); i++) {
            const SModJson *pItem = pItems->ppItems[i];
            if (!pItem || pItem->eType != MOD_JSON_OBJECT)
                continue;
            sSuitcaseItem &It = H.aAvailableItems[i];
            It.ItemType = static_cast<EHM3ItemType>(SDL_clamp(JsonReadI32(pItem, "item_type", 0), 0, static_cast<int32>(eHM3NumItems) - 1));
            It.lNumAmmo = JsonReadI32(pItem, "num_ammo", 0);
            It.lUpgradeMask = JsonReadU64(pItem, "upgrade_mask", 0);
            It.lUpgradesAvailable = JsonReadU64(pItem, "upgrades_available", 0);
            It.bInSuitcase = ModJsonBool(pItem, "in_suitcase", false);
        }
    }
}

// bSettings: the button configuration and the options too. A profile written
// without them (an imported one) keeps the settings in effect when it is
// loaded (KeepOrLoadOptions).
void WriteProfileHeaderFields(SModJson *pRoot, const sProfileHeader &P, bool bSettings)
{
    // Keep a standalone save readable without inventing campaign progress.
    if (!P.sProfileName[0]) {
        if (!HasProfileHeader(pRoot))
            ModJsonObjectSet(pRoot, "profile_name", ModJsonNewString(STANDALONE_PROFILE));
        return;
    }
    ModJsonObjectSet(pRoot, "schema_version", ModJsonNewNumber(OBM_PROFILE_SCHEMA_VERSION));
    ModJsonObjectSet(pRoot, "profile_name", ModJsonNewString(P.sProfileName));
    ModJsonObjectSet(pRoot, "difficulty", ModJsonNewNumber(P.lDifficulty));
    ModJsonObjectSet(pRoot, "difficulty_name", ModJsonNewString(s_apszDifficultyNames[SDL_clamp(P.lDifficulty, 0, OBM_DIFFICULTY_COUNT - 1)]));
    ModJsonObjectSet(pRoot, "training_completed", ModJsonNewBool(P.bTrainingCompleted));
    ModJsonObjectSet(pRoot, "next_scene_hideout", ModJsonNewBool(P.bNextSceneHideout));
    ModJsonObjectSet(pRoot, "latest_savegame", ModJsonNewString(P.sLatestSavegame));

    SModJson *pDiffs = ModJsonNewArray();
    for (int32 i = 0; i < OBM_DIFFICULTY_COUNT; i++)
        ModJsonArrayPush(pDiffs, DifficultyHeaderToJson(P.aHeaders[i], i));
    ModJsonObjectSet(pRoot, "difficulties", pDiffs);
    if (!bSettings)
        return;

    SModJson *pButtons = ModJsonNewArray();
    for (int32 i = 0; i < OBM_BUTTON_CONFIG_COUNT; i++) {
        SModJson *pBtn = ModJsonNewObject();
        ModJsonObjectSet(pBtn, "device", ModJsonNewNumber(P.aButtonConfigInfo[i].iDevice));
        ModJsonObjectSet(pBtn, "control_id", ModJsonNewNumber(P.aButtonConfigInfo[i].iControlid));
        ModJsonArrayPush(pButtons, pBtn);
    }
    ModJsonObjectSet(pRoot, "button_config", pButtons);

    SModJson *pOptions = ModJsonNewArray();
    for (int32 i = 0; i < OBM_OPTIONS_COUNT; i++)
        ModJsonArrayPush(pOptions, ModJsonNewNumber(P.m_aiOptions[i]));
    ModJsonObjectSet(pRoot, "options", pOptions);
}

bool IsProfileSchemaTooNew(const SModJson *pRoot, int32 *plVersion)
{
    const SModJson *pVersion = ModJsonGet(pRoot, "schema_version");
    if (!pVersion || pVersion->eType != MOD_JSON_NUMBER || SDL_isnan(pVersion->fValue) || SDL_isinf(pVersion->fValue))
        return false;
    if (pVersion->fValue > static_cast<double>(OBM_PROFILE_SCHEMA_VERSION)) {
        if (plVersion)
            *plVersion = pVersion->fValue > 2147483647.0 ? 2147483647 : static_cast<int32>(pVersion->fValue);
        return true;
    }
    if (plVersion)
        *plVersion = static_cast<int32>(pVersion->fValue);
    return false;
}

bool HasProfileHeader(const SModJson *root)
{
    return root && root->eType == MOD_JSON_OBJECT && ModJsonString(root, "profile_name", "")[0];
}

bool ReadProfileHeaderFields(const SModJson *pRoot, sProfileHeader &P)
{
    if (!HasProfileHeader(pRoot))
        return false;
    const char *pszName = ModJsonString(pRoot, "profile_name", "");
    int32 lSchemaVersion = 0;
    if (IsProfileSchemaTooNew(pRoot, &lSchemaVersion)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
            "save: profile \"%s\" schema_version %d is newer than supported version %d; loading known fields read-only",
            pszName, lSchemaVersion, OBM_PROFILE_SCHEMA_VERSION);
    }
    P = sProfileHeader();
    for (int32 i = 0; i < OBM_BUTTON_CONFIG_COUNT; i++) {
        P.aButtonConfigInfo[i].iDevice = -1;
        P.aButtonConfigInfo[i].iControlid = -1;
    }
    SDL_strlcpy(P.sProfileName, pszName, sizeof(P.sProfileName));
    P.lDifficulty = SDL_clamp(JsonReadI32(pRoot, "difficulty", 0), 0, OBM_DIFFICULTY_COUNT - 1);
    P.bTrainingCompleted = ModJsonBool(pRoot, "training_completed", false);
    P.bNextSceneHideout = ModJsonBool(pRoot, "next_scene_hideout", false);
    SDL_strlcpy(P.sLatestSavegame, ModJsonString(pRoot, "latest_savegame", ""), sizeof(P.sLatestSavegame));

    const SModJson *pDiffs = ModJsonGet(pRoot, "difficulties");
    if (pDiffs && pDiffs->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pDiffs->lCount && i < static_cast<uint32>(OBM_DIFFICULTY_COUNT); i++)
            DifficultyHeaderFromJson(pDiffs->ppItems[i], P.aHeaders[i]);
    }

    const SModJson *pButtons = ModJsonGet(pRoot, "button_config");
    if (pButtons && pButtons->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pButtons->lCount && i < static_cast<uint32>(OBM_BUTTON_CONFIG_COUNT); i++) {
            const SModJson *pBtn = pButtons->ppItems[i];
            if (pBtn && pBtn->eType == MOD_JSON_OBJECT) {
                P.aButtonConfigInfo[i].iDevice = JsonReadI32(pBtn, "device", -1);
                P.aButtonConfigInfo[i].iControlid = JsonReadI32(pBtn, "control_id", -1);
            }
        }
        // Self-heal profiles written when missing button_config defaulted to
        // {0, 0} instead of {-1, -1}, which mapped every action to device 0
        // control 0 (L2 / M).
        bool bAllZero = pButtons->lCount >= static_cast<uint32>(OBM_BUTTON_CONFIG_COUNT);
        for (int32 i = 0; bAllZero && i < OBM_BUTTON_CONFIG_COUNT; i++) {
            if (P.aButtonConfigInfo[i].iDevice != 0 || P.aButtonConfigInfo[i].iControlid != 0)
                bAllZero = false;
        }
        if (bAllZero) {
            for (int32 i = 0; i < OBM_BUTTON_CONFIG_COUNT; i++) {
                P.aButtonConfigInfo[i].iDevice = -1;
                P.aButtonConfigInfo[i].iControlid = -1;
            }
        }
    }

    const SModJson *pOptions = ModJsonGet(pRoot, "options");
    if (pOptions && pOptions->eType == MOD_JSON_ARRAY) {
        for (uint32 i = 0; i < pOptions->lCount && i < static_cast<uint32>(OBM_OPTIONS_COUNT); i++) {
            if (pOptions->ppItems[i] && pOptions->ppItems[i]->eType == MOD_JSON_NUMBER)
                P.m_aiOptions[i] = JsonNumberToI32(pOptions->ppItems[i], 0);
        }
    }
    return true;
}

} // namespace SaveStorage
