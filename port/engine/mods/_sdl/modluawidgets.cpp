#include "engine/mods/_sdl/modglb.h"
#include "engine/mods/_sdl/modluastate.h"

namespace {
int Image(lua_State *L)
{
    const auto id = luaL_checkinteger(L, 1);
    if (!g_ModLua.bInUiDraw || id <= 0 || id > g_ModLua.lHudImageCount)
        return 0;
    auto &image = g_ModLua.aHudImages[id - 1];
    if (image.pTexture)
        ImGui::Image((ImTextureID)(intptr_t)image.pTexture,
            ImVec2(float(ModOptFinite(L, 2, image.lWidth)), float(ModOptFinite(L, 3, image.lHeight))));
    return 0;
}

int UnloadImage(lua_State *L)
{
    auto id = luaL_checkinteger(L, 1);
    bool ok = false;
    if (!g_ModLua.bInUiDraw && !g_ModLua.bInHudDraw && id > 0 && id <= g_ModLua.lHudImageCount) {
        auto &image = g_ModLua.aHudImages[id - 1];
        if (!SDL_strcmp(image.szOwner, g_ModLua.szCurrentModId) && !image.bSnapshot) {
            if (g_pModLuaGpuDevice && image.pTexture) {
                ModDropDecals(image.pTexture);
                SDL_ReleaseGPUTexture(g_pModLuaGpuDevice, image.pTexture);
            }
            SDL_zero(image);
            ok = true;
        }
    }
    lua_pushboolean(L, ok);
    return 1;
}

int Colored(lua_State *L)
{
    auto color = luaL_checkinteger(L, 1);
    auto text = luaL_checkstring(L, 2);
    if (g_ModLua.bInUiDraw)
        ImGui::TextColored(ImVec4(((color >> 16) & 255) / 255.f, ((color >> 8) & 255) / 255.f, (color & 255) / 255.f, 1.f), "%s", text);
    return 0;
}

// Validate before entering an ImGui scope. No Lua callbacks run with it open.
static int Labels(lua_State *L, int index)
{
    luaL_checktype(L, index, LUA_TTABLE);
    size_t count = lua_rawlen(L, index);
    luaL_argcheck(L, count > 0 && count <= 64, index, "expected 1..64 labels");
    for (size_t i = 1; i <= count; ++i) {
        lua_rawgeti(L, index, i);
        luaL_checktype(L, -1, LUA_TSTRING);
        lua_pop(L, 1);
    }
    return int(count);
}

int Tabs(lua_State *L)
{
    auto id = luaL_checkstring(L, 1);
    int count = Labels(L, 2);
    int active = int(SDL_clamp(luaL_optinteger(L, 3, 1), 1, count));
    if (g_ModLua.bInUiDraw && ImGui::BeginTabBar(id)) {
        for (int i = 1; i <= count; ++i) {
            lua_rawgeti(L, 2, i);
            if (ImGui::BeginTabItem(lua_tostring(L, -1))) {
                active = i;
                ImGui::EndTabItem();
            }
            lua_pop(L, 1);
        }
        ImGui::EndTabBar();
    }
    lua_pushinteger(L, active);
    return 1;
}

int Table(lua_State *L)
{
    auto id = luaL_checkstring(L, 1);
    int count = Labels(L, 2);
    luaL_checktype(L, 3, LUA_TTABLE);
    if (g_ModLua.bInUiDraw && ImGui::BeginTable(id, count, ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
        for (int i = 1; i <= count; ++i) {
            lua_rawgeti(L, 2, i);
            ImGui::TableSetupColumn(lua_tostring(L, -1));
            lua_pop(L, 1);
        }
        ImGui::TableHeadersRow();
        size_t rows = lua_rawlen(L, 3);
        for (size_t row = 1; row <= rows; ++row) {
            lua_rawgeti(L, 3, row);
            if (lua_istable(L, -1)) {
                ImGui::TableNextRow();
                for (int col = 0; col < count; ++col) {
                    if (!ImGui::TableSetColumnIndex(col))
                        continue;
                    lua_rawgeti(L, -1, col + 1);
                    if (lua_type(L, -1) == LUA_TSTRING)
                        ImGui::TextUnformatted(lua_tostring(L, -1));
                    else if (lua_isnumber(L, -1))
                        ImGui::Text("%g", lua_tonumber(L, -1));
                    else if (lua_isboolean(L, -1))
                        ImGui::TextUnformatted(lua_toboolean(L, -1) ? "true" : "false");
                    lua_pop(L, 1);
                }
            }
            lua_pop(L, 1);
        }
        ImGui::EndTable();
    }
    return 0;
}
} // namespace

void ModLuaRegisterWidgets(lua_State *L)
{
    static const luaL_Reg widgets[] = OBM_REG_widgets;
    static const luaL_Reg images[] = OBM_REG_images;
    ModLuaAddNamespace(L, "ui", widgets);
    ModLuaAddNamespace(L, "hud", images);
}
