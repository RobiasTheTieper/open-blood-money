// Runtime worlds use the engine's object, animation, physics and renderer
// loaders. Only the trusted reader below sees archive data. The mod supplies
// data, and its mission.lua runs separately in the normal mod sandbox.
#include "engine/mods/_sdl/modworld.h"
#include "engine/mods/_sdl/worldsurfaces.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modjson.h"
#include "engine/mods/_sdl/modglbparse.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/sysfilesdl.h"
#include "engine/zstdlib/filesystem.h"
#include "engine/zstdlib/iozip.h"
#include "engine/geomsextend/zfactoryproducer.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "engine/eventsbase/action.h"
#include "engine/eventsbase/scriptc.h"
#include "engine/enginedata/enginedatabase.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/system/sysinterface.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include <zlib.h>
extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

void PushJsonToLua(lua_State *L, const SModJson *pJson);
extern ZSysInterface *g_pSysInterface;

namespace {
// The menu owns input, focus, cancellation and timing. Queue the selection
// for the Lua frame so the callback can safely unregister its own action.
class WorldController;
WorldController *s_controller;
class WorldController : public ZHM3LevelControl {
public:
    WorldController() : action(0), slot(-1), message(0), escape(0), escapePending(false) {}
    ~WorldController() override
    {
        if (s_controller == this)
            s_controller = 0;
    }

    void PostInit2() override
    {
        ZHM3LevelControl::PostInit2();
        s_controller = this;
        message = g_pEngineData->RegisterZMsg("OBMUseAction", 0, 0, 0);
        escape = g_pEngineData->RegisterZMsg("OBMWorldEscape", 0, 0, 0);
    }

    bool CanHitmanOperateGenericAction(ZAction *candidate, bool &handled) override
    {
        if (action && candidate == action) {
            handled = true;
            return slot >= 0;
        }
        return ZHM3LevelControl::CanHitmanOperateGenericAction(candidate, handled);
    }

    int32 Command(ZMSG msg, void *data) override
    {
        if (escape && msg == escape) {
            escapePending = true;
            return 1;
        }
        if (message && msg == message) {
            if (slot >= 0)
                ModWorldQueueAction(slot);
            return 1;
        }
        return ZHM3LevelControl::Command(msg, data);
    }

    SModWorldFog fog = {};

    void DispatchExit()
    {
        if (escapePending) {
            escapePending = false;
            ModWorldDispatchExit(GetBaseGeom()->GetRef());
        }
    }

