#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modhooks.h"
#include "hitman3/gui/_sdl/quicksavesdl.h"
#include "hitman3/gui/_sdl/savesdl.h"
#include "hitman3/gui/hm3savebase.h"
#include "hitman3/gui/menu/system/hm3menuelements.h"
#include "hitman3/levelcontrol/levellinking.h"

enum {
    MOD_SAVE_MAX_ENTRIES = MOD_LUA_MAX_MODS,
    MOD_SAVE_MAX_SLOTS = 8,
    MOD_SAVE_YEAR_BASE = 1999,
    MOD_SAVE_QUICK_SLOT = -1,
    MOD_SAVE_LOAD_FRAMES = 600
};

struct SModSaveData {
    char szModId[64];
    char *pszText;
};

static SModSaveData s_aSaveData[MOD_SAVE_MAX_ENTRIES];
static uint64 s_DataSession;
static uint64 s_StagedSession;
static char s_DataProfile[OBM_PROFILE_NAME_MAX];
static char s_StagedProfile[OBM_PROFILE_NAME_MAX];
static SModJson *s_pStagedLoad;
static bool s_bLoadStaged;
static int32 s_lStagedSlot;
static int32 s_lStagedFrames;

static SModSaveData *FindSaveData(const char *pszModId)
{
    for (int32 i = 0; i < MOD_SAVE_MAX_ENTRIES; i++) {
        if (s_aSaveData[i].pszText && SDL_strcmp(s_aSaveData[i].szModId, pszModId) == 0)
            return &s_aSaveData[i];
    }
    return 0;
}

static SModSaveData *FreeSaveData()
{
    for (int32 i = 0; i < MOD_SAVE_MAX_ENTRIES; i++) {
        if (!s_aSaveData[i].pszText)
            return &s_aSaveData[i];
    }
    return 0;
}

static void ClearSaveData(SModSaveData *pEntry)
{
    SDL_free(pEntry->pszText);
    SDL_zerop(pEntry);
}

static void ClearAllSaveData()
{
    for (int32 i = 0; i < MOD_SAVE_MAX_ENTRIES; i++)
        ClearSaveData(&s_aSaveData[i]);
}

static const char *CurrentProfile()
{
    ZLevelLinking *level = g_pGameData ? GetHM3GameData()->GetLevelLinking() : nullptr;
    return level ? level->GetProfileHeader()->sProfileName : "";
}

static void FollowCampaign()
{
    if (SaveSessionId() == s_DataSession && !SDL_strcmp(CurrentProfile(), s_DataProfile))
        return;
    ClearAllSaveData();
    s_DataSession = SaveSessionId();
    SDL_strlcpy(s_DataProfile, CurrentProfile(), sizeof(s_DataProfile));
}

static size_t SaveDataTotal(const SModSaveData *pSkip)
{
    size_t lTotal = 0;
    for (int32 i = 0; i < MOD_SAVE_MAX_ENTRIES; i++) {
        if (s_aSaveData[i].pszText && &s_aSaveData[i] != pSkip)
            lTotal += SDL_strlen(s_aSaveData[i].pszText);
    }
    return lTotal;
}

static bool StoreSaveData(const char *pszModId, char *pszText)
{
    SModSaveData *pEntry = FindSaveData(pszModId);
    if (pEntry)
        ClearSaveData(pEntry);
    if (!pszText)
        return true;
    pEntry = FreeSaveData();
    if (!pEntry) {
        SDL_free(pszText);
        return false;
    }
    SDL_strlcpy(pEntry->szModId, pszModId, sizeof(pEntry->szModId));
    pEntry->pszText = pszText;
    return true;
}

static void PushSlot(lua_State *L, int32 lSlot)
{
    if (lSlot == MOD_SAVE_QUICK_SLOT)
        lua_pushstring(L, "quick");
    else
        lua_pushinteger(L, lSlot + 1);
}

bool PortModSaveDataText(char *&text)
{
    FollowCampaign();
    text = nullptr;
    SModJson *root = nullptr;
    for (const auto &entry : s_aSaveData) {
        if (!entry.pszText)
            continue;
        if (!root)
            root = ModJsonNewObject();
        auto *value = ModJsonNewString(entry.pszText);
        if (!ModJsonObjectSet(root, entry.szModId, value)) {
            ModJsonFree(value);
            ModJsonFree(root);
            return false;
        }
    }
    if (!root)
        return true;
    text = ModJsonSerialize(root, false);
    ModJsonFree(root);
    return text != nullptr;
}

