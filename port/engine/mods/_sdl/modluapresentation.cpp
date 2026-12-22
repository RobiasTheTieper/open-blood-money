#include "engine/mods/_sdl/modglb.h"
// obm.ui, input, lights, fx, atmosphere, shader, time,
// models, props and draw3d, and renderer queries.

#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "hitman3/gui/_sdl/hudanchorsdl.h"
#include "engine/zstdlib/zmath.h"
#include "engine/zstdlib/ccom.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/old/_sdl/rendersdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/drawing/old/_sdl/primhandlesdl.h"
#include "engine/drawing/old/_sdl/texturesdl.h"
#include "engine/pathfinder4/pf4runtime.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "hitman3/gui/gui.h"
#include "hitman3/gui/spritecreator.h"
#include "hitman3/gui/_sdl/itemsilhouettesdl.h"

SDL_GPUDevice *g_pModLuaGpuDevice;

// --- Atmosphere / Post-Filter Grading API ---

static int LuaAtmosphereSet(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    float afVal[8];
    bool abHas[8];
    abHas[0] = ModReadFloatField(L, 1, "r", &afVal[0]);
    abHas[1] = ModReadFloatField(L, 1, "g", &afVal[1]);
    abHas[2] = ModReadFloatField(L, 1, "b", &afVal[2]);
    abHas[3] = ModReadFloatField(L, 1, "brightness", &afVal[3]);
    abHas[4] = ModReadFloatField(L, 1, "contrast", &afVal[4]);
    abHas[5] = ModReadFloatField(L, 1, "saturation", &afVal[5]);
    abHas[6] = ModReadFloatField(L, 1, "bloom", &afVal[6]);
    abHas[7] = ModReadFloatField(L, 1, "noise", &afVal[7]);
    SModAtmosphere &A = g_ModLua.Atmosphere;
    if (!A.bActive) {
        A.bActive = true;
        A.fTintR = 1.0f;
        A.fTintG = 1.0f;
        A.fTintB = 1.0f;
        A.fBrightness = 0.0f;
        A.fContrast = 1.0f;
        A.fSaturation = 1.0f;
        A.fBloomBoost = 0.0f;
        A.fNoise = 0.0f;
    }
    if (abHas[0])
        A.fTintR = afVal[0];
    if (abHas[1])
        A.fTintG = afVal[1];
    if (abHas[2])
        A.fTintB = afVal[2];
    if (abHas[3])
        A.fBrightness = afVal[3];
    if (abHas[4])
        A.fContrast = afVal[4];
    if (abHas[5])
        A.fSaturation = afVal[5];
    if (abHas[6])
        A.fBloomBoost = afVal[6];
    if (abHas[7])
        A.fNoise = afVal[7];
    return 0;
}

static int LuaWorldFog(lua_State *L)
{
    SModWorldFog fog = {};
    if (!lua_isnoneornil(L, 1)) {
        fog.start = ModCheckFinite(L, 1);
        fog.end = ModCheckFinite(L, 2);
        fog.color = static_cast<uint32>(luaL_checkinteger(L, 3)) & 0xffffff;
        if (fog.start < 0 || fog.end < fog.start + 1)
            return luaL_error(L, "expected a positive fog range");
    }
    ModWorldSetFog(fog);
    return 0;
}

static int LuaAtmosphereReset(lua_State *)
{
    ModWorldSetFog({});
    SDL_zero(g_ModLua.Atmosphere);
    return 0;
}

// --- Input Hotkeys API ---

// The key named at argument 1, or SDL_SCANCODE_UNKNOWN when there is no such key.
static SDL_Scancode KeyArg(lua_State *L)
{
    const SDL_Scancode Code = SDL_GetScancodeFromName(luaL_checkstring(L, 1));
    return Code < SDL_SCANCODE_COUNT ? Code : SDL_SCANCODE_UNKNOWN;
}

static int LuaInputIsDown(lua_State *L)
{
    const SDL_Scancode Code = KeyArg(L);
    if (Code == SDL_SCANCODE_UNKNOWN) {
        lua_pushboolean(L, 0);
        return 1;
    }
    int lNum = 0;
    const bool *pKeys = SDL_GetKeyboardState(&lNum);
    lua_pushboolean(L, InputScriptKeyDown(Code) || (pKeys && Code < lNum && pKeys[Code]));
    return 1;
}

static int LuaInputJustPressed(lua_State *L)
{
    const SDL_Scancode Code = KeyArg(L);
    lua_pushboolean(L, Code != SDL_SCANCODE_UNKNOWN && g_ModLua.abJustPressed[Code] ? 1 : 0);
    return 1;
}

// --- Custom Models (.glb) API ---

// The meshes built for prims (rigid and skinned) go when the replacements
// change, so the next draw builds them from the .glb or the original again.
// From hud_draw, ui_draw or a debug tab the scene's draw list already holds
// this frame's mesh buffers, so the clear waits for the next frame start.
void ModLuaModelsChanged()
{
    if (g_ModLua.bInHudDraw || g_ModLua.bInUiDraw) {
        g_ModLua.bMeshCachePending = true;
        return;
    }
    g_ModLua.bMeshCachePending = false;
    if (g_pModLuaGpuDevice)
        MeshCacheClear(g_pModLuaGpuDevice);
    SkinMeshCacheClear();
}

