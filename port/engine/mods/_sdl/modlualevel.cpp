// Level metadata, rating display and difficulty overrides.
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modhooks.h"
#include "engine/mods/_sdl/modworld.h"
#include "hitman3/hitman3/_sdl/reprisaloptionssdl.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"

static int LuaRatingLive(lua_State *L)
{
    ZHM3GameData *pGame = HM3Game();
    if (!pGame || !pGame->GetLevelControl()) {
        lua_pushnil(L);
        return 1;
    }
    char szRating[64] = "";
    bool bSuitLost = false;
    bool bValid = DebugUiMissionRating(szRating, sizeof(szRating), &bSuitLost);
    sStatStruct Stats;
    PortLiveRatingStats(pGame->GetLevelControl(), Stats);
    SRatingReasonSDL aReasons[RATING_REASON_MAX];
    int32 lReasons = DebugUiRatingReasons(aReasons, RATING_REASON_MAX);
    lua_createtable(L, 0, 32);
    lua_pushstring(L, bValid ? szRating : "N/A");
    lua_setfield(L, -2, "rating");
    lua_pushboolean(L, bSuitLost ? 1 : 0);
    lua_setfield(L, -2, "suit_lost");
    lua_pushboolean(L, (bValid && lReasons == 0 && SDL_strcasecmp(szRating, "SILENT ASSASSIN") == 0) ? 1 : 0);
    lua_setfield(L, -2, "silent_assassin");
    lua_pushinteger(L, Stats.lWitnesses);
    lua_setfield(L, -2, "witnesses");
    lua_pushinteger(L, Stats.lBodiesFound);
    lua_setfield(L, -2, "bodies_found");
    lua_pushinteger(L, Stats.lTargetBodiesFound);
    lua_setfield(L, -2, "target_bodies_found");
    lua_pushinteger(L, Stats.lSedatedBodiesFound);
    lua_setfield(L, -2, "sedated_bodies_found");
    lua_pushinteger(L, Stats.lCaughtOnTape);
    lua_setfield(L, -2, "caught_on_tape");
    lua_pushinteger(L, Stats.lCoverBlown);
    lua_setfield(L, -2, "cover_blown");
    lua_pushinteger(L, Stats.lAlarms);
    lua_setfield(L, -2, "alarms");
    lua_pushinteger(L, Stats.lInnocentsKilled);
    lua_setfield(L, -2, "innocents_killed");
    lua_pushinteger(L, Stats.lEnemiesKilled);
    lua_setfield(L, -2, "enemies_killed");
    lua_pushinteger(L, Stats.lPoliceMenKilled);
    lua_setfield(L, -2, "police_killed");
    lua_pushinteger(L, Stats.lTargetsKilled);
    lua_setfield(L, -2, "targets_killed");
    lua_pushinteger(L, Stats.lAccidentKills);
    lua_setfield(L, -2, "accident_kills");
    lua_pushinteger(L, Stats.lFiberwireKills);
    lua_setfield(L, -2, "fiberwire_kills");
    lua_pushinteger(L, Stats.lShotsFired);
    lua_setfield(L, -2, "shots_fired");
    lua_pushinteger(L, Stats.lDisguisesUsed);
    lua_setfield(L, -2, "disguises_used");
    lua_pushinteger(L, Stats.lNotoriety);
    lua_setfield(L, -2, "notoriety");
    lua_pushinteger(L, Stats.lEnemiesWounded);
    lua_setfield(L, -2, "enemies_wounded");
    lua_pushinteger(L, Stats.lEnemiesSedated);
    lua_setfield(L, -2, "enemies_sedated");
    lua_pushinteger(L, Stats.lPoliceMenWounded);
    lua_setfield(L, -2, "police_wounded");
    lua_pushinteger(L, Stats.lInnocentsWounded);
    lua_setfield(L, -2, "innocents_wounded");
    lua_pushinteger(L, Stats.lTargetsWounded);
    lua_setfield(L, -2, "targets_wounded");
    lua_pushinteger(L, Stats.lFriskFailed);
    lua_setfield(L, -2, "frisk_failed");
    lua_pushinteger(L, Stats.lCustomWeaponsLeftOnLevel);
    lua_setfield(L, -2, "items_left");
    lua_pushboolean(L, Stats.lSuitLeftOnLevel ? 1 : 0);
    lua_setfield(L, -2, "suit_left");
    lua_pushinteger(L, Stats.lHeadShots);
    lua_setfield(L, -2, "headshots");
    lua_pushinteger(L, Stats.lBodiesHidden);
    lua_setfield(L, -2, "bodies_hidden");
    lua_createtable(L, lReasons, 0);
    for (int32 i = 0; i < lReasons; i++) {
        lua_createtable(L, 0, 2);
        lua_pushstring(L, aReasons[i].pszName);
        lua_setfield(L, -2, "name");
        lua_pushinteger(L, aReasons[i].lCount);
        lua_setfield(L, -2, "count");
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "reasons");
    return 1;
}

