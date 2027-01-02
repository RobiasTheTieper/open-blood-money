// The game's own screens around a standalone level. The scene names OBM_premission,
// OBM_postmission and OBM_News are served from the player's installation, and
// world/front.cpp takes the mission's pictures out of them. The level's texts
// are in a table that the locale lookup asks before the scene's own.
#include "engine/mods/_sdl/modfront.h"
#include "engine/mods/_sdl/modluastate.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modworld.h"
#include "engine/mods/_sdl/modzip.h"
#include "engine/mods/_sdl/world/worldreader.h"
#include "engine/audio/soundengine/_sdl/soundsdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/sysfilesdl.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/filesystem.h"
#include "engine/zstdlib/iozip.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include <SDL3/SDL.h>

namespace {

// As the locale table stores an entry: the flags byte, then the text.
enum { ENTRY_TEXT = 1 };

struct Entry {
    char *key, *data;
};
Entry *s_texts;
int s_textCount, s_textRoom;

struct Slot {
    char name[24], file[256];
};
Slot s_pictures[16];
int s_pictureCount;

enum { MAX_PARTS = 32 };
char s_voices[MAX_PARTS][256];
int s_part;

int s_rewards[6];

int s_uses;
bool s_newspaper;
bool s_previewing;
char s_mod[sizeof(SModLevelDef::szModId)], s_level[sizeof(SModLevelDef::szId)];

const char VOICE[] = "obm.briefing";

// The registry's keys: who builds the screens of a mod, and what a preview found.
const char BUILDERS[] = "obm.front.builders", DEFINED_API[] = "obm.front.api", DEFINED_MISSION[] = "obm.front.mission";

// The key as the lookup reads it: no slash before it, and never two of them.
void Normalize(const char *key, char *out, size_t size)
{
    size_t n = 0;
    while (*key == '/')
        ++key;
    for (; *key && n + 1 < size; ++key)
        if (*key != '/' || !n || out[n - 1] != '/')
            out[n++] = *key;
    out[n] = 0;
}

Entry *Find(const char *key)
{
    for (int i = 0; i < s_textCount; ++i)
        if (!SDL_strcasecmp(s_texts[i].key, key))
            return &s_texts[i];
    return 0;
}

// The game's own texts are UTF-8 too.
char *GameText(const char *text)
{
    char *data = static_cast<char *>(SDL_malloc(SDL_strlen(text) + 2)), *out = data;
    if (!data)
        return 0;
    *out++ = ENTRY_TEXT;
    for (; *text; ++text)
        if (*text != '\r')
            *out++ = *text;
    *out = 0;
    return data;
}

void Clear()
{
    for (int i = 0; i < s_textCount; ++i) {
        SDL_free(s_texts[i].key);
        SDL_free(s_texts[i].data);
    }
    SDL_free(s_texts);
    s_texts = 0;
    s_textCount = s_textRoom = 0;
    s_pictureCount = 0;
    SDL_zeroa(s_voices);
    SDL_zeroa(s_rewards);
    s_uses = 0;
    s_newspaper = true;
    s_mod[0] = s_level[0] = 0;
}

const SModPackage *Package()
{
    for (int32 i = 0; i < ModManagerActiveOrderCount(); ++i) {
        const SModInfo *mod = ModManagerActiveOrderGet(i);
        if (mod && !SDL_strcmp(mod->szId, s_mod))
            return mod->pPackage;
    }
    return 0;
}

// A file beside the mission file, or else in the mod.
bool Locate(const char *name, char *out, size_t size)
{
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    const SModPackage *package = Package();
    if (!level || !package)
        return false;
    const char *end = SDL_strrchr(level->szMission, '/');
    if (end) {
        SDL_snprintf(out, size, "%.*s/%s", static_cast<int>(end - level->szMission), level->szMission, name);
        if (ModPackageHasFile(package, out))
            return true;
    }
    SDL_strlcpy(out, name, size);
    return ModPackageHasFile(package, out);
}

// The scenes and where they come from. The names are equally long.
struct Scene {
    const char *name, *archive, *folder;
    bool (*build)(const World::Host &host);
    const char *windows; // the file of windows that can be patched too
};
const Scene s_scenes[] = {
    { "OBM_premission.", "M01_premission", "M01", World::BuildBriefing, "menu/briefing.xml" },
    { "OBM_postmission.", "M01_postmission", "M01", World::BuildDebriefing, "menu/postmiss.xml" },
    { "OBM_news.", "M13_news", "M13", World::BuildNewspaper, 0 },
};

struct Buffer {
    const char *name;
    uint8 *data;
    size_t size;
} s_buffers[] = { { "GMS" }, { "BUF" }, { "PRP" }, { "PRM" }, { "TEX" }, { "XML" } };
const Scene *s_built;

// The archives a screen is put together from.
FsZip_t *s_source;
char s_sourceName[24];

void CloseSource()
{
    if (!s_source)
        return;
    PcDataReleaseArchive(s_source);
    s_source->unloadFS();
    delete s_source;
    s_source = 0;
}

uint8 *Read(const char *ext, const char *archive, size_t *size)
{
    char path[80];
    if (!s_source || SDL_strcmp(s_sourceName, archive)) {
        CloseSource();
        SDL_snprintf(path, sizeof(path), "host0:SCENES\\%.3s\\%s.zip", archive, archive);
        MYSTR file = DiscFileName(path);
        FsZip_t *source = new FsZip_t;
        if (!source->initFS(file, IOFS_READONLY)) {
            delete source;
            return 0;
        }
        s_source = source;
        SDL_strlcpy(s_sourceName, archive, sizeof(s_sourceName));
    }
    // A whole name is of a file beside the scene's own.
    if (SDL_strchr(ext, '.'))
        SDL_strlcpy(path, ext, sizeof(path));
    else
        SDL_snprintf(path, sizeof(path), "Scenes\\%.3s\\%s.%s", archive, archive, ext);
    return ModWorldReadMember(s_source, path, ext, size);
}

uint8 *Allocate(const char *name, size_t size)
{
    for (Buffer &b : s_buffers) {
        if (SDL_strcmp(name, b.name) || b.data || !size)
            continue;
        b.data = static_cast<uint8 *>(SDL_malloc(size));
        b.size = size;
        return b.data;
    }
    return 0;
}

const char *HostText(const char *key)
{
    const char *data = ModFrontText(key);
    return data ? data + 1 : 0;
}

bool Build(const Scene &scene)
{
    ModFrontRelease();
    const World::Host host = { Read, Allocate, 0, [](int) { return true; }, 0, ModFrontPicture, HostText, ModFrontBriefingUnit };
    const uint64 start = SDL_GetTicks();
    const bool ok = scene.build(host);
    CloseSource();
    if (!ok) {
        SDL_Log("world: %s: %s", scene.archive, SDL_GetError());
        ModFrontRelease();
        return false;
    }
    s_built = &scene;
    SDL_Log("mods: the level's screen stands in %s (%d ms)", scene.archive, static_cast<int>(SDL_GetTicks() - start));
    return true;
}

// Lua: what a mission's screens show.

int SetText(lua_State *L)
{
    const char *key = luaL_checkstring(L, 1);
    ModFrontSetText(key, luaL_optstring(L, 2, 0));
    return 0;
}

int SetPicture(lua_State *L)
{
    const char *slot = luaL_checkstring(L, 1), *name = luaL_optstring(L, 2, 0);
    int i = 0;
    while (i < s_pictureCount && SDL_strcmp(s_pictures[i].name, slot))
        ++i;
    char file[256] = "";
    const bool found = name && Locate(name, file, sizeof(file));
    if (name && !found)
        SDL_Log("mods: %s: no picture %s", s_mod, name);
    if (i == s_pictureCount) {
        if (!found || i == static_cast<int>(SDL_arraysize(s_pictures)))
            return 0;
        SDL_strlcpy(s_pictures[s_pictureCount++].name, slot, sizeof(s_pictures[0].name));
    }
    SDL_strlcpy(s_pictures[i].file, file, sizeof(s_pictures[0].file));
    lua_pushboolean(L, found);
    return 1;
}

int SetVoice(lua_State *L)
{
    const lua_Integer part = luaL_checkinteger(L, 1);
    luaL_argcheck(L, part >= 1 && part <= MAX_PARTS, 1, "no such part of the briefing");
    char *file = s_voices[part - 1];
    file[0] = 0;
    const char *name = luaL_optstring(L, 2, 0);
    if (name && !Locate(name, file, sizeof(s_voices[0]))) {
        SDL_Log("mods: %s: no recording %s", s_mod, name);
        file[0] = 0;
    }
    return 0;
}

int SetReward(lua_State *L)
{
    const lua_Integer objective = luaL_checkinteger(L, 1);
    luaL_argcheck(L, objective >= 1 && objective <= SDL_arraysize(s_rewards), 1, "no such objective");
    const lua_Integer dollars = luaL_checkinteger(L, 2);
    luaL_argcheck(L, dollars >= 0 && dollars <= 10000000, 2, "a reward of 0 to 10000000 expected");
    s_rewards[objective - 1] = static_cast<int>(dollars);
    return 0;
}

int SetUse(lua_State *L)
{
    s_uses = 0;
    if (lua_toboolean(L, 1))
        s_uses |= MOD_FRONT_BRIEFING;
    if (lua_toboolean(L, 2))
        s_uses |= MOD_FRONT_RESULTS;
    return 0;
}

int SetNewspaper(lua_State *L)
{
    s_newspaper = lua_toboolean(L, 1) != 0;
    return 0;
}

int SetBuilder(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (lua_getfield(L, LUA_REGISTRYINDEX, BUILDERS) != LUA_TTABLE) {
        lua_pop(L, 1);
        lua_newtable(L);
        lua_newtable(L);
        lua_pushliteral(L, "k");
        lua_setfield(L, -2, "__mode");
        lua_setmetatable(L, -2);
        lua_pushvalue(L, -1);
        lua_setfield(L, LUA_REGISTRYINDEX, BUILDERS);
    }
    lua_pushvalue(L, 1);
    lua_pushvalue(L, 2);
    lua_rawset(L, -3);
    return 0;
}

// Runs protected, after the mission file.
int BuildDefined(lua_State *L)
{
    lua_getfield(L, LUA_REGISTRYINDEX, DEFINED_API);
    if (!lua_istable(L, -1))
        return 0;
    lua_getfield(L, LUA_REGISTRYINDEX, DEFINED_MISSION);
    ModFrontBuild(L, 1, 2, "briefing");
    return 0;
}

void Forget(lua_State *L)
{
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, DEFINED_API);
    lua_pushnil(L);
    lua_setfield(L, LUA_REGISTRYINDEX, DEFINED_MISSION);
}

} // namespace