static int32 RegisterPrimChain(uint32 lHeadHandle, const char *pszGlb)
{
    int32 lAdded = 0;
    uint32 lHandle = lHeadHandle;
    for (uint32 lSteps = 0; lHandle && lSteps < 64; lSteps++) {
        const SPrims *pPrim = static_cast<const SPrims *>(PrimHandleData(lHandle));
        if (!pPrim)
            break;
        if (pPrim->lType == PRIMTYPE_STRIPS || pPrim->lType == PRIMTYPE_STRIPS_DOT3 ||
            pPrim->lType == PRIMTYPE_WIRE_STRIPS || pPrim->lType == PRIMTYPE_SPLINES ||
            pPrim->lType == PRIMTYPE_BONE_STRIPS || pPrim->lType == PRIMTYPE_BONE_VARIANT) {
            if (ModModelsRegisterPrim(pPrim, pszGlb, g_ModLua.szCurrentModId))
                lAdded++;
        }
        lHandle = pPrim->lNextPrim;
    }
    return lAdded;
}

static int LuaModelsReplace(lua_State *L)
{
    const char *pszGlb = luaL_checkstring(L, 2);
    int32 lTotal = 0;
    if (lua_isinteger(L, 1)) {
        ZGEOM *pTarget = ModRefToGeom(lua_tointeger(L, 1));
        if (pTarget && pTarget->PrimHandle())
            lTotal += RegisterPrimChain(pTarget->PrimHandle(), pszGlb);
    } else if (lua_isstring(L, 1) && g_pEngineData && g_pEngineData->m_pRoot) {
        const char *pszPattern = lua_tostring(L, 1);
        for (const ZBaseGeom *pBase = g_pEngineData->m_pRoot->m_pBaseGeom; pBase;
            g_pEngineData->m_pRoot->RecurGetNext(&pBase)) {
            uint32 lPrimH = pBase->GetPrimHandle();
            if (pBase->m_Name && lPrimH && SDL_strcasestr(pBase->m_Name, pszPattern)) {
                lTotal += RegisterPrimChain(lPrimH, pszGlb);
                if (ModModelsRegisteredCount() >= 240)
                    break;
            }
        }
    }
    if (lTotal > 0)
        ModLuaModelsChanged();
    lua_pushinteger(L, lTotal);
    return 1;
}

static int LuaModelsClear(lua_State *L)
{
    if (ModModelsClearOwner(ModLuaOwnerArg(L)))
        ModLuaModelsChanged();
    return 0;
}

static int LuaModelsStats(lua_State *L)
{
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, ModModelsRegisteredCount());
    lua_setfield(L, -2, "registered");
    lua_pushinteger(L, ModModelsOverriddenCount());
    lua_setfield(L, -2, "overridden");
    return 1;
}

// --- Lighting, Blackout & Weather ---

static int LuaLightsSetGlobal(lua_State *L)
{
    if (!lua_gettop(L)) {
        g_ModLua.bLightTint = false;
        return 0;
    }
    g_ModLua.afLightTint[0] = static_cast<float>(ModCheckFinite(L, 1));
    g_ModLua.afLightTint[1] = static_cast<float>(ModCheckFinite(L, 2));
    g_ModLua.afLightTint[2] = static_cast<float>(ModCheckFinite(L, 3));
    g_ModLua.bLightTint = true;
    return 0;
}

static int LuaLightsSetBlackout(lua_State *L)
{
    g_ModLua.bBlackout = lua_toboolean(L, 1) != 0;
    return 0;
}

static int LuaLightsSetFlashlight(lua_State *L)
{
    g_ModLua.bFlashlight = lua_toboolean(L, 1) != 0;
    g_ModLua.fFlashlightIntensity = static_cast<float>(ModOptFinite(L, 2, 0.85));
    return 0;
}

static int LuaLightsReset(lua_State *)
{
    g_ModLua.bLightTint = false;
    g_ModLua.bBlackout = false;
    g_ModLua.bFlashlight = false;
    return 0;
}

static int LuaFxSetWeather(lua_State *L)
{
    const char *pszType = luaL_checkstring(L, 1);
    float fIntensity = static_cast<float>(ModOptFinite(L, 2, 1.0));
    if (SDL_strcasecmp(pszType, "rain") == 0)
        g_ModLua.lWeatherType = 1;
    else if (SDL_strcasecmp(pszType, "snow") == 0)
        g_ModLua.lWeatherType = 2;
    else if (SDL_strcasecmp(pszType, "ash") == 0)
        g_ModLua.lWeatherType = 3;
    else
        g_ModLua.lWeatherType = 0;
    g_ModLua.fWeatherIntensity = SDL_clamp(fIntensity, 0.0f, 2.0f);
    if (g_ModLua.lWeatherType && !g_ModLua.bWeatherInit) {
        g_ModLua.bWeatherInit = true;
        uint32 lSeed = 133747;
        for (int32 i = 0; i < MOD_LUA_WEATHER_PARTICLES; i++) {
            lSeed = lSeed * 1664525u + 1013904223u;
            g_ModLua.aParticles[i].x = static_cast<float>(lSeed & 0xffff) / 65535.0f;
            lSeed = lSeed * 1664525u + 1013904223u;
            g_ModLua.aParticles[i].y = static_cast<float>(lSeed & 0xffff) / 65535.0f;
            lSeed = lSeed * 1664525u + 1013904223u;
            g_ModLua.aParticles[i].speed = 0.65f + static_cast<float>(lSeed & 0xff) / 255.0f * 0.75f;
            g_ModLua.aParticles[i].drift = (static_cast<float>((lSeed >> 8) & 0xff) / 255.0f - 0.5f) * 0.16f;
            g_ModLua.aParticles[i].len = 12.0f + static_cast<float>((lSeed >> 16) & 0xff) / 255.0f * 18.0f;
        }
    }
    return 0;
}

