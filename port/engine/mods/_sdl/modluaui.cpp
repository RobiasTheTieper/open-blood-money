#include "engine/mods/_sdl/modluastate.h"

static int LuaUiSetVisible(lua_State *L)
{
    auto mod = ModLuaCallerRecord();
    if (mod) {
        mod->bUiVisible = lua_toboolean(L, 1) != 0;
        ModLuaUpdateVisibility();
    }
    return 0;
}

static int LuaUiIsVisible(lua_State *L)
{
    const char *owner = luaL_optstring(L, 1, nullptr);
    auto mod = owner ? FindModRecord(owner) : nullptr;
    lua_pushboolean(L, owner ? mod && mod->bUiVisible : g_ModLua.bUiVisible);
    return 1;
}

void ModUiScopeBegin(lua_State *L, EModUiScope eScope)
{
    if (g_ModLua.lUiScopeDepth >= MOD_LUA_UI_SCOPE_DEPTH)
        luaL_error(L, "too many nested windows, popups and disabled blocks (limit %d)", MOD_LUA_UI_SCOPE_DEPTH);
    g_ModLua.aUiScopes[g_ModLua.lUiScopeDepth++] = static_cast<uint8>(eScope);
}

int32 ModUiScopeContainer()
{
    for (int32 i = g_ModLua.lUiScopeDepth - 1; i >= 0; i--) {
        if (g_ModLua.aUiScopes[i] != MOD_UI_DISABLED)
            return g_ModLua.aUiScopes[i];
    }
    return 0;
}

static void EndInnermostScope()
{
    const uint8 lScope = g_ModLua.aUiScopes[--g_ModLua.lUiScopeDepth];
    if (lScope == MOD_UI_WINDOW)
        ImGui::End();
    else if (lScope == MOD_UI_POPUP)
        ImGui::EndPopup();
    else
        ImGui::EndDisabled();
}

bool ModUiScopeEnd(EModUiScope eScope)
{
    if (ModUiScopeContainer() != eScope)
        return false;
    while (g_ModLua.aUiScopes[g_ModLua.lUiScopeDepth - 1] == MOD_UI_DISABLED)
        EndInnermostScope();
    EndInnermostScope();
    return true;
}

bool ModUiScopeEndDisabled()
{
    if (g_ModLua.lUiScopeDepth <= 0 || g_ModLua.aUiScopes[g_ModLua.lUiScopeDepth - 1] != MOD_UI_DISABLED)
        return false;
    EndInnermostScope();
    return true;
}

void ModUiScopeUnwind(int32 lDepth)
{
    while (g_ModLua.lUiScopeDepth > lDepth)
        EndInnermostScope();
}

static int LuaUiBeginWindow(lua_State *L)
{
    if (!g_ModLua.bInUiDraw) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const char *pszTitle = luaL_checkstring(L, 1);
    float x = static_cast<float>(ModOptFinite(L, 2, 32.0));
    float y = static_cast<float>(ModOptFinite(L, 3, 32.0));
    float w = static_cast<float>(ModOptFinite(L, 4, 380.0));
    float h = static_cast<float>(ModOptFinite(L, 5, 420.0));
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_FirstUseEver);
    ModUiScopeBegin(L, MOD_UI_WINDOW);
    bool bOpen = ImGui::Begin(pszTitle);
    lua_pushboolean(L, bOpen ? 1 : 0);
    return 1;
}

// An end_window without a begin_window is ignored.
static int LuaUiEndWindow(lua_State *)
{
    if (g_ModLua.bInUiDraw)
        ModUiScopeEnd(MOD_UI_WINDOW);
    return 0;
}

static int LuaUiText(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::TextUnformatted(luaL_checkstring(L, 1));
    return 0;
}

static int LuaUiSeparator(lua_State *)
{
    if (g_ModLua.bInUiDraw)
        ImGui::Separator();
    return 0;
}

// same_line([offset, spacing]): offset from the window's left edge in pixels.
static int LuaUiSameLine(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::SameLine(static_cast<float>(ModOptFinite(L, 1, 0.0)), static_cast<float>(ModOptFinite(L, 2, -1.0)));
    return 0;
}

