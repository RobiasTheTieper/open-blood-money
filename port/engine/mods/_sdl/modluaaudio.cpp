#include "engine/mods/_sdl/modluastate.h"

// --- Custom Audio API ---

static int LuaAudioPlay(lua_State *L)
{
    const char *pszRel = luaL_checkstring(L, 1);
    float fVol = static_cast<float>(ModOptFinite(L, 2, 0.85));
    bool bLoop = lua_toboolean(L, 3) != 0;
    const char *pszEmitter = luaL_optstring(L, 4, 0);
    size_t lSize = 0;
    void *pData = ModVfsReadFile(pszRel, &lSize);
    if (!pData) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bool bOk = SoundModPlayWav(pData, lSize, fVol, bLoop, pszEmitter);
    SDL_free(pData);
    lua_pushboolean(L, bOk ? 1 : 0);
    return 1;
}

static int LuaAudioTime(lua_State *L)
{
    double position, length;
    if (!SoundModTime(luaL_checkstring(L, 1), &position, &length, ModOptFinite(L, 2, -1)))
        return 0;
    lua_pushnumber(L, position);
    lua_pushnumber(L, length);
    return 2;
}
static int LuaAudioStream(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    float gain = static_cast<float>(ModOptFinite(L, 2, 1));
    auto id = luaL_checkstring(L, 4);
    bool spatial = !lua_isnoneornil(L, 5);
    float pos[3] = {};
    if (spatial)
        for (int i = 0; i < 3; i++)
            pos[i] = static_cast<float>(ModCheckFinite(L, 5 + i));
    float range = static_cast<float>(ModOptFinite(L, 8, 1200));
    bool ok = SoundModStream(path, gain, lua_toboolean(L, 3), id);
    if (ok && spatial)
        SoundModSetEmitterPos(id, pos[0], pos[1], pos[2], range);
    lua_pushboolean(L, ok);
    return 1;
}
static int LuaAudioPlaying(lua_State *L)
{
    lua_pushboolean(L, SoundModEmitterPlaying(luaL_checkstring(L, 1)));
    return 1;
}

static int LuaAudioEmitterGain(lua_State *L)
{
    const char *pszEmitter = luaL_checkstring(L, 1);
    float fVolume = static_cast<float>(ModCheckFinite(L, 2));
    float fSeconds = static_cast<float>(ModOptFinite(L, 3, 0));
    lua_pushboolean(L, SoundModEmitterGain(pszEmitter, fVolume, fSeconds, false));
    return 1;
}

static int LuaAudioStopEmitter(lua_State *L)
{
    const char *pszEmitter = luaL_checkstring(L, 1);
    float fSeconds = static_cast<float>(ModOptFinite(L, 2, 0));
    lua_pushboolean(L, SoundModEmitterGain(pszEmitter, 0, fSeconds, true));
    return 1;
}

static int LuaAudioStopAll(lua_State *)
{
    SoundModStopAll();
    return 0;
}

// --- Adaptive 3D Audio & Time-Scaled Pitch ---

static int LuaAudioPlay3D(lua_State *L)
{
    const char *pszPath = luaL_checkstring(L, 1);
    float x = static_cast<float>(ModCheckFinite(L, 2));
    float y = static_cast<float>(ModCheckFinite(L, 3));
    float z = static_cast<float>(ModCheckFinite(L, 4));
    float fRange = static_cast<float>(ModOptFinite(L, 5, 1200.0));
    float fVol = static_cast<float>(ModOptFinite(L, 6, 1.0));
    bool bLoop = lua_toboolean(L, 7) != 0;
    const char *pszEmitter = luaL_optstring(L, 8, 0);
    size_t lSize = 0;
    void *pData = ModVfsReadFile(pszPath, &lSize);
    if (!pData) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bool bOk = SoundModPlayWav3D(pData, lSize, x, y, z, fRange, fVol, bLoop, pszEmitter);
    SDL_free(pData);
    lua_pushboolean(L, bOk ? 1 : 0);
    return 1;
}

static int LuaAudioSetPitch(lua_State *L)
{
    float fPitch = static_cast<float>(ModOptFinite(L, 1, 1.0));
    g_ModLua.bAutoSlowMoPitch = lua_isnoneornil(L, 1);
    SoundModSetPitchScale(fPitch);
    return 0;
}

static int LuaAudioSetMusicLayer(lua_State *L)
{
    const char *pszLayer = luaL_checkstring(L, 1);
    const char *pszPath = luaL_optstring(L, 2, "");
    float fTargetVol = static_cast<float>(ModOptFinite(L, 3, 1.0));
    float fFade = static_cast<float>(ModOptFinite(L, 4, 1.5));
    void *pData = 0;
    size_t lSize = 0;
    if (pszPath && pszPath[0])
        pData = ModVfsReadFile(pszPath, &lSize);
    if (pszPath && *pszPath && !pData) {
        lua_pushboolean(L, 0);
        return 1;
    }
    bool bOk = SoundModSetMusicLayer(pszLayer, pData, lSize, fTargetVol, fFade);
    SDL_free(pData);
    lua_pushboolean(L, bOk ? 1 : 0);
    return 1;
}

static const luaL_Reg s_aObmAudioFunctions[] = OBM_REG_s_aObmAudioFunctions;

void ModLuaRegisterAudio(lua_State *L)
{
    ModLuaAddNamespace(L, "audio", s_aObmAudioFunctions);
}