// --- Time Dilation, Physics & Camera ---

// Each mod's scale multiplies the others' (Instinct's 70 % and a slow-motion
// mod's both apply); follow_pitch false keeps the audio pitch out of it.
static int LuaTimeSetScale(lua_State *L)
{
    ModContext *pMod = ModLuaCallerRecord();
    if (!pMod)
        return 0;
    pMod->fTimeScale = SDL_clamp(static_cast<float>(ModCheckFinite(L, 1)), 0.02f, 4.0f);
    pMod->bTimeScalePitch = lua_isnoneornil(L, 2) || lua_toboolean(L, 2);
    ModLuaUpdateScales();
    return 0;
}

// A transaction must restore only this mod's contribution.
static int LuaTimeLocalSettings(lua_State *L)
{
    auto mod = ModLuaCallerRecord();
    lua_createtable(L, 0, 5);
    lua_pushnumber(L, mod ? mod->fTimeScale : 1);
    lua_setfield(L, -2, "scale");
    lua_pushboolean(L, !mod || mod->bTimeScalePitch);
    lua_setfield(L, -2, "follow_pitch");
    lua_pushnumber(L, mod && mod->fTimeScaleCap > 0 ? mod->fTimeScaleCap : 1);
    lua_setfield(L, -2, "cap");
    lua_pushnumber(L, mod ? mod->fLookScale : 1);
    lua_setfield(L, -2, "look_scale");
    lua_pushboolean(L, mod && mod->bPause);
    lua_setfield(L, -2, "paused");
    return 1;
}

// The scale in effect: every mod's together.
static int LuaTimeGetScale(lua_State *L)
{
    lua_pushnumber(L, g_ModLua.fTimeScale > 0.0f ? g_ModLua.fTimeScale : 1.0f);
    return 1;
}

// --- Custom Post-Process Shaders ---