void ModFrontPushLibrary(lua_State *L)
{
    static const luaL_Reg functions[] = { { "builder", SetBuilder }, { "newspaper", SetNewspaper }, { "picture", SetPicture }, { "reward", SetReward },
        { "text", SetText }, { "use", SetUse }, { "voice", SetVoice }, { 0, 0 } };
    luaL_newlib(L, functions);
}

void ModFrontDefined(lua_State *L, int api, int mission)
{
    if (!s_previewing)
        return;
    lua_pushvalue(L, api);
    lua_setfield(L, LUA_REGISTRYINDEX, DEFINED_API);
    lua_pushvalue(L, mission);
    lua_setfield(L, LUA_REGISTRYINDEX, DEFINED_MISSION);
}

void ModFrontBuild(lua_State *L, int api, int mission, const char *stage)
{
    if (!s_level[0])
        return;
    api = lua_absindex(L, api);
    mission = lua_absindex(L, mission);
    luaL_checkstack(L, 5, 0);
    const int top = lua_gettop(L);
    if (lua_getfield(L, LUA_REGISTRYINDEX, BUILDERS) == LUA_TTABLE) {
        lua_pushvalue(L, api);
        if (lua_rawget(L, -2) == LUA_TFUNCTION) {
            lua_pushvalue(L, mission);
            lua_pushstring(L, stage);
            lua_call(L, 2, 0);
        }
    }
    lua_settop(L, top);
}

