#include "engine/mods/_sdl/modluastate.h"

namespace {
struct Breakpoint {
    char path[256];
    int line;
    char local[64], expected[96], prior[96];
    bool watch, sampled;
};
Breakpoint points[32];
bool enabled;
#if !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
bool stopCallbacks;
#endif
lua_State *paused, *stepping;
int breakDepth, maxDepth;
int Depth(lua_State *L)
{
    lua_Debug frame;
    int n = 0;
    while (lua_getstack(L, n, &frame))
        ++n;
    return n;
}
bool Match(lua_State *L, lua_Debug *frame, Breakpoint &bp)
{
    if (!bp.local[0])
        return true;
    for (int i = 1;; ++i) {
        auto name = lua_getlocal(L, frame, i);
        if (!name)
            return false;
        if (SDL_strcmp(name, bp.local)) {
            lua_pop(L, 1);
            continue;
        }
        // Inspect raw scalar values. Never run user metamethods from a hook.
        char value[96];
        if (lua_type(L, -1) == LUA_TBOOLEAN)
            SDL_strlcpy(value, lua_toboolean(L, -1) ? "true" : "false", sizeof(value));
        else if (lua_isstring(L, -1))
            SDL_strlcpy(value, lua_tostring(L, -1), sizeof(value));
        else if (lua_isnil(L, -1))
            SDL_strlcpy(value, "nil", sizeof(value));
        else
            SDL_snprintf(value, sizeof(value), "%s@%p", luaL_typename(L, -1), lua_topointer(L, -1));
        lua_pop(L, 1);
        if (!bp.watch)
            return !SDL_strcmp(value, bp.expected);
        bool changed = bp.sampled && SDL_strcmp(value, bp.prior);
        SDL_strlcpy(bp.prior, value, sizeof(bp.prior));
        bp.sampled = true;
        return changed;
    }
}
void Step(lua_State *L, int mode)
{
    stepping = mode ? L : nullptr;
    maxDepth = mode == 2 ? breakDepth : mode == 3 ? breakDepth - 1
                                                  : 0x7fffffff;
}
char selected[256], snapshot[8192];
int line = 1;
int hitLine;
char hitPath[256];

bool SetPoint(const char *path, int n, bool active, const char *local = "", const char *expected = "", bool watch = false)
{
    Breakpoint *free = nullptr;
    for (auto &bp : points) {
        if (!bp.line)
            free = &bp;
        if (bp.line == n && !SDL_strcmp(bp.path, path)) {
            bp = {};
            if (!active)
                return true;
            free = &bp;
            break;
        }
    }
    if (!active || !free || !*path || n < 1 || SDL_strlen(path) >= sizeof(free->path))
        return false;
    SDL_strlcpy(free->path, path, sizeof(free->path));
    free->line = n;
    SDL_strlcpy(free->local, local, sizeof(free->local));
    SDL_strlcpy(free->expected, expected, sizeof(free->expected));
    free->watch = watch;
    return true;
}
void Refresh()
{
    enabled = stepping != nullptr;
    for (const auto &bp : points)
        if (bp.line)
            enabled = true;
}
bool Resume(int step)
{
    if (!paused || !ModLuaBreakTask(paused, false))
        return false;
    Step(paused, step);
    paused = nullptr;
    Refresh();
    return true;
}
int LuaBreakpoint(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    auto n = luaL_checkinteger(L, 2);
    luaL_argcheck(L, n > 0 && n <= 0x7fffffff, 2, "expected positive line");
    bool active = lua_isnoneornil(L, 3) || lua_toboolean(L, 3);
    const char *local = luaL_optstring(L, 4, "");
    const char *value = luaL_optstring(L, 5, "");
    luaL_argcheck(L, SDL_strlen(local) < 64, 4, "local name too long");
    luaL_argcheck(L, SDL_strlen(value) < 96, 5, "comparison value too long");
    lua_pushboolean(L, SetPoint(path, int(n), active, local, value, lua_toboolean(L, 6)));
    Refresh();
    return 1;
}
int LuaResume(lua_State *L)
{
    int step = lua_toboolean(L, 1);
    if (lua_type(L, 1) == LUA_TSTRING) {
        const char *modes[] = { "continue", "into", "over", "out", nullptr };
        step = luaL_checkoption(L, 1, nullptr, modes);
    }
    lua_pushboolean(L, Resume(step));
    return 1;
}
int LuaSnapshot(lua_State *L)
{
    lua_pushboolean(L, paused != nullptr);
    lua_pushstring(L, snapshot);
    return 2;
}

// Cache only the visible excerpt. This also bounds the memory held after the
// debugger tab closes, even for a large source file in a compressed package.
struct Excerpt {
    char path[sizeof(selected)];
    int center, first, count;
    Uint64 refreshAt;
    char rows[11][1024];
};
Excerpt excerpt;

void ShowSource()
{
    const char *slash = SDL_strchr(selected, '/');
    if (!slash || slash - selected >= 64)
        return;
    Uint64 now = SDL_GetTicks();
    if (excerpt.center != line || SDL_strcmp(excerpt.path, selected) || now >= excerpt.refreshAt) {
        SDL_strlcpy(excerpt.path, selected, sizeof(excerpt.path));
        excerpt.center = line;
        excerpt.first = SDL_max(1, line - 5);
        excerpt.count = 0;
        excerpt.refreshAt = now + 500;
        char owner[64];
        SDL_strlcpy(owner, selected, slash - selected + 1);
        auto mod = ModLuaFindActiveMod(owner);
        if (!mod)
            return;
        size_t size = 0;
        auto bytes = static_cast<char *>(ModPackageReadFile(mod->pPackage, slash + 1, &size));
        if (!bytes)
            return;
        const char *end = bytes + size;
        int n = 1;
        for (const char *p = bytes; p < end && excerpt.count < int(SDL_arraysize(excerpt.rows)); ++n) {
            auto next = p;
            while (next < end && *next != '\n')
                ++next;
            if (n >= excerpt.first) {
                auto &row = excerpt.rows[excerpt.count++];
                size_t length = SDL_min(sizeof(row) - 1, size_t(next - p));
                SDL_memcpy(row, p, length);
                row[length] = 0;
            }
            if (next == end)
                break;
            p = next + 1;
        }
        SDL_free(bytes);
    }
    for (int i = 0; i < excerpt.count; ++i) {
        int n = excerpt.first + i;
        ImGui::PushID(n);
        if (ImGui::SmallButton(n == line ? ">" : " "))
            line = n;
        ImGui::SameLine();
        ImGui::Text("%d  %s", n, excerpt.rows[i]);
        ImGui::PopID();
    }
}
} // namespace