    bool Offer(int index, const char *label, const float *pos)
    {
        if (index < 0) {
            if (action && slot >= 0)
                action->Hide();
            slot = -1;
            return false;
        }
        if (!action) {
            ZGEOM *anchor = ZGEOM::RefToPtr(g_pEngineData->GetREFByName("ROOT\\Level\\Interaction"));
            if (!anchor)
                return false;
            action = static_cast<ZAction *>(anchor->AddEvent("ZGEOM_Action"));
            if (!action)
                return false;
            action->Initialize(label, label, AT_GENERIC, message, GetBaseGeom()->GetRef(), 0, 0, 0);
        }
        if (slot != index || SDL_strcmp(action->GetActionName(), label)) {
            action->SetNames(label, label);
            slot = index;
            action->Show();
        }
        float v[3] = {pos[0], pos[1], pos[2]};
        float matrix[9] = {1,0,0, 0,1,0, 0,0,1};
        action->GetBaseGeom()->SetRootTM(matrix, v);
        return true;
    }

private:
    ZAction *action;
    int slot;
    ZMSG message;
    ZMSG escape;
    bool escapePending;
};

// Register the generic controller without any campaign Init, triggers or music callbacks.
ZROUTCLASSINFO s_WorldClass("ZBoxPrimitive_ModWorld", sizeof(WorldController), 0, "ModWorld", "ZBoxPrimitive", 1,
    ZEventBase::ROUTCASE_FrameUpdate | ZEventBase::ROUTCASE_Command | ZEventBase::ROUTCASE_FrameUpdateWhenPaused, 0);
ZFactoryProducer<WorldController> s_WorldProducer("ModWorld", s_WorldClass);
ZFactoryProducer<WorldController> s_WorldBoxProducer("ZBoxPrimitive_ModWorld", s_WorldClass);

struct WorldBuffer {
    const char *name;
    uint8 *data;
    size_t size;
};
WorldBuffer s_buffers[] = { {"GMS"}, {"BUF"}, {"PRP"}, {"PRM"}, {"TEX"}, {"OCT"}, {"RMC"}, {"RMI"}, {"SGP"} };
IOLegacyFilesystem_t *s_archive;
FsZip_t *s_source;
char s_sourceName[16];
const SModPackage *s_package;
SModWorldZone s_zones[256];
size_t s_zoneCount;
uint64 s_finishAt;

static int RegisterZone(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    if (!name[0] || SDL_strlen(name) >= sizeof(s_zones[0].name) || s_zoneCount >= SDL_arraysize(s_zones))
        return luaL_error(L, "invalid room name or too many rooms");
    SModWorldZone &zone = s_zones[s_zoneCount++];
    SDL_strlcpy(zone.name, name, sizeof(zone.name));
    for (int i = 0; i < 6; ++i)
        zone.bounds[i] = static_cast<float>(luaL_checknumber(L, i + 2));
    return 0;
}

static void CloseSource()
{
    if (s_source) {
        PcDataReleaseArchive(s_source);
        s_source->unloadFS();
        delete s_source;
        s_source = 0;
    }
}

// Each additional mission is opened read-only, outside the game's mounted
// archives. Only installed main archives may be named by a mod.
static IOLegacyFilesystem_t *AssetSource(const char *code)
{
    if (!SDL_strcmp(code, "M01"))
        return s_archive;
    if (s_source && !SDL_strcmp(s_sourceName, code))
        return s_source;
    static const char *const codes[] = { "M00", "M02", "M03", "M04", "M05", "M06",
        "M08", "M09", "M10", "M11", "M12", "M13", "HIDEOUT" };
    for (const char *name : codes) {
        if (SDL_strcmp(name, code))
            continue;
        CloseSource();
        char path[80];
        SDL_snprintf(path, sizeof(path), "host0:SCENES\\%s\\%s_main.zip", name, name);
        MYSTR file = DiscFileName(path);
        FsZip_t *source = new FsZip_t;
        if (!source->initFS(file, IOFS_READONLY)) {
            delete source;
            return 0;
        }
        SDL_strlcpy(s_sourceName, name, sizeof(s_sourceName));
        s_source = source;
        return source;
    }
    return 0;
}

static int ReadResource(lua_State *L)
{
    const char *ext = luaL_checkstring(L, 1);
    const char *code = luaL_optstring(L, 2, "M01");
    IOLegacyFilesystem_t *source = AssetSource(code);
    if (!source)
        return luaL_error(L, "missing or invalid installed mission %s", code);
    char path[80];
    SDL_snprintf(path, sizeof(path), "Scenes\\%s\\%s_main.%s", code, code, ext);
    size_t size = 0;
    const uint8 *bytes = PcDataMember(source, path, &size);
    uint8 *raw = 0;
    if (!bytes) {
        const long length = source->GetSize(path);
        if (length <= 0 || length > 256 * 1024 * 1024)
            return luaL_error(L, "missing installed resource %s", path);
        size = length;
        raw = static_cast<uint8 *>(SDL_malloc(size));
        if (!raw || source->Load(path, raw, length, 0) != length) {
            SDL_free(raw);
            return luaL_error(L, "failed to read %s", path);
        }
        bytes = raw;
    }
    if (SDL_strcasecmp(ext, "GMS") == 0) {
        uint32 length = 0;
        if (size >= 9)
            SDL_memcpy(&length, bytes, 4);
        length = SDL_Swap32LE(length);
        uint8 *out = length && length <= 32 * 1024 * 1024 ? static_cast<uint8 *>(SDL_malloc(length)) : 0;
        bool ok = false;
        if (out && bytes[8] && size - 9 >= length) {
            SDL_memcpy(out, bytes + 9, length);
            ok = true;
        } else if (out && !bytes[8]) {
            z_stream stream = {};
            stream.next_in = const_cast<Bytef *>(bytes + 9);
            stream.avail_in = static_cast<uInt>(size - 9);
            stream.next_out = out;
            stream.avail_out = length;
            if (inflateInit2(&stream, -15) == Z_OK) {
                ok = inflate(&stream, Z_FINISH) == Z_STREAM_END && stream.total_out == length;
                inflateEnd(&stream);
            }
        }
        if (ok)
            lua_pushlstring(L, reinterpret_cast<const char *>(out), length);
        SDL_free(out);
        SDL_free(raw);
        if (!ok)
            return luaL_error(L, "invalid object resource table");
    } else {
        lua_pushlstring(L, reinterpret_cast<const char *>(bytes), size);
        SDL_free(raw);
    }
    PcDataReleaseMember(source, path);
    return 1;
}

static int ReadModel(lua_State *L)
{
    size_t size = 0;
    const char *path = luaL_checkstring(L, 1);
    uint8 *file = static_cast<uint8 *>(ModPackageReadFile(s_package, path, &size));
    const uint8 *json, *bin;
    uint32 jsonSize, binSize;
    SModJson *root = 0;
    if (size > 512 * 1024 * 1024) {
        SDL_free(file);
        return luaL_error(L, "world GLB exceeds 512 MiB: %s", path);
    }
    if (file && ModGlbSplitChunks(file, size, &json, &jsonSize, &bin, &binSize))
        root = ModJsonParse(reinterpret_cast<const char *>(json), jsonSize, 524288);
    if (!root) {
        SDL_free(file);
        return luaL_error(L, "invalid GLB %s", path);
    }
    PushJsonToLua(L, root);
    lua_pushlstring(L, reinterpret_cast<const char *>(bin), binSize);
    ModJsonFree(root);
    SDL_free(file);
    return 2;
}

static int ReadImage(lua_State *L)
{
    size_t size;
    const char *src = luaL_checklstring(L, 1, &size);
    uint32 w, h;
    if (!ModGlbPngSizeAllowed(reinterpret_cast<const uint8 *>(src), size, &w, &h))
        return luaL_error(L, "expected embedded PNG texture");
    SDL_Surface *surface = SDL_LoadPNG_IO(SDL_IOFromConstMem(src, size), true);
    SDL_Surface *rgba = surface ? SDL_ConvertSurface(surface, SDL_PIXELFORMAT_RGBA32) : 0;
    SDL_DestroySurface(surface);
    if (!rgba)
        return luaL_error(L, "cannot decode PNG");
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    lua_pushlstring(L, static_cast<const char *>(rgba->pixels), w * h * 4);
    SDL_DestroySurface(rgba);
    return 3;
}

static int Supply(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    for (WorldBuffer &b : s_buffers) {
        if (SDL_strcmp(name, b.name))
            continue;
        size_t size;
        const char *bytes = luaL_checklstring(L, 2, &size);
        // TEX is the largest member. Splice new pixels before the handle
        // directory without materialising a second full Lua string.
        const bool splice = lua_gettop(L) == 5;
        size_t headerSize = 0, insertSize = 0, tailSize = 0;
        const char *header = splice ? luaL_checklstring(L, 3, &headerSize) : 0;
        const char *insert = splice ? luaL_checklstring(L, 4, &insertSize) : 0;
        const char *tail = splice ? luaL_checklstring(L, 5, &tailSize) : 0;
        size_t offset = size;
        if (splice) {
            uint32 table;
            if (size < 16 || headerSize != 16)
                return luaL_error(L, "invalid texture table");
            SDL_memcpy(&table, bytes + 4, sizeof(table));
            offset = SDL_Swap32LE(table);
            if (offset > size || offset < headerSize)
                return luaL_error(L, "invalid texture offset");
        }
        const size_t total = size + insertSize + tailSize;
        // The spliced TEX includes the original resource and the world's
        // decoded pixels. Keep the existing bound on all other members.
        const size_t limit = (splice ? 448u : 256u) * 1024 * 1024;
        if (b.data || !size || total > limit || !(b.data = static_cast<uint8 *>(SDL_malloc(total))))
            return luaL_error(L, "invalid scene buffer %s", name);
        b.size = total;
        SDL_memcpy(b.data, bytes, offset);
        if (splice) {
            SDL_memcpy(b.data, header, headerSize);
            SDL_memcpy(b.data + offset, insert, insertSize);
            SDL_memcpy(b.data + offset + insertSize, bytes + offset, size - offset);
            SDL_memcpy(b.data + size + insertSize, tail, tailSize);
        }
        return 0;
    }
    return luaL_error(L, "unknown scene buffer %s", name);
}

static const char s_reader[] =
#include "engine/mods/_sdl/world/objects.inc"
#include "engine/mods/_sdl/world/model.inc"
#include "engine/mods/_sdl/world/navigation.inc"
#include "engine/mods/_sdl/world/assets.inc"
#include "engine/mods/_sdl/world/geometry.inc"
#include "engine/mods/_sdl/world/world.inc"
;

SDL_AtomicInt s_cancelPreparation;
SDL_AtomicInt s_preparationPercent;

int ReportProgress(lua_State *L)
{
    SDL_SetAtomicInt(&s_preparationPercent, static_cast<int>(luaL_checknumber(L, 1)));
    return 0;
}

void CheckPreparation(lua_State *L, lua_Debug *)
{
    if (SDL_GetAtomicInt(&s_cancelPreparation))
        luaL_error(L, "world preparation cancelled");
}

bool ReadWorld(const SModLevelDef &level)
{
    s_zoneCount = 0;
    s_finishAt = 0;
    s_package = 0;
    for (int32 i = 0; i < ModManagerActiveOrderCount(); ++i) {
        const SModInfo *mod = ModManagerActiveOrderGet(i);
        if (mod && !SDL_strcmp(mod->szId, level.szModId))
            s_package = mod->pPackage;
    }
    lua_State *L = luaL_newstate();
    if (!L || !s_package) {
        if (L)
            lua_close(L);
        return false;
    }
    luaL_openlibs(L);
    lua_sethook(L, CheckPreparation, LUA_MASKCOUNT, 100000);
    lua_register(L, "resource", ReadResource);
    lua_register(L, "progress", ReportProgress);
    lua_register(L, "model", ReadModel);
    WorldSurfacesRegister(L);
    lua_register(L, "image", ReadImage);
    lua_register(L, "zone", RegisterZone);
    lua_register(L, "supply", Supply);
    bool ok = luaL_loadbufferx(L, s_reader, sizeof(s_reader) - 1, "@world", "t") == LUA_OK;
    if (ok) {
        lua_pushstring(L, level.szWorld);
        ok = lua_pcall(L, 1, 0, 0) == LUA_OK;
    }
    if (!ok)
        SDL_Log("world: %s/%s: %s", level.szModId, level.szId, lua_tostring(L, -1));
    lua_close(L);
    CloseSource();
    s_package = 0;
    for (const WorldBuffer &b : s_buffers)
        ok = ok && b.data;
    if (ok)
        SDL_Log("world: loaded %s from %s/%s (%d rooms)", level.szId, level.szModId, level.szWorld, static_cast<int>(s_zoneCount));
    return ok;
}
} // namespace