// obm.rating.display(): the built-in rating mod's settings
// (port/builtin_mods/rating), whether the live rating shows and its details,
// so a HUD mod that draws the rating itself follows them.
static int LuaRatingDisplay(lua_State *L)
{
    const SModSettingDef *pShow = ModManagerFindSetting("openblood.rating", "show");
    const SModSettingDef *pDetails = ModManagerFindSetting("openblood.rating", "details");
    const bool bShow = pShow && pShow->bValueBool;
    lua_pushboolean(L, bShow ? 1 : 0);
    lua_pushboolean(L, bShow && pDetails && pDetails->bValueBool ? 1 : 0);
    return 2;
}

// --- Custom Levels & JSON Loading ---

static int LuaLevelActive(lua_State *L)
{
    const SModLevelDef *pLvl = ModManagerActiveCustomLevel();
    if (pLvl)
        lua_pushstring(L, pLvl->szId);
    else
        lua_pushnil(L);
    return 1;
}

static int LuaLevelInfo(lua_State *L)
{
    const SModLevelDef *pLvl = ModManagerActiveCustomLevel();
    if (!pLvl) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 6);
    lua_pushstring(L, pLvl->szId);
    lua_setfield(L, -2, "id");
    lua_pushstring(L, pLvl->szMission);
    lua_setfield(L, -2, "mission");
    lua_pushstring(L, pLvl->szTitle);
    lua_setfield(L, -2, "title");
    if (pLvl->szWorld[0]) {
        lua_pushstring(L, pLvl->szWorld);
        lua_setfield(L, -2, "world");
    } else {
        lua_pushstring(L, pLvl->szBaseScene);
        lua_setfield(L, -2, "base_scene");
    }
    lua_pushstring(L, pLvl->szBriefing);
    lua_setfield(L, -2, "briefing");
    lua_pushstring(L, pLvl->szModId);
    lua_setfield(L, -2, "mod_id");
    return 1;
}

static int LuaLevelLoadJson(lua_State *L)
{
    const char *pszRel = luaL_checkstring(L, 1);
    size_t lSize = 0;
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    void *pData = 0;
    if (level && level->szWorld[0]) {
        const SModInfo *mod = ModLuaFindActiveMod(level->szModId);
        char path[512];
        if (mod && mod->pPackage && ModPackageNormalizePath(pszRel, path, sizeof(path)))
            pData = ModPackageReadFile(mod->pPackage, path, &lSize);
    } else {
        pData = ModVfsReadFile(pszRel, &lSize);
    }
    if (!pData) {
        lua_pushnil(L);
        return 1;
    }
    SModJson *pJson = ModJsonParse(static_cast<const char *>(pData), lSize);
    SDL_free(pData);
    if (!pJson) {
        lua_pushnil(L);
        return 1;
    }
    PushJsonToLua(L, pJson);
    ModJsonFree(pJson);
    return 1;
}

// --- Difficulty / AI Rebalance API ---