void ModFrontPrepare()
{
    Clear();
    ModFrontRelease();
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    lua_State *L = g_ModLua.L;
    if (!L || !level || !level->szWorld[0] || !level->szMission[0])
        return;
    SDL_strlcpy(s_mod, level->szModId, sizeof(s_mod));
    SDL_strlcpy(s_level, level->szId, sizeof(s_level));
    Forget(L);
    s_previewing = true;
    ModLuaPreviewMission(*level, BuildDefined);
    s_previewing = false;
    Forget(L);
    // Better the drawn pages than a briefing that cannot open.
    if ((s_uses & MOD_FRONT_BRIEFING) && !Build(s_scenes[0]))
        s_uses = 0;
    SDL_Log("mods: %s: the game's own briefing %s, results %s", s_level, s_uses & MOD_FRONT_BRIEFING ? "on" : "off",
        s_uses & MOD_FRONT_RESULTS ? "on" : "off");
}

bool ModFrontUses(EModFront part)
{
    if (!(s_uses & part))
        return false;
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    return level && !SDL_strcmp(level->szId, s_level) && !SDL_strcmp(level->szModId, s_mod);
}

bool ModFrontNewspaper()
{
    return s_newspaper;
}

bool ModFrontScene()
{
    const char *scene = s_uses && g_pEngineData ? g_pEngineData->GetSceneName() : 0;
    if (!scene)
        return false;
    for (const Scene &entry : s_scenes) {
        const size_t length = SDL_strlen(entry.name) - 1;
        const char *match = SDL_strcasestr(scene, "OBM_");
        if (match && !SDL_strncasecmp(match, entry.name, length) && (!match[length] || match[length] == '.'))
            return true;
    }
    return false;
}

