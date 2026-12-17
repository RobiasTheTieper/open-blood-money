#include "engine/mods/_sdl/modluastate.h"
#include "engine/zstdlib/zmath.h"

static int LuaCameraSetFov(lua_State *L)
{
    g_ModLua.fFovScale = SDL_clamp(static_cast<float>(ModCheckFinite(L, 1)), 0.5f, 1.75f);
    return 0;
}

static int LuaCameraShake(lua_State *L)
{
    // PortModCameraFovScale's clamp lets a NaN through to the projection.
    g_ModLua.fShakeIntensity = static_cast<float>(ModCheckFinite(L, 1));
    g_ModLua.fShakeTimer = static_cast<float>(ModOptFinite(L, 2, 0.35));
    return 0;
}

// --- Full Camera Pose & 3D Override ---

static void Normalize3(float *v)
{
    const float fLength = SDL_sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (fLength > 0.000001f) {
        v[0] /= fLength;
        v[1] /= fLength;
        v[2] /= fLength;
    }
}

// The main camera's view direction and the picture's right in world space,
// unit length, from the projection the frame was drawn with (the same axes
// the port's highlights and world_to_screen use).
bool ModLuaCameraAxes(float *pForward, float *pRight)
{
    if (!HighlightCameraAxes(pForward, pRight))
        return false;
    Normalize3(pForward);
    Normalize3(pRight);
    return true;
}

static int LuaCameraGetPose(lua_State *L)
{
    float vForward[3];
    float vRight[3];
    if (!g_ModLua.bHasCamPose || !ModLuaCameraAxes(vForward, vRight)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 9);
    lua_pushnumber(L, g_ModLua.vCamPos[0]);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, g_ModLua.vCamPos[1]);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, g_ModLua.vCamPos[2]);
    lua_setfield(L, -2, "z");
    lua_pushnumber(L, vForward[0]);
    lua_setfield(L, -2, "fx");
    lua_pushnumber(L, vForward[1]);
    lua_setfield(L, -2, "fy");
    lua_pushnumber(L, vForward[2]);
    lua_setfield(L, -2, "fz");
    lua_pushnumber(L, vRight[0]);
    lua_setfield(L, -2, "rx");
    lua_pushnumber(L, vRight[1]);
    lua_setfield(L, -2, "ry");
    lua_pushnumber(L, vRight[2]);
    lua_setfield(L, -2, "rz");
    return 1;
}

static int LuaCameraSetOverride(lua_State *L)
{
    // With move_camera the pose goes into the game's main camera
    // (PortModMoveMainCamera), so it must be finite.
    const float vPos[3] = {
        static_cast<float>(ModCheckFinite(L, 1)),
        static_cast<float>(ModCheckFinite(L, 2)),
        static_cast<float>(ModCheckFinite(L, 3))
    };
    const float vTarget[3] = {
        static_cast<float>(ModCheckFinite(L, 4)),
        static_cast<float>(ModCheckFinite(L, 5)),
        static_cast<float>(ModCheckFinite(L, 6))
    };
    const float fFovScale = static_cast<float>(ModOptFinite(L, 7, 1.0));
    // move_camera: the game's main camera goes there too, so the rooms it
    // sees and the visibility follow (a free camera while the game is paused).
    bool bRenderOnly = false;
    bool bMove = false;
    float fHorizontalFov = 0.0f;
    if (lua_istable(L, 8)) {
        lua_getfield(L, 8, "render_only");
        bRenderOnly = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        lua_getfield(L, 8, "move_camera");
        bMove = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
        lua_getfield(L, 8, "horizontal_fov");
        if (lua_isnumber(L, -1)) {
            float fDegrees = static_cast<float>(lua_tonumber(L, -1));
            if (fDegrees >= 5.0f && fDegrees <= 150.0f)
                fHorizontalFov = fDegrees * SDL_PI_F / 180.0f;
        }
        lua_pop(L, 1);
    }
    g_ModLua.vCamOvPos[0] = vPos[0];
    g_ModLua.vCamOvPos[1] = vPos[1];
    g_ModLua.vCamOvPos[2] = vPos[2];
    g_ModLua.vCamOvTarget[0] = vTarget[0];
    g_ModLua.vCamOvTarget[1] = vTarget[1];
    g_ModLua.vCamOvTarget[2] = vTarget[2];
    g_ModLua.fCamOvFovScale = fFovScale;
    g_ModLua.bCamOverride = true;
    g_ModLua.bCamRenderOnly = bRenderOnly;
    g_ModLua.bCamOvMove = bMove || bRenderOnly;
    g_ModLua.fCamOvHorizontalFov = fHorizontalFov;
    return 0;
}

static int LuaCameraClearOverride(lua_State *)
{
    g_ModLua.bCamOverride = false;
    g_ModLua.bCamOvMove = false;
    g_ModLua.bCamRenderOnly = false;
    return 0;
}

float PortModCameraFovScale()
{
    float fScale = g_ModLua.fFovScale > 0.0f ? g_ModLua.fFovScale : 1.0f;
    if (g_ModLua.fShakeTimer > 0.0f) {
        float fJitter = SDL_sinf(g_ModLua.fSceneElapsed * 75.0f) * g_ModLua.fShakeIntensity * 0.004f;
        fScale = SDL_clamp(fScale + fJitter, 0.5f, 1.8f);
    }
    return fScale;
}

void PortModRecordCameraPose(const float *pCamPos3, const float *pCamMat9)
{
    if (!pCamPos3 || !pCamMat9)
        return;
    SDL_memcpy(g_ModLua.vCamPos, pCamPos3, 12);
    SDL_memcpy(g_ModLua.mCamMat, pCamMat9, 36);
    g_ModLua.bHasCamPose = true;
}

bool PortModGetCameraOverride(float *pOutPos3, float *pOutMatrix9)
{
    if (!g_ModLua.bCamOverride)
        return false;
    float vDirection[3];
    vsub(vDirection, g_ModLua.vCamOvTarget, g_ModLua.vCamOvPos);
    if (vnorm(vDirection) < 0.001f)
        return false;
    const float vUpY[3] = { 0.0f, 1.0f, 0.0f };
    const float vUpZ[3] = { 0.0f, 0.0f, 1.0f };
    createmat(pOutMatrix9, vDirection, SDL_fabsf(vDirection[1]) > 0.999f ? vUpZ : vUpY);
    v3copy(pOutPos3, g_ModLua.vCamOvPos);
    return true;
}

float PortModOverrideFov(float fFov)
{
    if (!g_ModLua.bCamOverride)
        return fFov;
    if (g_ModLua.fCamOvHorizontalFov > 0.0f)
        return g_ModLua.fCamOvHorizontalFov;
    float fScale = g_ModLua.fCamOvFovScale;
    if (fScale > 0.25f && fScale < 2.5f)
        return SDL_clamp(fFov * fScale, 0.05f, 3.0f);
    return fFov;
}

static const luaL_Reg s_aObmCameraFunctions[] = OBM_REG_s_aObmCameraFunctions;

void ModLuaRegisterCamera(lua_State *L)
{
    ModLuaAddNamespace(L, "camera", s_aObmCameraFunctions);
}
