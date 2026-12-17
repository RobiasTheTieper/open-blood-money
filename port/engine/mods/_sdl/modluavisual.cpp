#include "engine/mods/_sdl/modglb.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modluaswap.h"

namespace {
struct Font {
    char owner[64];
    ImFont *font;
    ImFontAtlas *atlas;
};
Font fonts[64];

int LoadFont(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    float pixels = static_cast<float>(ModOptFinite(L, 2, 18));
    luaL_argcheck(L, pixels >= 4 && pixels <= 256, 2, "expected size from 4 to 256");
    auto atlas = ImGui::GetCurrentContext() ? ImGui::GetIO().Fonts : nullptr;
    if (!atlas || atlas->Locked)
        return 0;
    for (int i = 0; i < int(SDL_arraysize(fonts)); ++i) {
        auto &slot = fonts[i];
        if (slot.font)
            continue;
        size_t size = 0;
        auto bytes = ModVfsReadFile(path, &size);
        if (!bytes)
            return 0;
        if (size < 100 || size > 0x7fffffff || (SDL_memcmp(bytes, "\0\1\0\0", 4) && SDL_memcmp(bytes, "OTTO", 4))) {
            SDL_free(bytes);
            return 0;
        }
        void *owned = ImGui::MemAlloc(size);
        SDL_memcpy(owned, bytes, size);
        SDL_free(bytes);
        slot.font = atlas->AddFontFromMemoryTTF(owned, int(size), pixels);
        if (!slot.font)
            return 0;
        slot.atlas = atlas;
        SDL_strlcpy(slot.owner, g_ModLua.szCurrentModId, sizeof(slot.owner));
        lua_pushinteger(L, i + 1);
        return 1;
    }
    return 0;
}

int Label(lua_State *L)
{
    auto font = ModLuaFont(luaL_checkinteger(L, 1));
    const char *text = luaL_checkstring(L, 2);
    float size = static_cast<float>(ModOptFinite(L, 3, 0));
    if (font && g_ModLua.bInUiDraw) {
        ImGui::PushFont(font, size > 0 ? size : font->LegacySize);
        ImGui::TextUnformatted(text);
        ImGui::PopFont();
    }
    return 0;
}
int Focus(lua_State *)
{
    if (g_ModLua.bInUiDraw)
        ImGui::SetKeyboardFocusHere();
    return 0;
}
int Drag(lua_State *L)
{
    const char *kind = luaL_checkstring(L, 1);
    size_t size;
    const char *data = luaL_checklstring(L, 2, &size);
    luaL_argcheck(L, *kind && SDL_strlen(kind) < 32, 1, "invalid payload type");
    if (g_ModLua.bInUiDraw && ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(kind, data, size);
        ImGui::TextUnformatted(data, data + size);
        ImGui::EndDragDropSource();
    }
    return 0;
}
int Drop(lua_State *L)
{
    const char *kind = luaL_checkstring(L, 1);
    if (!g_ModLua.bInUiDraw || !ImGui::BeginDragDropTarget())
        return 0;
    auto payload = ImGui::AcceptDragDropPayload(kind);
    ImGui::EndDragDropTarget();
    if (!payload)
        return 0;
    lua_pushlstring(L, static_cast<const char *>(payload->Data), payload->DataSize);
    return 1;
}

bool Project(const float *point, ImVec2 &out)
{
    float x, y, depth;
    if (!HighlightProject(point, &x, &y, &depth))
        return false;
    auto &view = g_ModLua.HudPicture;
    out = ImVec2(view.fX + view.ProjectX(x), view.fY + view.ProjectY(y));
    return true;
}
// Screen-space drag handles projected from the selected point. Keep the
// original projected axis while dragging, so rounding cannot cause drift.
// Read the entire style before pushing anything. Callback errors unwind both stacks.
int Styled(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    const char *names[] = { "text", "button", "hover", "active", "background" };
    const ImGuiCol slots[] = { ImGuiCol_Text, ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_WindowBg };
    int colors[SDL_arraysize(names)];
    for (int i = 0; i < int(SDL_arraysize(names)); i++) {
        lua_getfield(L, 1, names[i]);
        lua_Integer value = luaL_optinteger(L, -1, -1);
        luaL_argcheck(L, value >= -1 && value <= 0xffffff, 1, "expected RGB colour");
        colors[i] = int(value);
        lua_pop(L, 1);
    }
    lua_getfield(L, 1, "rounding");
    float rounding = static_cast<float>(ModOptFinite(L, -1, -1));
    luaL_argcheck(L, rounding >= -1 && rounding <= 100, 1, "invalid rounding");
    lua_settop(L, 2);
    if (!g_ModLua.bInUiDraw)
        return 0;
    int count = 0;
    for (int i = 0; i < int(SDL_arraysize(names)); i++) {
        int c = colors[i];
        if (c < 0)
            continue;
        ImGui::PushStyleColor(slots[i], IM_COL32(c >> 16, (c >> 8) & 255, c & 255, 255));
        count++;
    }
    if (rounding >= 0)
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, rounding);
    int status = lua_pcall(L, 0, LUA_MULTRET, 0);
    if (rounding >= 0)
        ImGui::PopStyleVar();
    ImGui::PopStyleColor(count);
    if (status != LUA_OK)
        return lua_error(L);
    return lua_gettop(L) - 1;
}