// The shader's four parameters from an array at lIndex; entries that are not
// numbers, and a missing array, leave theirs alone.
static void ReadShaderParams(lua_State *L, int lIndex)
{
    if (!lua_istable(L, lIndex))
        return;
    for (int k = 0; k < 4; k++) {
        lua_rawgeti(L, lIndex, k + 1);
        if (lua_isnumber(L, -1))
            g_ModLua.Shader.afParams[k] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
}

static int LuaShaderSetPreset(lua_State *L)
{
    const char *pszName = luaL_checkstring(L, 1);
    SDL_zeroa(g_ModLua.Passes);
    SDL_zero(g_ModLua.Shader);
    if (SDL_strcasecmp(pszName, "thermal") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_THERMAL;
    else if (SDL_strcasecmp(pszName, "nightvision") == 0 || SDL_strcasecmp(pszName, "nvg") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_NIGHTVISION;
    else if (SDL_strcasecmp(pszName, "sincity") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_SINCITY;
    else if (SDL_strcasecmp(pszName, "crt") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_CRT;
    else if (SDL_strcasecmp(pszName, "sonar") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_SONAR;
    else if (SDL_strcasecmp(pszName, "comic") == 0)
        g_ModLua.Shader.ePreset = MOD_SHADER_COMIC;
    else
        g_ModLua.Shader.ePreset = MOD_SHADER_NONE;
    ReadShaderParams(L, 2);
    return 0;
}

static int LuaShaderLoadCustom(lua_State *L)
{
    const char *pszSpv = luaL_optstring(L, 1, "");
    const char *pszMsl = luaL_optstring(L, 2, "");
    SDL_zeroa(g_ModLua.Passes);
    SDL_zero(g_ModLua.Shader);
    g_ModLua.Shader.bCustom = true;
    SDL_strlcpy(g_ModLua.Shader.szSpvPath, pszSpv, sizeof(g_ModLua.Shader.szSpvPath));
    SDL_strlcpy(g_ModLua.Shader.szMslPath, pszMsl, sizeof(g_ModLua.Shader.szMslPath));
    ReadShaderParams(L, 3);
    return 0;
}

static int LuaShaderChain(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    auto count = lua_rawlen(L, 1);
    luaL_argcheck(L, count > 0 && count <= MOD_POST_PASSES, 1, "expected one to eight passes");
    SModShaderConfig passes[MOD_POST_PASSES] = {};
    for (size_t i = 0; i < count; i++) {
        lua_rawgeti(L, 1, i + 1);
        luaL_checktype(L, -1, LUA_TTABLE);
        auto &cfg = passes[i];
        lua_getfield(L, -1, "spv");
        SDL_strlcpy(cfg.szSpvPath, luaL_optstring(L, -1, ""), sizeof(cfg.szSpvPath));
        lua_pop(L, 1);
        lua_getfield(L, -1, "msl");
        SDL_strlcpy(cfg.szMslPath, luaL_optstring(L, -1, ""), sizeof(cfg.szMslPath));
        lua_pop(L, 1);
        lua_getfield(L, -1, "params");
        if (lua_istable(L, -1))
            for (int k = 0; k < 4; k++) {
                lua_rawgeti(L, -1, k + 1);
                cfg.afParams[k] = float(ModOptFinite(L, -1, 0));
                lua_pop(L, 1);
            }
        lua_pop(L, 2);
        cfg.bCustom = true;
    }
    SDL_zero(g_ModLua.Shader);
    SDL_memcpy(g_ModLua.Passes, passes, sizeof(passes));
    return 0;
}
bool PortModGetPass(int index, SModShaderConfig *out)
{
    if (index < 0 || index >= MOD_POST_PASSES || !out)
        return false;
    *out = index == 0 && g_ModLua.Shader.bCustom ? g_ModLua.Shader : g_ModLua.Passes[index];
    return out->bCustom;
}
static int LuaShaderClear(lua_State *)
{
    SDL_zeroa(g_ModLua.Passes);
    SDL_zero(g_ModLua.Shader);
    return 0;
}

// --- Standalone 3D Prop Spawner & ImGui Editor UI ---

static int LuaPropsSpawn(lua_State *L)
{
    const char *pszId = ModLuaResourceId(L, 1, sizeof(SModPropInfo::szId));
    const char *pszGlb = luaL_checkstring(L, 2);
    float x = static_cast<float>(ModCheckFinite(L, 3));
    float y = static_cast<float>(ModCheckFinite(L, 4));
    float z = static_cast<float>(ModCheckFinite(L, 5));
    float rx = static_cast<float>(ModOptFinite(L, 6, 0.0));
    float ry = static_cast<float>(ModOptFinite(L, 7, 0.0));
    float rz = static_cast<float>(ModOptFinite(L, 8, 0.0));
    float fScale = static_cast<float>(ModOptFinite(L, 9, 1.0));
    bool bSolid = lua_isnoneornil(L, 10) ? true : (lua_toboolean(L, 10) != 0);
    lua_pushboolean(L, ModPropsSpawn(pszId, pszGlb, x, y, z, rx, ry, rz, fScale, bSolid, g_ModLua.szCurrentModId) ? 1 : 0);
    return 1;
}

static int LuaPropsSetTransform(lua_State *L)
{
    const char *pszId = ModLuaResourceId(L, 1, sizeof(SModPropInfo::szId));
    float x = static_cast<float>(ModCheckFinite(L, 2));
    float y = static_cast<float>(ModCheckFinite(L, 3));
    float z = static_cast<float>(ModCheckFinite(L, 4));
    float rx = static_cast<float>(ModOptFinite(L, 5, 0.0));
    float ry = static_cast<float>(ModOptFinite(L, 6, 0.0));
    float rz = static_cast<float>(ModOptFinite(L, 7, 0.0));
    float fScale = static_cast<float>(ModOptFinite(L, 8, 1.0));
    bool bSolid = lua_isnoneornil(L, 9) ? true : (lua_toboolean(L, 9) != 0);
    lua_pushboolean(L, ModPropsSetTransform(pszId, x, y, z, rx, ry, rz, fScale, bSolid, g_ModLua.szCurrentModId) ? 1 : 0);
    return 1;
}

static int LuaPropsRemove(lua_State *L)
{
    lua_pushboolean(L, ModPropsRemove(ModLuaResourceId(L, 1, sizeof(SModPropInfo::szId)), g_ModLua.szCurrentModId) ? 1 : 0);
    return 1;
}

static int LuaPropsClear(lua_State *L)
{
    ModPropsClearOwner(ModLuaOwnerArg(L));
    return 0;
}

static int LuaPropsList(lua_State *L)
{
    lua_newtable(L);
    int32 lCount = ModPropsCount();
    for (int32 i = 0; i < lCount; i++) {
        const SModPropInfo *p = ModPropsGet(i);
        if (!p)
            continue;
        lua_createtable(L, 0, 10);
        lua_pushstring(L, p->szOwner);
        lua_setfield(L, -2, "owner");
        lua_pushstring(L, p->szId);
        lua_setfield(L, -2, "id");
        lua_pushstring(L, p->szGlbPath);
        lua_setfield(L, -2, "glb");
        lua_pushnumber(L, p->vPos[0]);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, p->vPos[1]);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, p->vPos[2]);
        lua_setfield(L, -2, "z");
        lua_pushnumber(L, p->vRotDeg[0]);
        lua_setfield(L, -2, "rx");
        lua_pushnumber(L, p->vRotDeg[1]);
        lua_setfield(L, -2, "ry");
        lua_pushnumber(L, p->vRotDeg[2]);
        lua_setfield(L, -2, "rz");
        lua_pushnumber(L, p->fScale);
        lua_setfield(L, -2, "scale");
        lua_pushboolean(L, p->bSolid ? 1 : 0);
        lua_setfield(L, -2, "solid");
        lua_rawseti(L, -2, i + 1);
    }
    return 1;
}

int LuaMissionShowInfo(lua_State *L)
{
    const char *pszText = luaL_checkstring(L, 1);
    bool bExcl = lua_toboolean(L, 2) != 0;
    ZHM3GameData *pGame = HM3Game();
    if (pGame && pGame->GetOSD())
        pGame->GetOSD()->AddInfo(pszText, bExcl);
    return 0;
}

int LuaMissionShowWarning(lua_State *L)
{
    const char *pszText = luaL_checkstring(L, 1);
    bool bExcl = lua_toboolean(L, 2) != 0;
    ZHM3GameData *pGame = HM3Game();
    if (pGame && pGame->GetOSD())
        pGame->GetOSD()->AddWarning(pszText, bExcl);
    return 0;
}

static int LuaDraw3DLine(lua_State *L)
{
    ModDraw3DLine(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModCheckFinite(L, 4)), static_cast<float>(ModCheckFinite(L, 5)), static_cast<float>(ModCheckFinite(L, 6)),
        static_cast<uint32>(luaL_optinteger(L, 7, 0xff3030)),
        static_cast<float>(ModOptFinite(L, 8, 1.0)),
        lua_toboolean(L, 9) != 0);
    return 0;
}

static int LuaDraw3DBox(lua_State *L)
{
    ModDraw3DBox(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModCheckFinite(L, 4)), static_cast<float>(ModCheckFinite(L, 5)), static_cast<float>(ModCheckFinite(L, 6)),
        static_cast<uint32>(luaL_optinteger(L, 7, 0x38d0ff)),
        static_cast<float>(ModOptFinite(L, 8, 0.75)),
        lua_toboolean(L, 9) != 0);
    return 0;
}

static int LuaDraw3DSphere(lua_State *L)
{
    ModDraw3DSphere(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModCheckFinite(L, 4)),
        static_cast<uint32>(luaL_optinteger(L, 5, 0xffaa20)),
        static_cast<float>(ModOptFinite(L, 6, 0.85)),
        lua_toboolean(L, 7) != 0);
    return 0;
}

static int LuaDraw3DCone(lua_State *L)
{
    ModDraw3DCone(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModCheckFinite(L, 4)), static_cast<float>(ModCheckFinite(L, 5)), static_cast<float>(ModCheckFinite(L, 6)),
        static_cast<float>(ModCheckFinite(L, 7)), static_cast<float>(ModOptFinite(L, 8, 35.0)),
        static_cast<uint32>(luaL_optinteger(L, 9, 0x38e070)),
        static_cast<float>(ModOptFinite(L, 10, 0.55)),
        lua_toboolean(L, 11) != 0);
    return 0;
}

