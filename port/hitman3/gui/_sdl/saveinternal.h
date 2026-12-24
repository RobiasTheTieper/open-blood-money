#pragma once

#include "hitman3/gui/_sdl/savesdl.h"
#include "engine/mods/_sdl/modjson.h"

class IInputStream;

namespace SaveStorage {

// Quick Play has no campaign profile. Both save kinds share this document.
constexpr char STANDALONE_PROFILE[] = "quicksave";

enum {
    OBM_PROFILE_SCHEMA_VERSION = 1,
    OBM_PROFILE_MAX_FILE_SIZE = 16 << 20, // 16 MB max for profile + compressed saves
    OBM_SAVE_MAX_STREAM_SIZE = 8 << 20,
    OBM_SAVE_SLOTS = 3,
    OBM_DIFFICULTY_COUNT = 4,
    OBM_AVAILABLE_ITEMS_MAX = 64,
    OBM_BUTTON_CONFIG_COUNT = 32,
    OBM_OPTIONS_COUNT = 32
};

// Save builders transfer ownership even on failure. Mark the containing
// document so a partial object can never replace a complete profile.
inline bool SaveSet(SModJson *object, const char *key, SModJson *child)
{
    if (ModJsonObjectSet(object, key, child))
        return true;
    ModJsonFree(child);
    if (object)
        object->bIncomplete = true;
    return false;
}

inline bool SavePush(SModJson *array, SModJson *child)
{
    if (ModJsonArrayPush(array, child))
        return true;
    ModJsonFree(child);
    if (array)
        array->bIncomplete = true;
    return false;
}

// Profile fields and lossless JSON numbers.
SModJson *JsonNewU64Dec(uint64 value);
uint64 JsonReadU64(const SModJson *object, const char *key, uint64 fallback);
uint32 JsonReadU32(const SModJson *object, const char *key, uint32 fallback);
int32 JsonReadI32(const SModJson *object, const char *key, int32 fallback);
bool IsProfileSchemaTooNew(const SModJson *root, int32 *version);
bool HasProfileHeader(const SModJson *root);
bool ReadProfileHeaderFields(const SModJson *root, sProfileHeader &profile);
void WriteProfileHeaderFields(SModJson *root, const sProfileHeader &profile, bool settings = true);

// Save streams.
bool SaveStreamSizesReadable(const char *action, size_t controlSize, size_t dataSize);
SModJson *EncodeSaveStreams(const void *control, size_t controlSize, const void *data, size_t dataSize);
bool PrepareSaveStreams(const SModJson *entry, int32 slot);
IInputStream *TakeSaveStream(int32 slot, bool data);
void ClearSaveStreams();

// Campaign and level compatibility.
void BeginCampaign(const sProfileHeader &profile, uint32 crc, uint64 fileTime);
void IdentifyLegacyCampaign(SModJson *doc);
void WriteSaveIdentity(SModJson *entry, int32 number, const char *name, uint64 fileTime, const sProfileHeader *profile);
bool MatchesWorld(const SModJson *entry);
// Before a save loads: the restarted mission gets the items it was made with.
void PackSavedLoadout(const SModJson *slot, ZLevelLinking *level);
bool SlotEntryValid(const SModJson *entry);
bool CanLoadSlot(const SModJson *entry, const SModJson *doc, ZLevelLinking *level, bool quick);

// Profile selection, recovery and atomic replacement.
bool ProfileBackupPath(const char *path, char *out, size_t size);
SModJson *LoadProfileDocWithBackup(const char *path, bool *missing = nullptr);
SModJson *LoadProfileHeaderWithBackup(const char *path, sProfileHeader *header, bool *missing = nullptr);
SModJson *LoadOrCreateProfileDoc(const char *path, const char *owner, bool *recovered);
bool WriteJsonAtomic(const char *path, const SModJson *root, bool backup);
void AddMissingSaveEntries(SModJson *root);
SModJson *NewEmptyProfileDoc();
extern bool s_bLoadedHeaderHasOptions;

// Profile directory and file management.
struct SScanProfiles {
    char *apszNames[OBM_MAX_PROFILES];
    int32 lCount;
};

void SaveRootDir(char *dir, size_t size);
void StandalonePath(char *path, size_t size);
void SaveProfilePath(const char *name, char *path, size_t size);
bool ProfileNamesCollide(const char *a, const char *b);
void ScanProfileFiles(const char *dir, SScanProfiles &scan);
bool QuickSaveOnly(const SModJson *doc);
bool WriteProfileFile(const char *path, const sProfileHeader &profile);

} // namespace SaveStorage