void ModWorldSetFog(const SModWorldFog &fog)
{
    if (s_controller)
        s_controller->fog = fog;
}

const SModWorldFog *ModWorldFog()
{
    return s_controller && s_controller->fog.end > s_controller->fog.start ? &s_controller->fog : 0;
}

bool ModWorldOfferAction(int slot, const char *label, const float *position)
{
    return s_controller && s_controller->Offer(slot, label, position);
}

// Standalone worlds load the M01 copy of the shared Alllevels scripts.
// Their normal idle dispatcher sends actors back to a post or to quarters.
// Let Lua supply that routine, including after a native reaction finishes.
extern "C" const STATECONTROLLER __obm_M01_Alllevels_Civilian_IdleState;
extern "C" const STATECONTROLLER __obm_M01_Alllevels_Civilian_WalkToSuitcasePlaceState;

bool ModWorldActorIdle(const ScriptState *state)
{
    if (!s_controller || !state)
        return false;
    const STATECONTROLLER *current = state->m_pStateController;
    return current == &__obm_M01_Alllevels_Civilian_IdleState ||
           current == &__obm_M01_Alllevels_Civilian_WalkToSuitcasePlaceState;
}

bool ModWorldActive()
{
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    return level && level->szWorld[0];
}

void ModWorldCancelPreparation()
{
    SDL_SetAtomicInt(&s_cancelPreparation, 1);
}