static int LuaDraw3DCircle(lua_State *L)
{
    ModDraw3DCircle(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModCheckFinite(L, 4)),
        static_cast<uint32>(luaL_optinteger(L, 5, 0x38d0ff)),
        static_cast<float>(ModOptFinite(L, 6, 0.9)),
        lua_toboolean(L, 7) != 0);
    return 0;
}

static int LuaDraw3DAvatar(lua_State *L)
{
    ModDraw3DAvatar(
        static_cast<float>(ModCheckFinite(L, 1)), static_cast<float>(ModCheckFinite(L, 2)), static_cast<float>(ModCheckFinite(L, 3)),
        static_cast<float>(ModOptFinite(L, 4, 0.0)),
        static_cast<float>(ModOptFinite(L, 5, 0.0)),
        static_cast<uint32>(luaL_optinteger(L, 6, 0x1c1e24)),
        static_cast<uint32>(luaL_optinteger(L, 7, 0xc81822)),
        lua_toboolean(L, 8) != 0);
    return 0;
}

// --- Point and spot lights ---

static SModDynamicLight *FindOrAllocDynLight(const char *pszId)
{
    int32 lFree = -1;
    for (int32 i = 0; i < MOD_LUA_MAX_DYN_LIGHTS; i++) {
        if (g_ModLua.aDynLights[i].bActive && !SDL_strcmp(g_ModLua.aDynLights[i].szOwner, g_ModLua.szCurrentModId) && SDL_strcasecmp(g_ModLua.aDynLights[i].szId, pszId) == 0)
            return &g_ModLua.aDynLights[i];
        if (!g_ModLua.aDynLights[i].bActive && lFree < 0)
            lFree = i;
    }
    if (lFree < 0)
        return 0;
    SDL_zero(g_ModLua.aDynLights[lFree]);
    g_ModLua.aDynLights[lFree].bActive = true;
    SDL_strlcpy(g_ModLua.aDynLights[lFree].szOwner, g_ModLua.szCurrentModId, sizeof(g_ModLua.aDynLights[lFree].szOwner));
    SDL_strlcpy(g_ModLua.aDynLights[lFree].szId, pszId, sizeof(g_ModLua.aDynLights[lFree].szId));
    return &g_ModLua.aDynLights[lFree];
}

static int LuaLightsAddPoint(lua_State *L)
{
    const char *pszId = ModLuaResourceId(L, 1, sizeof(SModDynamicLight::szId));
    // Every number is checked before a slot is taken, so a bad argument
    // leaves no half-set light behind.
    for (int a = 2; a <= 9; a++) {
        if (a <= 4)
            ModCheckFinite(L, a);
        else
            ModOptFinite(L, a, 0.0);
    }
    SModDynamicLight *pL = FindOrAllocDynLight(pszId);
    if (!pL) {
        lua_pushboolean(L, 0);
        return 1;
    }
    pL->bSpot = false;
    pL->bSurface = lua_toboolean(L, 10);
    pL->vPos[0] = static_cast<float>(ModCheckFinite(L, 2));
    pL->vPos[1] = static_cast<float>(ModCheckFinite(L, 3));
    pL->vPos[2] = static_cast<float>(ModCheckFinite(L, 4));
    pL->vColor[0] = static_cast<float>(ModOptFinite(L, 5, 1.0));
    pL->vColor[1] = static_cast<float>(ModOptFinite(L, 6, 0.92));
    pL->vColor[2] = static_cast<float>(ModOptFinite(L, 7, 0.75));
    pL->fRadius = SDL_max(20.0f, static_cast<float>(ModOptFinite(L, 8, 650.0)));
    pL->fIntensity = static_cast<float>(ModOptFinite(L, 9, 2.2));
    lua_pushboolean(L, 1);
    return 1;
}