const char *ModFrontResource(const char *path, char *out, size_t capacity)
{
    if (!path || !s_uses)
        return path;
    for (const Scene &scene : s_scenes) {
        const char *match = SDL_strcasestr(path, scene.name);
        if (!match || match - path < 4 || SDL_strncasecmp(match - 4, "OBM", 3) || (match[-1] != '/' && match[-1] != '\\') ||
            SDL_strlen(path) >= capacity)
            continue;
        SDL_strlcpy(out, path, capacity);
        SDL_memcpy(out + (match - path) - 4, scene.folder, 3);
        SDL_memcpy(out + (match - path), scene.folder, 3);
        return out;
    }
    return path;
}

// The files of windows have the same names in every scene.
static bool InScene(const Scene &scene)
{
    const char *current = g_pEngineData ? g_pEngineData->GetSceneName() : 0;
    char name[24];
    SDL_strlcpy(name, scene.name, SDL_strlen(scene.name));
    return current && SDL_strcasestr(current, name);
}

const uint8 *ModFrontMember(const char *path, size_t *size)
{
    if (!path || !s_uses)
        return 0;
    for (const Scene &scene : s_scenes) {
        const char *file = SDL_strcasestr(path, scene.archive), *kind = 0;
        const size_t length = SDL_strlen(scene.archive);
        if (file && file[length] == '.')
            kind = file + length + 1;
        else if (scene.windows && InScene(scene) && SDL_strlen(path) >= SDL_strlen(scene.windows) &&
            !SDL_strcasecmp(path + SDL_strlen(path) - SDL_strlen(scene.windows), scene.windows))
            kind = "XML";
        if (!kind)
            continue;
        for (Buffer &b : s_buffers) {
            if (SDL_strcasecmp(kind, b.name))
                continue;
            if (s_built != &scene && !Build(scene)) {
                // Nothing of the mission it comes from may be seen instead.
                LauncherRequestReturn();
                g_pSysInterface->m_bQuit = true;
                return 0;
            }
            *size = b.size;
            return b.data;
        }
    }
    return 0;
}

void ModFrontRelease()
{
    for (Buffer &b : s_buffers) {
        SDL_free(b.data);
        b.data = 0;
        b.size = 0;
    }
    s_built = 0;
}

char *ModFrontText(const char *key)
{
    if (!s_textCount || !key)
        return 0;
    char name[200];
    Normalize(key, name, sizeof(name));
    Entry *entry = Find(name);
    return entry ? entry->data : 0;
}