int ModWorldPreparationPercent()
{
    return SDL_GetAtomicInt(&s_preparationPercent);
}

// Once the engine enters AllocSequence it assumes that every member is valid.
bool ModWorldPrepare()
{
    SDL_SetAtomicInt(&s_preparationPercent, 0);
    SDL_SetAtomicInt(&s_cancelPreparation, 0);
    ModWorldRelease();
    WorldSurfacesClear();
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    if (!level || !level->szWorld[0])
        return false;
    FsZip_t archive;
    MYSTR path = DiscFileName("host0:SCENES\\M01\\M01_Main.zip");
    if (!archive.initFS(path, IOFS_READONLY)) {
        SDL_Log("world: cannot open installed resources");
        return false;
    }
    s_archive = &archive;
    const bool ok = ReadWorld(*level);
    PcDataReleaseArchive(&archive);
    archive.unloadFS();
    s_archive = 0;
    if (!ok) {
        WorldSurfacesClear();
        ModWorldRelease();
    }
    return ok;
}

const SModWorldZone *ModWorldZoneAt(const float *position)
{
    if (!s_zoneCount || !ModWorldActive())
        return 0;
    for (size_t i = 0; i < s_zoneCount; ++i) {
        const float *b = s_zones[i].bounds;
        if (position[0] >= b[0] && position[0] <= b[3] && position[1] >= b[1] - 1.0f &&
            position[1] <= b[4] && position[2] >= b[2] && position[2] <= b[5])
            return &s_zones[i];
    }
    return 0;
}