static int LuaLightsAddSpot(lua_State *L)
{
    const char *pszId = ModLuaResourceId(L, 1, sizeof(SModDynamicLight::szId));
    // Every number is checked before a slot is taken, so a bad argument
    // leaves no half-set light behind.
    for (int a = 2; a <= 13; a++) {
        if (a <= 7)
            ModCheckFinite(L, a);
        else
            ModOptFinite(L, a, 0.0);
    }
    SModDynamicLight *pL = FindOrAllocDynLight(pszId);
    if (!pL) {
        lua_pushboolean(L, 0);
        return 1;
    }
    pL->bSpot = true;
    pL->bSurface = lua_toboolean(L, 14);
    pL->vPos[0] = static_cast<float>(ModCheckFinite(L, 2));
    pL->vPos[1] = static_cast<float>(ModCheckFinite(L, 3));
    pL->vPos[2] = static_cast<float>(ModCheckFinite(L, 4));
    float dx = static_cast<float>(ModCheckFinite(L, 5));
    float dy = static_cast<float>(ModCheckFinite(L, 6));
    float dz = static_cast<float>(ModCheckFinite(L, 7));
    float len = SDL_sqrtf(dx * dx + dy * dy + dz * dz);
    if (len < 0.001f) {
        dx = 0;
        dy = 0;
        dz = 1;
        len = 1;
    }
    pL->vDir[0] = dx / len;
    pL->vDir[1] = dy / len;
    pL->vDir[2] = dz / len;
    pL->vColor[0] = static_cast<float>(ModOptFinite(L, 8, 1.0));
    pL->vColor[1] = static_cast<float>(ModOptFinite(L, 9, 0.95));
    pL->vColor[2] = static_cast<float>(ModOptFinite(L, 10, 0.85));
    pL->fRadius = SDL_max(40.0f, static_cast<float>(ModOptFinite(L, 11, 1100.0)));
    float fAngle = SDL_clamp(static_cast<float>(ModOptFinite(L, 12, 32.0)), 5.0f, 85.0f);
    pL->fConeCos = SDL_cosf(fAngle * (3.14159265f / 180.0f));
    pL->fIntensity = static_cast<float>(ModOptFinite(L, 13, 3.0));
    lua_pushboolean(L, 1);
    return 1;
}

static int LuaLightsRemove(lua_State *L)
{
    const char *pszId = ModLuaResourceId(L, 1, sizeof(SModDynamicLight::szId));
    for (int32 i = 0; i < MOD_LUA_MAX_DYN_LIGHTS; i++) {
        if (g_ModLua.aDynLights[i].bActive && !SDL_strcmp(g_ModLua.aDynLights[i].szOwner, g_ModLua.szCurrentModId) && SDL_strcasecmp(g_ModLua.aDynLights[i].szId, pszId) == 0)
            SDL_zero(g_ModLua.aDynLights[i]);
    }
    return 0;
}

static int LuaLightsClear(lua_State *L)
{
    ModLuaClearLights(ModLuaOwnerArg(L));
    return 0;
}

bool PortModGetShader(SModShaderConfig *pOut)
{
    if (!pOut || (!g_ModLua.Shader.bCustom && g_ModLua.Shader.ePreset == MOD_SHADER_NONE))
        return false;
    *pOut = g_ModLua.Shader;
    return true;
}

float PortModTimeScale()
{
    return g_ModLua.fTimeScale > 0.0f ? g_ModLua.fTimeScale : 1.0f;
}

bool PortModLightTint(float *pRgb)
{
    if (!pRgb || (!g_ModLua.bLightTint && !g_ModLua.bBlackout))
        return false;
    // The pause map is no part of the level.
    const ZGui *pGui = g_pGameData ? GetHM3GameData()->GetGUI() : 0;
    if (pGui && pGui->IsMapOpen())
        return false;
    float r = g_ModLua.bLightTint ? g_ModLua.afLightTint[0] : 1.0f;
    float g = g_ModLua.bLightTint ? g_ModLua.afLightTint[1] : 1.0f;
    float b = g_ModLua.bLightTint ? g_ModLua.afLightTint[2] : 1.0f;
    if (g_ModLua.bBlackout) {
        r *= 0.16f;
        g *= 0.19f;
        b *= 0.28f;
    }
    pRgb[0] = r;
    pRgb[1] = g;
    pRgb[2] = b;
    return true;
}

void PortModReadSurfaceLights(SModSurfaceLights *pLights)
{
    SDL_zerop(pLights);
    for (const SModDynamicLight &Light : g_ModLua.aDynLights) {
        if (!Light.bActive || !Light.bSurface)
            continue;
        SModSurfaceLight &Lamp = pLights->Lamps[pLights->Count[0]++];
        for (uint32 c = 0; c < 3; c++) {
            Lamp.PositionRadius[c] = Light.vPos[c];
            Lamp.DirectionCone[c] = Light.vDir[c];
            Lamp.Radiance[c] = Light.vColor[c] * Light.fIntensity;
        }
        Lamp.PositionRadius[3] = 1.0f / (Light.fRadius * Light.fRadius);
        Lamp.DirectionCone[3] = Light.bSpot ? Light.fConeCos : -2.0f;
    }
}

