// Runtime worlds use the engine's object, animation, physics and renderer
// loaders. The native builder reads the installed archives. The mod supplies
// scene data and runs its mission.lua separately in the normal mod sandbox.
#include "engine/mods/_sdl/modworld.h"
#include "engine/mods/_sdl/modfront.h"
#include "engine/mods/_sdl/world/worldreader.h"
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
#include "hitman3/camera/hm3camera.h"
#include "hitman3/camera/hm3cameraclass.h"
#include "engine/geomsbase/zroom.h"
#include "engine/eventsbase/action.h"
#include "engine/eventsbase/scriptc.h"
#include "engine/enginedata/enginedatabase.h"
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/system/sysinterface.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include <zlib.h>
extern ZSysInterface *g_pSysInterface;

namespace {
// The menu owns input, focus, cancellation and timing. Queue the selection
// for the Lua frame so the callback can safely unregister its own action.
class WorldController;
WorldController *s_controller;
uint32 s_horizon, s_unlitTexture;
class WorldController : public ZHM3LevelControl {
public:
    WorldController() : anchor(0), escape(0), escapePending(false), begun(false) {}
    ~WorldController() override
    {
        if (s_controller == this)
            s_controller = 0;
    }

    void PostInit2() override
    {
        ZHM3LevelControl::PostInit2();
        s_controller = this;
        for (int i = 0; i < MOD_WORLD_OFFERS; ++i) {
            char name[32];
            SDL_snprintf(name, sizeof(name), "OBMUseAction%d", i);
            entries[i].message = g_pEngineData->RegisterZMsg(name, 0, 0, 0);
        }
        escape = g_pEngineData->RegisterZMsg("OBMWorldEscape", 0, 0, 0);
    }

    void FrameUpdate() override
    {
        ZHM3LevelControl::FrameUpdate();
        ZHM3CameraClass *camera = begun ? 0 : GetHM3GameData()->GetMainCamera();
        if (!camera)
            return;
        // The camera comes from M01, with that mission's yellow haze.
        begun = true;
        camera->SetBackColor(s_horizon);
        if (g_pEngineData->m_pRoot)
            g_pEngineData->m_pRoot->m_lFogColor = (s_horizon & 0xff00) | (s_horizon & 0xff) << 16 | s_horizon >> 16;
        // CMapObject::Init2 hides a box that has a map icon, and the action
        // menu leaves out what hidden objects offer. An exit has both.
        ZGROUP *level = static_cast<ZGROUP *>(ZGEOM::RefToPtr(g_pEngineData->GetREFByName("ROOT\\Level")));
        for (ZBaseGeom *object = level ? level->m_pGroupFirst : 0; object; object = object->Next())
            if (!SDL_strcmp(BaseGeomName(object), "Exit") || !SDL_strncmp(BaseGeomName(object), "Exit_", 5))
                object->Hide(false);
    }

    bool CanHitmanOperateGenericAction(ZAction *candidate, bool &handled) override
    {
        if (anchor && candidate->GetBaseGeom() == anchor) {
            handled = true;
            for (const Entry &entry : entries)
                if (entry.action == candidate)
                    return entry.slot >= 0;
            return false;
        }
        return ZHM3LevelControl::CanHitmanOperateGenericAction(candidate, handled);
    }