int Transform(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    float v[4];
    for (int i = 0; i < 4; i++)
        v[i] = float(ModCheckFinite(L, 2 + i));
    float grid = float(ModOptFinite(L, 6, 0)), turn = float(ModOptFinite(L, 7, 0));
    bool changed = false;
    ImVec2 origin;
    if (g_ModLua.bInUiDraw && ImGui::GetCurrentContext() && Project(v, origin)) {
        auto draw = ImGui::GetForegroundDrawList();
        auto mouse = ImGui::GetMousePos();
        auto storage = ImGui::GetStateStorage();
        ImGui::PushID(g_ModLua.szCurrentModId);
        ImGui::PushID(name);
        auto key = ImGui::GetID("axis");
        int axis = storage->GetInt(key, -1);
        if (!ImGui::IsMouseDown(0))
            axis = -1;
        ImU32 colors[] = { IM_COL32(255, 91, 81, 255), IM_COL32(100, 233, 118, 255), IM_COL32(87, 160, 255, 255), IM_COL32(255, 203, 57, 255) };
        const char *labels[] = { "X", "Y", "Z", "Yaw" };
        for (int i = 0; i < 4; i++) {
            ImVec2 tip;
            float dx = 1, dy = 0, scale = 1;
            if (i < 3) {
                float p[] = { v[0], v[1], v[2] };
                p[i] += 50;
                if (!Project(p, tip))
                    continue;
                dx = tip.x - origin.x;
                dy = tip.y - origin.y;
                float length = SDL_sqrtf(dx * dx + dy * dy);
                if (length < 0.05f)
                    continue;
                dx /= length;
                dy /= length;
                scale = 50 / length;
                tip = ImVec2(origin.x + dx * 64, origin.y + dy * 64);
                draw->AddLine(origin, tip, colors[i], 3);
            } else {
                draw->AddCircle(origin, 41, colors[i], 48, 2);
                float r = v[3] * 0.017453293f;
                tip = ImVec2(origin.x + 41 * SDL_cosf(r), origin.y + 41 * SDL_sinf(r));
            }
            float x = mouse.x - tip.x, y = mouse.y - tip.y;
            bool hover = x * x + y * y <= 100 && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
            draw->AddCircleFilled(tip, (hover || axis == i) ? 9 : 6, colors[i]);
            draw->AddText(ImVec2(tip.x + 9, tip.y - 8), colors[i], labels[i]);
            if (hover && axis < 0 && ImGui::IsMouseClicked(0)) {
                axis = i;
                storage->SetFloat(key + 1, v[i]);
                storage->SetFloat(key + 2, mouse.x);
                storage->SetFloat(key + 3, mouse.y);
                storage->SetFloat(key + 4, dx * scale);
                storage->SetFloat(key + 5, dy * scale);
            }
        }
        storage->SetInt(key, axis);
        if (axis >= 0 && axis < 4) {
            float delta = (mouse.x - storage->GetFloat(key + 2)) * storage->GetFloat(key + 4) + (mouse.y - storage->GetFloat(key + 3)) * storage->GetFloat(key + 5);
            float snap = axis == 3 ? turn : grid;
            float target = storage->GetFloat(key + 1) + (snap > 0 ? SDL_roundf(delta / snap) * snap : delta);
            changed = target != v[axis];
            v[axis] = target;
        }
        ImGui::PopID();
        ImGui::PopID();
    }
    for (float value : v)
        lua_pushnumber(L, value);
    lua_pushboolean(L, changed);
    return 5;
}
int Surface(lua_State *L)
{
    auto id = luaL_checkinteger(L, 1);
    float points[4][3];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++)
            points[i][j] = static_cast<float>(ModCheckFinite(L, 2 + i * 3 + j));
    float alpha = static_cast<float>(ModOptFinite(L, 14, 1));
    if (id > 0 && id <= g_ModLua.lHudImageCount)
        ModDrawDecal(g_ModLua.aHudImages[id - 1].pTexture, points, alpha);
    return 0;
}