static int LuaUiButton(lua_State *L)
{
    lua_pushboolean(L, (g_ModLua.bInUiDraw && ImGui::Button(luaL_checkstring(L, 1))) ? 1 : 0);
    return 1;
}

static int LuaUiCheckbox(lua_State *L)
{
    bool v = lua_toboolean(L, 2) != 0;
    bool ch = g_ModLua.bInUiDraw && ImGui::Checkbox(luaL_checkstring(L, 1), &v);
    lua_pushboolean(L, v ? 1 : 0);
    lua_pushboolean(L, ch ? 1 : 0);
    return 2;
}

static const luaL_Reg s_aObmUiFunctions[] = OBM_REG_s_aObmUiFunctions;

// --- obm.ui: more widgets ---

static int LuaUiTextDisabled(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::TextDisabled("%s", luaL_checkstring(L, 1));
    return 0;
}

static int LuaUiTextWrapped(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::TextWrapped("%s", luaL_checkstring(L, 1));
    return 0;
}

static int LuaUiSmallButton(lua_State *L)
{
    lua_pushboolean(L, (g_ModLua.bInUiDraw && ImGui::SmallButton(luaL_checkstring(L, 1))) ? 1 : 0);
    return 1;
}

static int LuaUiSetNextItemWidth(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::SetNextItemWidth(static_cast<float>(ModCheckFinite(L, 1)));
    return 0;
}

static int LuaUiSliderInt(lua_State *L)
{
    int v = static_cast<int>(luaL_checkinteger(L, 2));
    const int lMin = static_cast<int>(luaL_checkinteger(L, 3));
    const int lMax = static_cast<int>(luaL_checkinteger(L, 4));
    const bool bChanged = g_ModLua.bInUiDraw && ImGui::SliderInt(luaL_checkstring(L, 1), &v, lMin, lMax);
    lua_pushinteger(L, v);
    lua_pushboolean(L, bChanged ? 1 : 0);
    return 2;
}

// A slider's format string as ImGui gets it: one float conversion
// (%[flags][width][.precision]f, e or g) with any text around it, and %% for a
// percent sign. ImGui formats the value with it, so anything else ("%s", "%n")
// would read or write through the float's slot; it falls back to "%.3f".
static const char *UiFloatFormat(const char *pszFormat)
{
    int32 lConversions = 0;
    for (const char *p = pszFormat; *p; p++) {
        if (*p != '%')
            continue;
        if (p[1] == '%') {
            p++;
            continue;
        }
        p++;
        while (*p && SDL_strchr("-+ #0", *p))
            p++;
        while (SDL_isdigit(static_cast<unsigned char>(*p)))
            p++;
        if (*p == '.') {
            p++;
            while (SDL_isdigit(static_cast<unsigned char>(*p)))
                p++;
        }
        if (!*p || !SDL_strchr("fFeEgG", *p) || ++lConversions > 1)
            return "%.3f";
    }
    return lConversions == 1 ? pszFormat : "%.3f";
}

static int LuaUiSliderFloatFormat(lua_State *L)
{
    float v = static_cast<float>(ModCheckFinite(L, 2));
    const float fMin = static_cast<float>(ModCheckFinite(L, 3));
    const float fMax = static_cast<float>(ModCheckFinite(L, 4));
    const char *pszFormat = UiFloatFormat(luaL_optstring(L, 5, "%.3f"));
    const bool bChanged = g_ModLua.bInUiDraw && ImGui::SliderFloat(luaL_checkstring(L, 1), &v, fMin, fMax, pszFormat);
    lua_pushnumber(L, v);
    lua_pushboolean(L, bChanged ? 1 : 0);
    return 2;
}

// combo(label, index, { "A", "B", ... }): the chosen item's index (1-based)
// and whether it changed.
static int LuaUiCombo(lua_State *L)
{
    const char *pszLabel = luaL_checkstring(L, 1);
    int lIndex = static_cast<int>(luaL_checkinteger(L, 2)) - 1;
    luaL_checktype(L, 3, LUA_TTABLE);
    const int lCount = static_cast<int>(SDL_min(lua_rawlen(L, 3), static_cast<size_t>(64)));
    const char *apszItems[64];
    for (int i = 0; i < lCount; i++) {
        lua_rawgeti(L, 3, i + 1);
        // Strings only: the table keeps them alive while Combo reads them,
        // where a number converted here would be a new string nothing holds.
        apszItems[i] = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);
    }
    bool bChanged = false;
    if (g_ModLua.bInUiDraw && lCount > 0) {
        lIndex = SDL_clamp(lIndex, 0, lCount - 1);
        bChanged = ImGui::Combo(pszLabel, &lIndex, apszItems, lCount);
    }
    lua_pushinteger(L, lIndex + 1);
    lua_pushboolean(L, bChanged ? 1 : 0);
    return 2;
}