    int32 Command(ZMSG msg, void *data) override
    {
        if (escape && msg == escape) {
            escapePending = true;
            return 1;
        }
        for (const Entry &entry : entries) {
            if (!entry.message || msg != entry.message)
                continue;
            if (entry.slot >= 0)
                ModWorldQueueAction(entry.slot);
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

    // One object carries every action, as a door carries its own, and stands
    // where the best one is. An action that stays in reach keeps its entry, so
    // an open menu does not change under the player's hand.
    void Offer(const SModWorldOffer *offers, int count)
    {
        if (count && !anchor)
            anchor = ZGEOM::RefToPtr(g_pEngineData->GetREFByName("ROOT\\Level\\Interaction"));
        if (!anchor)
            return;
        bool changed = false;
        for (Entry &entry : entries) {
            bool kept = false;
            for (int i = 0; i < count && !kept; ++i)
                kept = offers[i].slot == entry.slot;
            if (kept || entry.slot < 0)
                continue;
            entry.slot = -1;
            entry.action->Hide();
        }
        for (int i = 0; i < count; ++i) {
            Entry *use = 0;
            for (Entry &entry : entries)
                if (entry.slot == offers[i].slot)
                    use = &entry;
            for (Entry &entry : entries)
                if (!use && entry.slot < 0)
                    use = &entry;
            if (!use)
                break;
            const char *label = offers[i].label;
            if (!use->action) {
                use->action = static_cast<ZAction *>(anchor->AddEvent("ZGEOM_Action"));
                if (!use->action)
                    break;
                use->action->Initialize(label, label, AT_GENERIC, use->message, GetBaseGeom()->GetRef(), 0, 0, 0);
            }
            if (use->slot != offers[i].slot || SDL_strcmp(use->action->GetActionName(), label)) {
                use->action->SetNames(label, label);
                use->slot = offers[i].slot;
                use->action->Show();
                changed = true;
            }
            // The campaign's own level actions have 1000, a door 400.
            if (use->action->GetPriority() != 1000 - i)
                use->action->SetPriority(1000 - i);
        }
        if (!count)
            return;
        float v[3] = { offers[0].position[0], offers[0].position[1], offers[0].position[2] };
        float matrix[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        anchor->SetRootTM(matrix, v);
        // The first action answers for the object. Showing it makes the game
        // look at the new place at once.
        if (changed && entries[0].action) {
            entries[0].action->Show();
            if (entries[0].slot < 0)
                entries[0].action->Hide();
        }
    }

private:
    struct Entry {
        ZAction *action = 0;
        int slot = -1;
        ZMSG message = 0;
    };
    Entry entries[MOD_WORLD_OFFERS];
    ZGEOM *anchor;
    ZMSG escape;
    bool escapePending;
    bool begun;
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
WorldBuffer s_buffers[] = { { "GMS" }, { "BUF" }, { "PRP" }, { "PRM" }, { "TEX" }, { "OCT" }, { "RMC" }, { "RMI" }, { "SGP" } };
IOLegacyFilesystem_t *s_archive;
FsZip_t *s_source;
char s_sourceName[16];
const SModPackage *s_package;
SModWorldZone s_zones[256];
size_t s_zoneCount;
uint64 s_finishAt;

static bool RegisterZone(const char *name, const double *bounds)
{
    if (!name[0] || SDL_strlen(name) >= sizeof(s_zones[0].name) || s_zoneCount >= SDL_arraysize(s_zones))
        return false;
    SModWorldZone &zone = s_zones[s_zoneCount++];
    SDL_strlcpy(zone.name, name, sizeof(zone.name));
    for (int i = 0; i < 6; ++i)
        zone.bounds[i] = static_cast<float>(bounds[i]);
    return true;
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

static uint8 *ReadResource(const char *ext, const char *code, size_t *resultSize)
{
    IOLegacyFilesystem_t *source = AssetSource(code);
    if (!source)
        return nullptr;
    char path[80];
    SDL_snprintf(path, sizeof(path), "Scenes\\%s\\%s_main.%s", code, code, ext);
    return ModWorldReadMember(source, path, ext, resultSize);
}

static uint8 *AllocateBuffer(const char *name, size_t size)
{
    for (WorldBuffer &b : s_buffers) {
        if (SDL_strcmp(name, b.name))
            continue;
        const size_t limit = (!SDL_strcmp(name, "TEX") ? 448u : 256u) * 1024 * 1024;
        if (b.data || !size || size > limit)
            return nullptr;
        b.size = size;
        b.data = static_cast<uint8 *>(SDL_malloc(size));
        return b.data;
    }
    return nullptr;
}

SDL_AtomicInt s_cancelPreparation;
SDL_AtomicInt s_preparationPercent;

bool ReportProgress(int percent)
{
    SDL_SetAtomicInt(&s_preparationPercent, percent);
    return !SDL_GetAtomicInt(&s_cancelPreparation);
}

void SetSky(uint32 horizon, uint32 unlit)
{
    s_horizon = horizon;
    s_unlitTexture = unlit;
}

char s_failedLevel[sizeof(SModLevelDef::szId)];
char s_error[512];

bool ReadWorld(const SModLevelDef &level)
{
    ModWorldForgetDoors();
    s_zoneCount = 0;
    s_finishAt = 0;
    s_package = 0;
    for (int32 i = 0; i < ModManagerActiveOrderCount(); ++i) {
        const SModInfo *mod = ModManagerActiveOrderGet(i);
        if (mod && !SDL_strcmp(mod->szId, level.szModId))
            s_package = mod->pPackage;
    }
    if (!s_package)
        return false;
    size_t size = 0;
    uint8 *file = static_cast<uint8 *>(ModPackageReadFile(s_package, level.szWorld, &size));
    const uint8 *json = nullptr, *bin = nullptr;
    uint32 jsonSize = 0, binSize = 0;
    SModJson *root = nullptr;
    if (file && size <= 512u * 1024 * 1024 && ModGlbSplitChunks(file, size, &json, &jsonSize, &bin, &binSize))
        root = ModJsonParse(reinterpret_cast<const char *>(json), jsonSize, 524288);
    const World::Host host = { ReadResource, AllocateBuffer, RegisterZone, ReportProgress, SetSky,
        ModFrontUses(MOD_FRONT_BRIEFING) ? ModFrontPicture : 0, 0, ModFrontUnit };
    bool ok = root && World::Build(host, root, bin, binSize);
    SDL_strlcpy(s_failedLevel, ok ? "" : level.szId, sizeof(s_failedLevel));
    if (!ok) {
        SDL_strlcpy(s_error, root ? SDL_GetError() : "invalid or oversized world GLB", sizeof(s_error));
        SDL_Log("world: %s/%s: %s", level.szModId, level.szId, s_error);
    }
    ModJsonFree(root);
    SDL_free(file);
    CloseSource();
    s_package = 0;
    for (const WorldBuffer &b : s_buffers)
        ok = ok && b.data;
    if (ok)
        SDL_Log("world: loaded %s from %s/%s (%d rooms)", level.szId, level.szModId, level.szWorld, static_cast<int>(s_zoneCount));
    return ok;
}
} // namespace

// A member of an installed scene as this machine's format has it, unpacked.
uint8 *ModWorldReadMember(IOLegacyFilesystem_t *source, const char *path, const char *ext, size_t *resultSize)
{
    size_t size = 0;
    PcMember member;
    const uint8 *bytes = member.Read(source, path, &size);
    if (member.Failed())
        return nullptr;
    uint8 *raw = 0;
    if (!bytes) {
        const long length = source->GetSize(path);
        if (length <= 0 || length > 256 * 1024 * 1024)
            return nullptr;
        size = length;
        raw = static_cast<uint8 *>(SDL_malloc(size));
        if (!raw || source->Load(path, raw, length, 0) != length) {
            SDL_free(raw);
            return nullptr;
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
        SDL_free(raw);
        raw = out;
        size = length;
        if (!ok) {
            SDL_free(raw);
            raw = nullptr;
        }
    } else if (!raw) {
        raw = static_cast<uint8 *>(SDL_malloc(size));
        if (raw)
            SDL_memcpy(raw, bytes, size);
    }
    PcDataReleaseMember(source, path);
    *resultSize = size;
    return raw;
}

const char *ModWorldError(const char *levelId)
{
    return s_failedLevel[0] && !SDL_strcmp(levelId, s_failedLevel) ? s_error : 0;
}

void ModWorldSetFog(const SModWorldFog &fog)
{
    if (s_controller)
        s_controller->fog = fog;
}

const SModWorldFog *ModWorldFog()
{
    return s_controller && s_controller->fog.end > s_controller->fog.start ? &s_controller->fog : 0;
}

bool ModWorldUnlit(uint32 texture)
{
    return s_controller && s_unlitTexture && texture == s_unlitTexture;
}

void ModWorldOfferActions(const SModWorldOffer *offers, int count)
{
    if (s_controller)
        s_controller->Offer(offers, count);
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

bool ModWorldLevel()
{
    const SModLevelDef *level = ModManagerActiveCustomLevel();
    return level && level->szWorld[0];
}

bool ModWorldActive()
{
    return ModWorldLevel() && !ModFrontScene();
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
    // A small volume may lie inside a larger one: a vault in a cellar.
    const SModWorldZone *found = 0;
    float smallest = 0.0f;
    for (size_t i = 0; i < s_zoneCount; ++i) {
        const float *b = s_zones[i].bounds;
        if (position[0] < b[0] || position[0] > b[3] || position[1] < b[1] - 1.0f ||
            position[1] > b[4] || position[2] < b[2] || position[2] > b[5])
            continue;
        const float size = (b[3] - b[0]) * (b[4] - b[1]) * (b[5] - b[2]);
        if (!found || size < smallest) {
            found = &s_zones[i];
            smallest = size;
        }
    }
    return found;
}

const SModWorldZone *ModWorldZones(size_t *count)
{
    *count = ModWorldActive() ? s_zoneCount : 0;
    return s_zones;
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

void ModWorldStay(float seconds)
{
    if (s_finishAt)
        s_finishAt = SDL_GetTicks() + Uint64(seconds * 1000.0f);
}

void ModWorldFrame()
{
    if (s_controller)
        s_controller->DispatchExit();
    // At the first gameplay frame the renderer and simulation own their
    // copies. Do not retain the full installation archive during play.
    if (s_archive)
        ModWorldRelease();
    ModFrontRelease();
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
    const char *front = ModFrontResource(path, out, capacity);
    if (front != path)
        return front;
    const char *match = SDL_strcasestr(path, "OBM_main.");
    if (!match || match - path < 4 || SDL_strncasecmp(match - 4, "OBM", 3) ||
        (match[-1] != '/' && match[-1] != '\\') || SDL_strlen(path) >= capacity || !ModWorldLevel())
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
    if (const uint8 *front = ModFrontMember(path, size))
        return front;
    const char *file = SDL_strcasestr(path, "M01_main.");
    if (!file || !ModWorldLevel())
        return 0;
    for (WorldBuffer &b : s_buffers) {
        if (SDL_strcasecmp(file + 9, b.name))
            continue;
        if (!s_archive && b.data)
            s_archive = archive;
        if (s_archive != archive) {
            // A restart. The surfaces are read again too, and uploaded once
            // the scene is ready (ZLoader_Sequence_SDL::Finish).
            ModWorldRelease();
            WorldSurfacesClear();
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