static int LuaDifficultyGet(lua_State *L)
{
    ZHM3GameData *pGame = HM3Game();
    if (!pGame || !pGame->GetLevelLinking()) {
        lua_pushnil(L);
        return 1;
    }
    int32 lDiff = pGame->GetLevelLinking()->GetDifficulty();
    sDifficultySettings S = pGame->GetDifficultySettings();
    lua_createtable(L, 0, 24);
    lua_pushinteger(L, lDiff);
    lua_setfield(L, -2, "level");
    lua_pushnumber(L, S.fstanddowntime);
    lua_setfield(L, -2, "stand_down_time");
    lua_pushnumber(L, S.fseethroughdisguisedistance);
    lua_setfield(L, -2, "see_through_disguise_distance");
    lua_pushnumber(L, S.fseethroughdisguisespeed);
    lua_setfield(L, -2, "see_through_disguise_speed");
    lua_pushnumber(L, S.frunsuspiciousrange);
    lua_setfield(L, -2, "run_suspicious_range");
    lua_pushnumber(L, S.faccuracymodifier);
    lua_setfield(L, -2, "accuracy_modifier");
    lua_pushnumber(L, S.frofmultiplier);
    lua_setfield(L, -2, "rof_multiplier");
    lua_pushnumber(L, S.faimspeed);
    lua_setfield(L, -2, "aim_speed");
    lua_pushnumber(L, S.fshothearingrange);
    lua_setfield(L, -2, "shot_hearing_range");
    lua_pushnumber(L, S.fscreamhearingrange);
    lua_setfield(L, -2, "scream_hearing_range");
    lua_pushnumber(L, S.fcheckfootstepsbehindrange);
    lua_setfield(L, -2, "footsteps_behind_range");
    lua_pushnumber(L, S.factorrelaxedvisionrange);
    lua_setfield(L, -2, "relaxed_vision_range");
    lua_pushnumber(L, S.factorrelaxedfov);
    lua_setfield(L, -2, "relaxed_fov");
    lua_pushnumber(L, S.factoralertvisionrange);
    lua_setfield(L, -2, "alert_vision_range");
    lua_pushnumber(L, S.factoralertfov);
    lua_setfield(L, -2, "alert_fov");
    lua_pushnumber(L, S.flockpicktimemultiplier);
    lua_setfield(L, -2, "lockpick_time_multiplier");
    lua_pushinteger(L, S.ihitmanhitpoints);
    lua_setfield(L, -2, "hitman_hp");
    lua_pushinteger(L, S.iguardhitpoints);
    lua_setfield(L, -2, "guard_hp");
    lua_pushinteger(L, S.icivilianhitpoints);
    lua_setfield(L, -2, "civilian_hp");
    lua_pushinteger(L, S.itargethitpoints);
    lua_setfield(L, -2, "target_hp");
    lua_pushboolean(L, S.bheadshotsagainsthitman != 0 ? 1 : 0);
    lua_setfield(L, -2, "headshots_against_hitman");
    lua_pushnumber(L, S.fmoneymultiplier);
    lua_setfield(L, -2, "money_multiplier");
    return 1;
}

static void ReadDiffFloat(lua_State *L, const char *pszKey, int32 lSlot, SDifficultyOverride *pOut, float *pDst)
{
    lua_Number fValue = 0.0;
    if (ModReadNumberField(L, 1, pszKey, &fValue) && ModIsFinite(fValue)) {
        *pDst = static_cast<float>(fValue);
        pOut->bHas[lSlot] = true;
    }
}

static void ReadDiffInt(lua_State *L, const char *pszKey, int32 lSlot, SDifficultyOverride *pOut, int *pDst)
{
    // A number with a fraction (100.5) is floored, where lua_tointeger gave 0;
    // the value is kept in the int range.
    lua_Number fValue = 0.0;
    if (ModReadNumberField(L, 1, pszKey, &fValue) && ModIsFinite(fValue)) {
        *pDst = static_cast<int>(SDL_clamp(SDL_floor(fValue), -2147483648.0, 2147483647.0));
        pOut->bHas[lSlot] = true;
    }
}

static void ReadDiffBool(lua_State *L, const char *pszKey, int32 lSlot, SDifficultyOverride *pOut, unsigned char *pDst)
{
    lua_getfield(L, 1, pszKey);
    if (lua_isboolean(L, -1)) {
        *pDst = lua_toboolean(L, -1) ? 1 : 0;
        pOut->bHas[lSlot] = true;
    }
    lua_pop(L, 1);
}

// Copies the fields of Src that pbHas marks (in obm.difficulty.set's slot
// order) into pDst.
static void CopyDifficultyFields(sDifficultySettings *pDst, const sDifficultySettings &Src, const bool *pbHas)
{
    if (pbHas[0])
        pDst->fstanddowntime = Src.fstanddowntime;
    if (pbHas[1])
        pDst->fseethroughdisguisedistance = Src.fseethroughdisguisedistance;
    if (pbHas[2])
        pDst->fseethroughdisguisespeed = Src.fseethroughdisguisespeed;
    if (pbHas[3])
        pDst->frunsuspiciousrange = Src.frunsuspiciousrange;
    if (pbHas[4])
        pDst->faccuracymodifier = Src.faccuracymodifier;
    if (pbHas[5])
        pDst->frofmultiplier = Src.frofmultiplier;
    if (pbHas[6])
        pDst->faimspeed = Src.faimspeed;
    if (pbHas[7])
        pDst->fshothearingrange = Src.fshothearingrange;
    if (pbHas[8])
        pDst->fscreamhearingrange = Src.fscreamhearingrange;
    if (pbHas[9])
        pDst->fcheckfootstepsbehindrange = Src.fcheckfootstepsbehindrange;
    if (pbHas[10])
        pDst->factorrelaxedvisionrange = Src.factorrelaxedvisionrange;
    if (pbHas[11])
        pDst->factorrelaxedfov = Src.factorrelaxedfov;
    if (pbHas[12])
        pDst->factoralertvisionrange = Src.factoralertvisionrange;
    if (pbHas[13])
        pDst->factoralertfov = Src.factoralertfov;
    if (pbHas[14])
        pDst->flockpicktimemultiplier = Src.flockpicktimemultiplier;
    if (pbHas[15])
        pDst->ihitmanhitpoints = Src.ihitmanhitpoints;
    if (pbHas[16])
        pDst->iguardhitpoints = Src.iguardhitpoints;
    if (pbHas[17])
        pDst->icivilianhitpoints = Src.icivilianhitpoints;
    if (pbHas[18])
        pDst->itargethitpoints = Src.itargethitpoints;
    if (pbHas[19])
        pDst->bheadshotsagainsthitman = Src.bheadshotsagainsthitman;
    if (pbHas[20])
        pDst->fmoneymultiplier = Src.fmoneymultiplier;
}