int ModFrontReward(int objective)
{
    return objective >= 1 && objective <= static_cast<int>(SDL_arraysize(s_rewards)) ? s_rewards[objective - 1] : 0;
}

void ModFrontSetText(const char *key, const char *text)
{
    char name[200];
    Normalize(key, name, sizeof(name));
    Entry *entry = Find(name);
    if (!text) {
        if (entry) {
            SDL_free(entry->key);
            SDL_free(entry->data);
            *entry = s_texts[--s_textCount];
        }
        return;
    }
    char *data = GameText(text);
    if (!data)
        return;
    if (!entry) {
        if (s_textCount == s_textRoom) {
            const int room = s_textRoom ? s_textRoom * 2 : 64;
            Entry *grown = static_cast<Entry *>(SDL_realloc(s_texts, room * sizeof(Entry)));
            if (!grown) {
                SDL_free(data);
                return;
            }
            s_texts = grown;
            s_textRoom = room;
        }
        entry = &s_texts[s_textCount++];
        entry->key = SDL_strdup(name);
        entry->data = 0;
    }
    SDL_free(entry->data);
    entry->data = data;
}

// A unit is a 512th of a 4:3 picture's width and a 448th of its height. The
// briefing is a third wider on a widescreen, and otherwise the PC version's
// menus have square units (PortPcMenuCameraScale).
static double MenuUnit(bool wide)
{
    if (wide && DiscIsXbox360() && Settings().bPcHudSize)
        return 1; // the disc's own page (PrepareXenonBriefing)
    if (wide && (DiscIsXbox360() || TouchControlsActive()))
        return 14. / 9;
    return Settings().bPcHudSize ? 1 : 7. / 6;
}
// GpuView can still have the shape of the briefing before the mission while the
// level loads.
double ModFrontUnit()
{
    int width = 16, height = 9;
    SDL_GetWindowSizeInPixels(GpuWindow(), &width, &height);
    return MenuUnit(width > height * 1.45);
}
// The 360's is wide in every window (WideMenuScene in renderdllsdl.cpp).
double ModFrontBriefingUnit()
{
    return DiscIsXbox360() ? MenuUnit(true) : ModFrontUnit();
}

uint8 *ModFrontPicture(const char *slot, size_t *size)
{
    const SModPackage *package = Package();
    for (int i = 0; package && i < s_pictureCount; ++i)
        if (!SDL_strcmp(s_pictures[i].name, slot) && s_pictures[i].file[0])
            return static_cast<uint8 *>(ModPackageReadFile(package, s_pictures[i].file, size));
    // Behind the results and in the newspaper, the level's own picture will do.
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    if (package && level && level->szPicture[0] && (!SDL_strcmp(slot, "Backdrop") || !SDL_strcmp(slot, "TargetPic")))
        return static_cast<uint8 *>(ModPackageReadFile(package, level->szPicture, size));
    return 0;
}

bool ModFrontHasVoice()
{
    if (!ModFrontUses(MOD_FRONT_BRIEFING))
        return false;
    for (const auto &voice : s_voices)
        if (voice[0])
            return true;
    return false;
}

// The parts that have no recording are only read.
void ModFrontPlayVoice(int part)
{
    ModFrontStopVoice();
    const SModPackage *package = Package();
    for (s_part = part; package && s_part < MAX_PARTS; ++s_part) {
        if (!s_voices[s_part][0])
            continue;
        size_t size = 0;
        void *file = ModPackageReadFile(package, s_voices[s_part], &size);
        const bool playing = file && SoundModPlayWav(file, size, 1.0f, false, VOICE);
        SDL_free(file);
        if (playing)
            return;
    }
}

bool ModFrontVoicePlaying()
{
    if (s_part >= MAX_PARTS)
        return false;
    if (!SoundModEmitterPlaying(VOICE))
        ModFrontPlayVoice(s_part + 1);
    return s_part < MAX_PARTS;
}

void ModFrontStopVoice()
{
    SoundModEmitterGain(VOICE, 0.0f, 0.0f, true);
    s_part = MAX_PARTS;
}