bool PortModApplyDynamicLights(const float *pWorldPos3, float *pColorScale3)
{
    if (!pWorldPos3 || !pColorScale3)
        return false;
    bool bSurface = false;
    float addR = 0.0f, addG = 0.0f, addB = 0.0f;
    for (int32 i = 0; i < MOD_LUA_MAX_DYN_LIGHTS; i++) {
        const SModDynamicLight &L = g_ModLua.aDynLights[i];
        if (!L.bActive)
            continue;
        if (L.bSurface) {
            bSurface = true;
            continue;
        }
        float dx = pWorldPos3[0] - L.vPos[0];
        float dy = pWorldPos3[1] - L.vPos[1];
        float dz = pWorldPos3[2] - L.vPos[2];
        float fDistSq = dx * dx + dy * dy + dz * dz;
        float fRadSq = L.fRadius * L.fRadius;
        if (fDistSq >= fRadSq)
            continue;
        float fDist = SDL_sqrtf(fDistSq);
        float fAtten = 1.0f - (fDist / L.fRadius);
        fAtten = fAtten * fAtten;
        if (L.bSpot && fDist > 1.0f) {
            float fDot = (dx * L.vDir[0] + dy * L.vDir[1] + dz * L.vDir[2]) / fDist;
            if (fDot < L.fConeCos)
                continue;
            float fSpot = SDL_clamp((fDot - L.fConeCos) / SDL_max(0.05f, 1.0f - L.fConeCos), 0.0f, 1.0f);
            fAtten *= fSpot;
        }
        float fPower = fAtten * L.fIntensity;
        addR += L.vColor[0] * fPower;
        addG += L.vColor[1] * fPower;
        addB += L.vColor[2] * fPower;
    }
    if (addR > 0.001f || addG > 0.001f || addB > 0.001f) {
        pColorScale3[0] = SDL_min(2.5f, pColorScale3[0] + addR);
        pColorScale3[1] = SDL_min(2.5f, pColorScale3[1] + addG);
        pColorScale3[2] = SDL_min(2.5f, pColorScale3[2] + addB);
    }
    return bSurface;
}

bool ModRuntimeWantsUiInput()
{
    return (g_ModLua.L != 0 && g_ModLua.bUiVisible) || g_ModLua.bConsoleOpen;
}

// Blood Money / OpenBlood dark obsidian & crimson look for in-game mod UI
// windows (obm.ui), keeping the F1 debug overlay and F12 console untouched.
static const int MOD_UI_STYLE_VARS = 8;
static const int MOD_UI_STYLE_COLORS = 26;

static void PushModUiStyle()
{
    ImGui::PushFont(HudBody(), 17.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.0f, 5.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 7.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.5f);

    const ImVec4 Obsidian(0.055f, 0.055f, 0.062f, 0.95f);
    const ImVec4 PopupBg(0.075f, 0.075f, 0.085f, 0.98f);
    const ImVec4 Crimson(0.784f, 0.094f, 0.133f, 1.0f);
    const ImVec4 CrimsonDark(0.580f, 0.067f, 0.098f, 1.0f);
    const ImVec4 CrimsonSoft(0.784f, 0.094f, 0.133f, 0.72f);
    const ImVec4 CrimsonRule(0.784f, 0.094f, 0.133f, 0.42f);
    const ImVec4 Ivory(0.949f, 0.933f, 0.902f, 1.0f);
    const ImVec4 Muted(0.620f, 0.596f, 0.565f, 1.0f);
    const ImVec4 Slate(0.135f, 0.135f, 0.150f, 1.0f);
    const ImVec4 SlateHover(0.200f, 0.195f, 0.210f, 1.0f);

    ImGui::PushStyleColor(ImGuiCol_WindowBg, Obsidian);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, PopupBg);
    ImGui::PushStyleColor(ImGuiCol_TitleBg, ImVec4(0.11f, 0.03f, 0.04f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TitleBgActive, CrimsonDark);
    ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, ImVec4(0.09f, 0.03f, 0.04f, 0.85f));
    ImGui::PushStyleColor(ImGuiCol_Border, CrimsonSoft);
    ImGui::PushStyleColor(ImGuiCol_Separator, CrimsonRule);
    ImGui::PushStyleColor(ImGuiCol_SeparatorHovered, Crimson);
    ImGui::PushStyleColor(ImGuiCol_Text, Ivory);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, Muted);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Slate);
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, SlateHover);
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0.26f, 0.08f, 0.10f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, Slate);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, Crimson);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, CrimsonDark);
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.16f, 0.06f, 0.07f, 0.92f));
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, Crimson);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, CrimsonDark);
    ImGui::PushStyleColor(ImGuiCol_CheckMark, Crimson);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, Crimson);
    ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ImVec4(0.94f, 0.25f, 0.25f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4(0.04f, 0.04f, 0.05f, 0.6f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImVec4(0.28f, 0.27f, 0.29f, 0.9f));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, CrimsonSoft);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, Crimson);
}