void PortModOnGameLoading(int32 lSlot, SModJson *data)
{
    ModJsonFree(s_pStagedLoad);
    s_pStagedLoad = data;
    s_StagedSession = SaveSessionId();
    SDL_strlcpy(s_StagedProfile, CurrentProfile(), sizeof(s_StagedProfile));
    s_bLoadStaged = true;
    s_lStagedSlot = lSlot;
    s_lStagedFrames = 0;
}

static void ApplyStagedLoad()
{
    ClearAllSaveData();
    s_DataSession = s_StagedSession;
    SDL_strlcpy(s_DataProfile, s_StagedProfile, sizeof(s_DataProfile));
    if (s_pStagedLoad && s_pStagedLoad->eType == MOD_JSON_OBJECT) {
        for (uint32 i = 0; i < s_pStagedLoad->lCount; i++) {
            const SModJsonMember &Member = s_pStagedLoad->pMembers[i];
            if (Member.pValue && Member.pValue->eType == MOD_JSON_STRING && Member.pValue->pszValue) {
                // Transfer the parsed value without a second allocation during scene load.
                StoreSaveData(Member.pszKey, Member.pValue->pszValue);
                Member.pValue->pszValue = nullptr;
            }
        }
    }
    ModJsonFree(s_pStagedLoad);
    s_pStagedLoad = 0;
    s_bLoadStaged = false;
}

static void DropStagedLoad()
{
    ModJsonFree(s_pStagedLoad);
    s_pStagedLoad = 0;
    s_bLoadStaged = false;
}

void PortModOnGameSaved(int32 lSlot)
{
    if (!g_ModLua.L)
        return;
    PushSlot(g_ModLua.L, lSlot);
    FireEvent("game_saved", 1);
}

void ModLuaSaveFrame(bool bSceneLoaded)
{
    if (!s_bLoadStaged || !g_ModLua.L)
        return;
    if (!bSceneLoaded) {
        if (++s_lStagedFrames > MOD_SAVE_LOAD_FRAMES)
            DropStagedLoad();
        return;
    }
    if (SaveSessionId() != s_StagedSession || SDL_strcmp(CurrentProfile(), s_StagedProfile)) {
        DropStagedLoad();
        return;
    }
    ApplyStagedLoad();
    PushSlot(g_ModLua.L, s_lStagedSlot);
    FireEvent("game_loaded", 1);
}

static IHM3SaveInterface *SaveInterface()
{
    if (!g_pGameData || !g_pGameData->GetMenuElements())
        return 0;
    return static_cast<ZHM3MenuElements *>(g_pGameData->GetMenuElements())->GetSaveInterface();
}

static ZLevelLinking *LevelLinking()
{
    return g_pGameData ? GetHM3GameData()->GetLevelLinking() : 0;
}

static int32 SavesLeft()
{
    ZLevelLinking *pLevelLinking = LevelLinking();
    IHM3SaveInterface *pSaveInterface = SaveInterface();
    if (!pLevelLinking || !pSaveInterface)
        return 0;
    const int32 lAllowed = pLevelLinking->GetNumOfSaveGamesAllowed();
    if (lAllowed < 0)
        return -1;
    return SDL_max(lAllowed - pSaveInterface->GetNumOfSaves(), 0);
}

static bool ProfileActive()
{
    ZLevelLinking *pLevelLinking = LevelLinking();
    return pLevelLinking && pLevelLinking->GetProfileHeader()->sProfileName[0];
}

static int32 FromBcd(uint8 lValue)
{
    return (lValue >> 4) * 10 + (lValue & 15);
}

static void PushFileTime(lua_State *L, uint64 lFileTime)
{
    uint8 aClock[8];
    SDL_memcpy(aClock, &lFileTime, sizeof(aClock));
    char szTime[32];
    SDL_snprintf(szTime, sizeof(szTime), "%04d-%02d-%02d %02d:%02d:%02d", FromBcd(aClock[7]) + MOD_SAVE_YEAR_BASE, FromBcd(aClock[6]), FromBcd(aClock[5]),
        FromBcd(aClock[3]), FromBcd(aClock[2]), FromBcd(aClock[1]));
    lua_pushstring(L, szTime);
}

static int32 CheckSlot(lua_State *L)
{
    const lua_Integer lSlot = luaL_checkinteger(L, 1);
    luaL_argcheck(L, lSlot >= 1 && lSlot <= SaveSlotCount(), 1, "a save slot number");
    return static_cast<int32>(lSlot - 1);
}