const char *ModWorldRoom(const float *position, const char *fallback)
{
    const SModWorldZone *zone = ModWorldZoneAt(position);
    return zone ? zone->name : fallback;
}

void ModWorldFinish()
{
    if (!s_finishAt)
        s_finishAt = SDL_GetTicks() + 3000;
}

void ModWorldFrame()
{
    if (s_controller)
        s_controller->DispatchExit();
    // At the first gameplay frame the renderer and simulation own their
    // copies. Do not retain the full installation archive during play.
    if (s_archive)
        ModWorldRelease();
    if (s_finishAt && SDL_GetTicks() >= s_finishAt) {
        s_finishAt = 0;
        LauncherRequestReturn();
        g_pSysInterface->m_bQuit = true;
    }
}

// The retail files package common player, UI, animation and actor assets
// together. This maps the virtual world's resource requests, never its scene
// name, campaign progression or controllers.
const char *ModWorldResource(const char *path, char *out, size_t capacity)
{
    if (!path)
        return path;
    const char *match = SDL_strcasestr(path, "OBM_main.");
    if (!match || match - path < 4 || SDL_strncasecmp(match - 4, "OBM", 3) ||
        (match[-1] != '/' && match[-1] != '\\') || SDL_strlen(path) >= capacity || !ModWorldActive())
        return path;
    SDL_strlcpy(out, path, capacity);
    SDL_memcpy(out + (match - path) - 4, "M01", 3);
    SDL_memcpy(out + (match - path), "M01", 3);
    return out;
}

void ModWorldRelease()
{
    // The engine closes its loading archive before play. Room triggers
    // live for the scene, independently of these temporary member buffers.
    for (WorldBuffer &b : s_buffers) {
        SDL_free(b.data);
        b.data = 0;
        b.size = 0;
    }
    s_archive = 0;
}

const uint8 *ModWorldMember(IOLegacyFilesystem_t *archive, const char *path, size_t *size)
{
    const char *file = SDL_strcasestr(path, "M01_main.");
    if (!file || !ModWorldActive())
        return 0;
    for (WorldBuffer &b : s_buffers) {
        if (SDL_strcasecmp(file + 9, b.name))
            continue;
        if (!s_archive && b.data)
            s_archive = archive;
        if (s_archive != archive) {
            ModWorldRelease();
            s_archive = archive;
            if (!ReadWorld(*ModManagerActiveCustomLevel())) {
                LauncherRequestReturn();
                g_pSysInterface->m_bQuit = true;
            }
        }
        *size = b.size;
        return b.data;
    }
    return 0;
}