bool ModLuaLineEnabled() { return enabled; }
void ModLuaDebugForget(lua_State *L)
{
    if (paused == L)
        paused = nullptr;
    if (stepping == L)
        stepping = nullptr;
    Refresh();
}
void ModLuaDebugLine(lua_State *L, lua_Debug *frame)
{
    if (paused || !enabled || !lua_getinfo(L, "S", frame))
        return;
    const char *source = frame->source;
    if (!source || *source != '@' || !SDL_strcmp(source, "@obm/standard.lua"))
        return;
    ++source;
    bool stop = stepping == L && Depth(L) <= maxDepth;
    for (auto &bp : points)
        if (bp.line && (bp.watch || bp.line == frame->currentline) && !SDL_strcmp(bp.path, source) && Match(L, frame, bp))
            stop = true;
    if (!stop)
        return;
    breakDepth = Depth(L);
    hitLine = frame->currentline;
    SDL_strlcpy(hitPath, source, sizeof(hitPath));
    SDL_strlcpy(selected, source, sizeof(selected));
    line = hitLine;
    snapshot[0] = 0;
    lua_Debug info;
    for (int i = 0; i < 24 && lua_getstack(L, i, &info); ++i) {
        if (!lua_getinfo(L, "nSl", &info))
            break;
        char row[384];
        SDL_snprintf(row, sizeof(row), "%s:%d  %s\n", info.short_src, info.currentline, info.name ? info.name : "<chunk>");
        SDL_strlcat(snapshot, row, sizeof(snapshot));
        for (int j = 1; j <= 48; ++j) {
            const char *name = lua_getlocal(L, &info, j);
            if (!name)
                break;
            if (*name != '(') {
                const char *value = luaL_typename(L, -1);
                char number[64];
                if (lua_type(L, -1) == LUA_TSTRING)
                    value = lua_tostring(L, -1);
                else if (lua_isboolean(L, -1))
                    value = lua_toboolean(L, -1) ? "true" : "false";
                else if (lua_isnumber(L, -1)) {
                    SDL_snprintf(number, sizeof(number), "%.14g", double(lua_tonumber(L, -1)));
                    value = number;
                }
                SDL_snprintf(row, sizeof(row), "    %s = %.250s\n", name, value);
                SDL_strlcat(snapshot, row, sizeof(snapshot));
            }
            lua_pop(L, 1);
        }
    }
    if (lua_isyieldable(L) && ModLuaBreakTask(L, true)) {
        paused = L;
        stepping = nullptr;
        Refresh();
        lua_yield(L, 0);
        return;
    }
#if !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    // A synchronous call cannot yield through the engine stack. A native
    // modal loop keeps that stack alive without re-entering the game or Lua.
    if (stopCallbacks && SDL_WasInit(SDL_INIT_VIDEO)) {
        const SDL_MessageBoxButtonData buttons[] = {
            { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Continue" },
            { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Into" },
            { 0, 2, "Over" }, { 0, 3, "Out" }
        };
        SDL_MessageBoxData dialog = {};
        dialog.flags = SDL_MESSAGEBOX_INFORMATION;
        dialog.title = "Lua breakpoint";
        dialog.message = snapshot;
        dialog.buttons = buttons;
        dialog.numbuttons = int(SDL_arraysize(buttons));
        int action = 0;
        if (!SDL_ShowMessageBox(&dialog, &action) || action < 0)
            action = 0;
        Step(L, action);
        Refresh();
    }
#endif
}
void ModLuaDebugPanel()
{
    static char local[64], expected[96];
    static bool watch;
#if !defined(__EMSCRIPTEN__) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_IOS)
    ImGui::Checkbox("Pause synchronous callbacks in a modal dialog", &stopCallbacks);
#endif
    ImGui::InputText("Local (optional)", local, sizeof(local));
    if (*local) {
        ImGui::Checkbox("Break on change in this file", &watch);
        if (!watch)
            ImGui::InputText("Equals", expected, sizeof(expected));
    }
    ImGui::InputText("mod/scripts/main.lua", selected, sizeof(selected));
    ImGui::InputInt("Line", &line);
    line = SDL_clamp(line, 1, 10000000);
    if (ImGui::Button("Break here"))
        SetPoint(selected, line, true, local, expected, watch && *local);
    ImGui::SameLine();
    if (ImGui::Button("Continue"))
        Resume(false);
    ImGui::SameLine();
    if (ImGui::Button("Step into"))
        Resume(1);
    ImGui::SameLine();
    if (ImGui::Button("Step over"))
        Resume(2);
    ImGui::SameLine();
    if (ImGui::Button("Step out"))
        Resume(3);
    for (auto &bp : points)
        if (bp.line) {
            ImGui::PushID(&bp);
            if (ImGui::SmallButton("Remove"))
                bp = {};
            ImGui::SameLine();
            ImGui::Text("%s:%d", bp.path, bp.line);
            if (bp.local[0]) {
                ImGui::SameLine();
                ImGui::Text("%s %s %s", bp.local, bp.watch ? "changes" : "==", bp.watch ? "" : bp.expected);
            }
            ImGui::PopID();
        }
    Refresh();
    if (g_ModLua.L)
        ModLuaWatchLines(g_ModLua.L);
    if (*hitPath)
        ImGui::Text("%s  %s:%d", paused ? "Paused" : "Last hit", hitPath, hitLine);
    ImGui::TextUnformatted(snapshot);
    for (int i = 0; i < g_ModLua.lModCount; ++i) {
        auto &mod = g_ModLua.aMods[i];
        if (!*mod.szLastError)
            continue;
        ImGui::PushID(i);
        ImGui::TextWrapped("%s", mod.szLastError);
        auto file = SDL_strstr(mod.szLastError, mod.szId);
        while (file && file[SDL_strlen(mod.szId)] != '/')
            file = SDL_strstr(file + 1, mod.szId);
        const char *colon = file ? SDL_strstr(file, ".lua:") : nullptr;
        if (colon && size_t(colon - file + 5) < sizeof(selected) && ImGui::SmallButton("View source")) {
            SDL_strlcpy(selected, file, colon - file + 5);
            line = SDL_max(1, SDL_atoi(colon + 5));
        }
        if (SDL_strstr(mod.szLastError, "nil value"))
            ImGui::TextWrapped("Check the symbol in API explorer and verify the object still exists.");
        if (SDL_strstr(mod.szLastError, "argument"))
            ImGui::TextWrapped("Compare the argument order and optional types with the API explorer.");
        if (SDL_strstr(mod.szLastError, "instruction limit"))
            ImGui::TextWrapped("Split the work across frames with obm.task.wait_frames(1).");
        ImGui::PopID();
    }
    ShowSource();
}
void ModLuaRegisterDebugger(lua_State *L)
{
    static const luaL_Reg debugger[] = OBM_REG_debugger;
    ModLuaAddNamespace(L, "debug", debugger);
}

// A bounded calling-context tree. Sampling is opt-in and piggybacks on the
// existing instruction hook without changing the execution budget.
namespace {
struct StackSample {
    char label[144];
    int first, sibling;
    uint64 hits;
};
StackSample samples[2048];
int used = 1;
bool recording;
int CountFrame(int parent, const char *label)
{
    auto &node = samples[parent];
    int id = node.first;
    for (; id; id = samples[id].sibling)
        if (!SDL_strcmp(samples[id].label, label))
            break;
    if (!id) {
        if (used == int(SDL_arraysize(samples)))
            return 0;
        id = used++;
        samples[id].sibling = node.first;
        node.first = id;
        SDL_strlcpy(samples[id].label, label, sizeof(samples[id].label));
    }
    ++samples[id].hits;
    return id;
}
void DrawStack(int parent, float x, float y, float width, int depth)
{
    const float h = ImGui::GetTextLineHeightWithSpacing() + 3;
    auto draw = ImGui::GetWindowDrawList();
    for (int id = samples[parent].first; id; id = samples[id].sibling) {
        const auto &s = samples[id];
        float w = width * float(double(s.hits) / double(samples[parent].hits));
        if (w >= 1) {
            ImVec2 a(x, y), b(x + w - 1, y + h - 1);
            draw->AddRectFilled(a, b, IM_COL32(140 + (id % 5) * 20, 55 + (depth % 6) * 16, 40, 255));
            if (w > 12) {
                draw->PushClipRect(a, b, true);
                draw->AddText(ImVec2(x + 3, y + 1), IM_COL32_WHITE, s.label);
                draw->PopClipRect();
            }
            if (ImGui::IsMouseHoveringRect(a, b))
                ImGui::SetTooltip("%s\n%.2f%% of samples", s.label, 100.0 * double(s.hits) / samples[0].hits);
            DrawStack(id, x, y + h, w, depth + 1);
        }
        x += w;
    }
}
}
void ModLuaCollectStack(lua_State *L)
{
    if (!recording)
        return;
    samples[0].hits++;
    int parent = CountFrame(0, g_ModLua.szCurrentModId);
    lua_Debug stack[16];
    int n = 0;
    while (n < 16 && lua_getstack(L, n, &stack[n]))
        ++n;
    while (parent && n > 0) {
        auto &frame = stack[--n];
        if (!lua_getinfo(L, "Sn", &frame))
            continue;
        char label[144];
        SDL_snprintf(label, sizeof(label), "%s:%d %s", frame.short_src, frame.linedefined, frame.name ? frame.name : "");
        parent = CountFrame(parent, label);
    }
}
void ModLuaFlamePanel()
{
    ImGui::Checkbox("Sample Lua stacks", &recording);
    ImGui::SameLine();
    if (ImGui::Button("Reset samples")) {
        SDL_zeroa(samples);
        used = 1;
    }
    ImGui::Text("%llu instruction samples, %d paths", static_cast<unsigned long long>(samples[0].hits), used - 1);
    if (used == int(SDL_arraysize(samples)))
        ImGui::TextDisabled("Path limit reached. Reset to collect new paths.");
    auto p = ImGui::GetCursorScreenPos();
    float width = ImGui::GetContentRegionAvail().x;
    DrawStack(0, p.x, p.y, width, 0);
    ImGui::Dummy(ImVec2(width, 17 * (ImGui::GetTextLineHeightWithSpacing() + 3)));
}