// input_text(label, text [, max_length=63]): the edited text and whether it
// changed this frame.
static int LuaUiInputText(lua_State *L)
{
    const char *pszLabel = luaL_checkstring(L, 1);
    char szBuffer[256];
    SDL_strlcpy(szBuffer, luaL_optstring(L, 2, ""), sizeof(szBuffer));
    const int lMax = SDL_clamp(static_cast<int>(luaL_optinteger(L, 3, 63)), 1, static_cast<int>(sizeof(szBuffer)) - 1);
    szBuffer[SDL_min(static_cast<int>(SDL_strlen(szBuffer)), lMax)] = 0;
    const bool bChanged = g_ModLua.bInUiDraw && ImGui::InputText(pszLabel, szBuffer, static_cast<size_t>(lMax) + 1);
    lua_pushstring(L, szBuffer);
    lua_pushboolean(L, bChanged ? 1 : 0);
    return 2;
}

// copy_to_clipboard(text): a seed code or a result the player can paste
// elsewhere.
static int LuaUiCopyToClipboard(lua_State *L)
{
    lua_pushboolean(L, SDL_SetClipboardText(luaL_checkstring(L, 1)) ? 1 : 0);
    return 1;
}

static int LuaUiCollapsingHeader(lua_State *L)
{
    const char *pszLabel = luaL_checkstring(L, 1);
    const bool bOpen = lua_toboolean(L, 2) != 0;
    lua_pushboolean(L, (g_ModLua.bInUiDraw && ImGui::CollapsingHeader(pszLabel, bOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0)) ? 1 : 0);
    return 1;
}

static int LuaUiOpenPopup(lua_State *L)
{
    if (g_ModLua.bInUiDraw)
        ImGui::OpenPopup(luaL_checkstring(L, 1));
    return 0;
}

static int LuaUiBeginPopup(lua_State *L)
{
    const char *pszId = luaL_checkstring(L, 1);
    if (g_ModLua.bInUiDraw)
        ModUiScopeBegin(L, MOD_UI_POPUP);
    const bool bOpen = g_ModLua.bInUiDraw && ImGui::BeginPopup(pszId);
    if (g_ModLua.bInUiDraw && !bOpen)
        g_ModLua.lUiScopeDepth--;
    lua_pushboolean(L, bOpen ? 1 : 0);
    return 1;
}

static int LuaUiEndPopup(lua_State *)
{
    if (g_ModLua.bInUiDraw)
        ModUiScopeEnd(MOD_UI_POPUP);
    return 0;
}

static int LuaUiClosePopup(lua_State *)
{
    if (g_ModLua.bInUiDraw && ModUiScopeContainer() == MOD_UI_POPUP)
        ImGui::CloseCurrentPopup();
    return 0;
}

static int LuaUiBeginDisabled(lua_State *L)
{
    if (g_ModLua.bInUiDraw) {
        ModUiScopeBegin(L, MOD_UI_DISABLED);
        ImGui::BeginDisabled(lua_isnoneornil(L, 1) || lua_toboolean(L, 1));
    }
    return 0;
}

static int LuaUiEndDisabled(lua_State *)
{
    // An end without its begin is ignored (ImGui's own stack would underflow).
    if (g_ModLua.bInUiDraw)
        ModUiScopeEndDisabled();
    return 0;
}

static const luaL_Reg s_aObmUiGameFunctions[] = OBM_REG_s_aObmUiGameFunctions;

void ModLuaRegisterUi(lua_State *L)
{
    ModLuaAddNamespace(L, "ui", s_aObmUiFunctions);
    ModLuaAddNamespace(L, "ui", s_aObmUiGameFunctions);
}