static void PopModUiStyle()
{
    ImGui::PopStyleColor(MOD_UI_STYLE_COLORS);
    ImGui::PopStyleVar(MOD_UI_STYLE_VARS);
    ImGui::PopFont();
}

void ModRuntimeUiDraw()
{
    DrawBuiltinModConsole();
    if (!g_ModLua.L || !g_ModLua.bUiVisible)
        return;
    SModLuaRuntimeTimer RuntimeTimer;
    if (g_ModLua.bPausedByMods) {
        const ImGuiIO &Io = ImGui::GetIO();
        ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), Io.DisplaySize, IM_COL32(6, 6, 8, 128));
    }
    PushModUiStyle();
    g_ModLua.bInUiDraw = true;
    g_ModLua.lUiScopeDepth = 0;
    // FireEvent ends what each listener left open (an error between a begin
    // and its end).
    FireEvent("ui_draw", 0);
    ModUiScopeUnwind();
    g_ModLua.bInUiDraw = false;
    PopModUiStyle();
}

void PortModRegisterDevice(SDL_GPUDevice *pDevice)
{
    g_pModLuaGpuDevice = pDevice;
}

void PortModHudShutdownGpu()
{
    if (g_pModLuaGpuDevice) {
        for (int32 i = 0; i < g_ModLua.lHudImageCount; i++) {
            if (g_ModLua.aHudImages[i].pTexture) {
                ModDropDecals(g_ModLua.aHudImages[i].pTexture);
                SDL_ReleaseGPUTexture(g_pModLuaGpuDevice, g_ModLua.aHudImages[i].pTexture);
            }
        }
    }
    SDL_zero(g_ModLua.aHudImages);
    g_ModLua.lHudImageCount = 0;
    ItemSilhouetteShutdown(g_pModLuaGpuDevice);
}

bool PortModHudElementHidden(int32 lElement)
{
    if (!g_ModLua.L || lElement < 0 || lElement >= MOD_HUD_COUNT)
        return false;
    return g_ModLua.abHudHidden[lElement];
}

bool PortModGetAtmosphere(SModAtmosphere *pOut)
{
    if (!pOut || !g_ModLua.Atmosphere.bActive)
        return false;
    *pOut = g_ModLua.Atmosphere;
    return true;
}

bool ModRuntimeHudWanted()
{
    if (!g_ModLua.L)
        return false;
    if (ModLuaHoldCover() > 0.0f || ModLuaViewShown())
        return true;
    if (g_ModLua.bUiVisible || g_ModLua.bConsoleOpen || g_ModLua.lWeatherType || g_ModLua.bBlackout || g_ModLua.bFlashlight ||
        g_ModLua.fDialogTimer > 0.0f || g_ModLua.lNearestAction >= 0 || g_ModLua.Shader.ePreset == MOD_SHADER_CRT ||
        ModContractsActive() != 0)
        return true;
    for (int32 i = 0; i < MOD_LUA_MAX_AI_TAGS; i++) {
        if (g_ModLua.aAiTags[i].bActive && (g_ModLua.aAiTags[i].bEnforcer || g_ModLua.aAiTags[i].bAlly))
            return true;
    }
    for (int32 i = 0; i < MOD_LUA_MAX_GHOSTS; i++) {
        if (g_ModLua.aGhosts[i].bActive)
            return true;
    }
    return ModLuaHasListeners("hud_draw") || ModLuaHasListeners("ui_draw");
}

static const luaL_Reg s_aObmDraw3dFunctions[] = OBM_REG_s_aObmDraw3dFunctions;

static const luaL_Reg s_aObmLightsFunctions[] = OBM_REG_s_aObmLightsFunctions;

static const luaL_Reg s_aObmFxFunctions[] = OBM_REG_s_aObmFxFunctions;

static const luaL_Reg s_aObmTimeFunctions[] = OBM_REG_s_aObmTimeFunctions;

static const luaL_Reg s_aObmShaderFunctions[] = OBM_REG_s_aObmShaderFunctions;

static const luaL_Reg s_aObmPropsFunctions[] = OBM_REG_s_aObmPropsFunctions;

static const luaL_Reg s_aObmAtmosphereFunctions[] = OBM_REG_s_aObmAtmosphereFunctions;

static const luaL_Reg s_aObmInputFunctions[] = OBM_REG_s_aObmInputFunctions;

static const luaL_Reg s_aObmModelsFunctions[] = OBM_REG_s_aObmModelsFunctions;

// Adds this file's namespaces to the obm table on top of the stack.
void ModLuaRegisterPresentation(lua_State *L)
{
    ModLuaRegisterCamera(L);
    ModLuaRegisterAudio(L);
    ModLuaAddNamespace(L, "draw3d", s_aObmDraw3dFunctions);
    ModLuaAddNamespace(L, "lights", s_aObmLightsFunctions);
    ModLuaAddNamespace(L, "fx", s_aObmFxFunctions);
    ModLuaAddNamespace(L, "time", s_aObmTimeFunctions);

    ModLuaAddNamespace(L, "shader", s_aObmShaderFunctions);
    ModLuaAddNamespace(L, "props", s_aObmPropsFunctions);
    ModLuaAddNamespace(L, "atmosphere", s_aObmAtmosphereFunctions);

    ModLuaAddNamespace(L, "input", s_aObmInputFunctions);
    ModLuaAddNamespace(L, "models", s_aObmModelsFunctions);
    ModLuaRegisterHud(L);
}