static int LuaDifficultySet(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    SDifficultyOverride Staged;
    SDL_zero(Staged);
    sDifficultySettings &V = Staged.Values;
    ReadDiffFloat(L, "stand_down_time", 0, &Staged, &V.fstanddowntime);
    ReadDiffFloat(L, "see_through_disguise_distance", 1, &Staged, &V.fseethroughdisguisedistance);
    ReadDiffFloat(L, "see_through_disguise_speed", 2, &Staged, &V.fseethroughdisguisespeed);
    ReadDiffFloat(L, "run_suspicious_range", 3, &Staged, &V.frunsuspiciousrange);
    ReadDiffFloat(L, "accuracy_modifier", 4, &Staged, &V.faccuracymodifier);
    ReadDiffFloat(L, "rof_multiplier", 5, &Staged, &V.frofmultiplier);
    ReadDiffFloat(L, "aim_speed", 6, &Staged, &V.faimspeed);
    ReadDiffFloat(L, "shot_hearing_range", 7, &Staged, &V.fshothearingrange);
    ReadDiffFloat(L, "scream_hearing_range", 8, &Staged, &V.fscreamhearingrange);
    ReadDiffFloat(L, "footsteps_behind_range", 9, &Staged, &V.fcheckfootstepsbehindrange);
    ReadDiffFloat(L, "relaxed_vision_range", 10, &Staged, &V.factorrelaxedvisionrange);
    ReadDiffFloat(L, "relaxed_fov", 11, &Staged, &V.factorrelaxedfov);
    ReadDiffFloat(L, "alert_vision_range", 12, &Staged, &V.factoralertvisionrange);
    ReadDiffFloat(L, "alert_fov", 13, &Staged, &V.factoralertfov);
    ReadDiffFloat(L, "lockpick_time_multiplier", 14, &Staged, &V.flockpicktimemultiplier);
    ReadDiffInt(L, "hitman_hp", 15, &Staged, &V.ihitmanhitpoints);
    ReadDiffInt(L, "guard_hp", 16, &Staged, &V.iguardhitpoints);
    ReadDiffInt(L, "civilian_hp", 17, &Staged, &V.icivilianhitpoints);
    ReadDiffInt(L, "target_hp", 18, &Staged, &V.itargethitpoints);
    ReadDiffBool(L, "headshots_against_hitman", 19, &Staged, &V.bheadshotsagainsthitman);
    ReadDiffFloat(L, "money_multiplier", 20, &Staged, &V.fmoneymultiplier);
    g_ModLua.Difficulty.bActive = true;
    CopyDifficultyFields(&g_ModLua.Difficulty.Values, V, Staged.bHas);
    for (int32 i = 0; i < 21; i++) {
        if (Staged.bHas[i])
            g_ModLua.Difficulty.bHas[i] = true;
    }
    return 0;
}

static int LuaDifficultyReset(lua_State *)
{
    SDL_zero(g_ModLua.Difficulty);
    return 0;
}

void PortModApplyDifficulty(sDifficultySettings *pSettings)
{
    if (!pSettings || !g_ModLua.Difficulty.bActive)
        return;
    CopyDifficultyFields(pSettings, g_ModLua.Difficulty.Values, g_ModLua.Difficulty.bHas);
}

static const luaL_Reg s_aObmRatingFunctions[] = OBM_REG_s_aObmRatingFunctions;

static const luaL_Reg s_aObmLevelFunctions[] = OBM_REG_s_aObmLevelFunctions;

static const luaL_Reg s_aObmDifficultyFunctions[] = OBM_REG_s_aObmDifficultyFunctions;

void ModLuaRegisterLevel(lua_State *L)
{
    ModLuaAddNamespace(L, "rating", s_aObmRatingFunctions);
    ModLuaAddNamespace(L, "level", s_aObmLevelFunctions);
    ModLuaAddNamespace(L, "difficulty", s_aObmDifficultyFunctions);
}