static int LuaSaveSlots(lua_State *L)
{
    SObmSaveSlotInfo aSlots[MOD_SAVE_MAX_SLOTS];
    const int32 lCount = SaveSlotList(aSlots, MOD_SAVE_MAX_SLOTS);
    lua_createtable(L, lCount, 0);
    for (int32 i = 0; i < lCount; i++) {
        const SObmSaveSlotInfo &Info = aSlots[i];
        lua_newtable(L);
        lua_pushinteger(L, i + 1);
        lua_setfield(L, -2, "slot");
        lua_pushboolean(L, Info.bEmpty ? 1 : 0);
        lua_setfield(L, -2, "empty");
        lua_pushboolean(L, Info.bLoadable ? 1 : 0);
        lua_setfield(L, -2, "loadable");
        if (!Info.bEmpty) {
            lua_pushinteger(L, Info.lLevel);
            lua_setfield(L, -2, "level");
            lua_pushstring(L, Info.szLevelName);
            lua_setfield(L, -2, "mission");
            lua_pushstring(L, Info.szName);
            lua_setfield(L, -2, "name");
            PushFileTime(L, Info.lFileTime);
            lua_setfield(L, -2, "time");
        }
        lua_rawseti(L, -2, i + 1);
    }
    lua_pushinteger(L, SavesLeft());
    return 2;
}

static int LuaSaveSave(lua_State *L)
{
    const int32 lSlot = CheckSlot(L);
    const char *pszName = luaL_optstring(L, 2, "");
    const bool bAllowed = QuickSaveAllowed() && ProfileActive() && SavesLeft() != 0;
    if (bAllowed)
        QuickSaveRequestSlot(lSlot, false, pszName);
    lua_pushboolean(L, bAllowed ? 1 : 0);
    return 1;
}

static int LuaSaveLoad(lua_State *L)
{
    const int32 lSlot = CheckSlot(L);
    SObmSaveSlotInfo aSlots[MOD_SAVE_MAX_SLOTS];
    const int32 lCount = SaveSlotList(aSlots, MOD_SAVE_MAX_SLOTS);
    const bool bAllowed = QuickSaveAllowed() && lSlot < lCount && aSlots[lSlot].bLoadable;
    if (bAllowed)
        QuickSaveRequestSlot(lSlot, true, 0);
    lua_pushboolean(L, bAllowed ? 1 : 0);
    return 1;
}

static int LuaSaveSetData(lua_State *L)
{
    luaL_checkany(L, 1);
    FollowCampaign();
    const char *pszModId = g_ModLua.szCurrentModId;
    if (lua_isnil(L, 1)) {
        StoreSaveData(pszModId, 0);
        return 0;
    }
    ModLuaValidateData(L, 1);
    bool bTooLarge = false;
    SModJson *pJson = ModLuaToJson(L, 1, &bTooLarge);
    char *pszText = bTooLarge ? 0 : ModJsonSerialize(pJson, false);
    ModJsonFree(pJson);
    if (bTooLarge)
        return luaL_error(L, "save data has more than %d values, or a table with more than %d keys", static_cast<int>(MOD_JSON_MAX_NODES),
            static_cast<int>(MOD_JSON_MAX_MEMBERS));
    if (!pszText)
        return luaL_error(L, "save data could not be converted to JSON");
    if (SaveDataTotal(FindSaveData(pszModId)) + SDL_strlen(pszText) > MOD_JSON_MAX_FILE_SIZE) {
        SDL_free(pszText);
        return luaL_error(L, "save data of all mods together is larger than %d bytes as JSON", static_cast<int>(MOD_JSON_MAX_FILE_SIZE));
    }
    if (!StoreSaveData(pszModId, pszText))
        return luaL_error(L, "save data is held for at most %d mods", static_cast<int>(MOD_SAVE_MAX_ENTRIES));
    return 0;
}

static int LuaSaveGetData(lua_State *L)
{
    FollowCampaign();
    const SModSaveData *pEntry = FindSaveData(g_ModLua.szCurrentModId);
    SModJson *pJson = pEntry ? ModJsonParse(pEntry->pszText, SDL_strlen(pEntry->pszText)) : 0;
    if (pJson)
        PushJsonToLua(L, pJson);
    else
        lua_pushnil(L);
    ModJsonFree(pJson);
    return 1;
}

static int LuaSaveScope(lua_State *L)
{
    if (ProfileActive())
        lua_pushstring(L, LevelLinking()->GetProfileHeader()->sProfileName);
    else
        lua_pushnil(L);
    lua_pushstring(L, SaveCampaignKey());
    return 2;
}

static const luaL_Reg s_aSaveFunctions[] = OBM_REG_s_aSaveFunctions;

void ModLuaRegisterSave(lua_State *L)
{
    ModLuaAddNamespace(L, "save", s_aSaveFunctions);
}