struct Particle { float velocity[3]; };
struct Burst {
    float start[3], radius, gravity;
    uint32 color;
    int count;
};
int DrawParticles(lua_State *L)
{
    const auto burst = static_cast<Burst *>(lua_touserdata(L, lua_upvalueindex(1)));
    float age = float(ModCheckFinite(L, 1));
    const float alpha = float(ModCheckFinite(L, 2));
    const float cycle = float(ModOptFinite(L, 3, 0));
    auto color = HudColor(burst->color, alpha);
    if (!g_ModLua.bInHudDraw || !g_ModLua.pHudDrawList)
        return 0;
    auto particles = reinterpret_cast<Particle *>(burst + 1);
    for (int i = 0; i < burst->count; ++i) {
        float p[3];
        float t = age;
        if (cycle > 0) {
            t -= cycle * i / burst->count;
            if (t < 0)
                continue;
            t = SDL_fmodf(t, cycle);
            color = HudColor(burst->color, alpha * (1.0f - t / cycle));
        }
        for (int j = 0; j < 3; ++j)
            p[j] = burst->start[j] + t * particles[i].velocity[j];
        p[1] -= 0.5f * burst->gravity * t * t;
        ImVec2 point;
        if (Project(p, point))
            g_ModLua.pHudDrawList->AddCircleFilled(point, burst->radius, color);
    }
    return 0;
}
int NewBurst(lua_State *L)
{
    luaL_checktype(L, 4, LUA_TTABLE);
    auto n = lua_rawlen(L, 4);
    luaL_argcheck(L, n > 0 && n <= 65536, 4, "expected 1 to 65536 velocities");
    float radius = float(ModOptFinite(L, 5, 2));
    float gravity = float(ModOptFinite(L, 6, 0));
    auto color = uint32(luaL_optinteger(L, 7, 0xffffff));
    auto burst = static_cast<Burst *>(lua_newuserdatauv(L, sizeof(Burst) + sizeof(Particle) * n, 0));
    burst->radius = radius;
    burst->gravity = gravity;
    burst->color = color;
    burst->count = int(n);
    auto particles = reinterpret_cast<Particle *>(burst + 1);
    for (int j = 0; j < 3; ++j)
        burst->start[j] = float(ModCheckFinite(L, 1 + j));
    const char *axis[] = { "x", "y", "z" };
    for (int i = 0; i < burst->count; ++i) {
        lua_rawgeti(L, 4, i + 1);
        luaL_checktype(L, -1, LUA_TTABLE);
        for (int j = 0; j < 3; j++) {
            lua_getfield(L, -1, axis[j]);
            particles[i].velocity[j] = float(ModCheckFinite(L, -1));
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    lua_pushcclosure(L, DrawParticles, 1);
    return 1;
}
} // namespace

ImFont *ModLuaFont(lua_Integer id)
{
    if (id <= 0 || id > lua_Integer(SDL_arraysize(fonts)) || !ImGui::GetCurrentContext())
        return nullptr;
    auto &slot = fonts[id - 1];
    return slot.atlas == ImGui::GetIO().Fonts ? slot.font : nullptr;
}
void ModLuaReleaseFonts(const char *owner)
{
    for (auto &slot : fonts)
        if (slot.font && (!owner || !SDL_strcmp(slot.owner, owner))) {
            if (ImGui::GetCurrentContext() && ImGui::GetIO().Fonts == slot.atlas && !slot.atlas->Locked)
                slot.atlas->RemoveFont(slot.font);
            slot = {};
        }
}
void ModLuaSwapFonts(const char *owner)
{
    for (auto &slot : fonts)
        if (slot.font)
            SwapLuaOwner(slot.owner, sizeof(slot.owner), owner);
}
void ModLuaRegisterVisual(lua_State *L)
{
    static const luaL_Reg visual[] = OBM_REG_visual;
    static const luaL_Reg sprites[] = OBM_REG_sprites;
    ModLuaAddNamespace(L, "ui", visual);
    ModLuaAddNamespace(L, "hud", sprites);
}
