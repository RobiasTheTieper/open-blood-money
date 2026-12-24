// JSON profile and save-game storage (<profilename>.obmprofile.json).
// Replaces PS2 memory-card folders (src/hitman3/gui/saveps2.cpp) with one
// human-readable JSON file per profile in the user save directory
// (or in UserRoot / mod_saves/<gamemode>/).

#include "hitman3/gui/_sdl/saveinternal.h"
#include "hitman3/gui/_sdl/savestreamsdl.h"
#if defined(__APPLE__)
#include "mobile/filepicker.h"
#include "engine/system/_sdl/settingssdl.h"
#endif
#include "hitman3/gui/saveps2.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "hitman3/levelcontrol/rating.h"
#include "engine/globals/globals.h"
#include "engine/system/_sdl/placementnewsdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/mods/_sdl/modjson.h"
#include "engine/mods/_sdl/modhooks.h"
#include "engine/system/sysinterface.h"
#include "engine/system/sysfile.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/locale.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include <zlib.h>

using namespace SaveStorage;

uint32 ZHM3SavePS2::m_iProfileCRC = 0;
bool ZHM3SavePS2::m_bProfileOnMC = false;
char ZHM3SavePS2::m_szProductCode[32] = "BESLES-53028";
bool ZHM3SavePS2::m_bCheckSaveDevice = true;
uint64 ZHM3SavePS2::m_iProfileFileTime = 0;
bool ZHM3SavePS2::m_bMemoryCardChangedSinceLastSaved = false;

extern void SaveProgress_Init(int lTotalBytes, bool bLoad, float advanceSpeed);
extern void SaveProgress_End();

inline void ZHM3SaveBase::ClearEnumeratedProfiles()
{
    m_EnumeratedProfiles.clear();
}

static const char URI_PREFIX[] = "obmprofile:";

// Placement pool matching src/hitman3/gui/saveps2.cpp for ZLoadGameInfoPS2.
static TPlacementStorage<ZLoadGameInfoPS2> s_LoadGameInfoMem;

struct SProfileSlotEntry {
    char szFilePath[USER_FILE_MAX_PATH];
    char szProfileName[OBM_PROFILE_NAME_MAX];
    bool bInUse;
};

static SProfileSlotEntry s_aProfileSlots[OBM_MAX_PROFILES];
static bool s_bPendingLoadOptions;

static void ActivateLoadedProfile(ZLevelLinking *pLevel, int32 lSaveID)
{
    sProfileHeader *pHeader = pLevel->GetProfileHeader();
    pHeader->lSaveID = lSaveID;
    // Defer LoadOptions() until ZHM3MenuElements::Init() has initialized ZHM3Options.
    s_bPendingLoadOptions = true;
    pLevel->WriteGlobals();
    SDL_Log("save: loaded profile \"%s\" (difficulty %d, level %d)", pHeader->sProfileName, pHeader->lDifficulty,
        pHeader->GetHeader()->lCurrentLevel);
}

bool SaveProfileActivate(ZLevelLinking *pLevel, const char *pszProfileName, bool bCreateIfMissing, int32 lDefaultDifficulty)
{
    if (!pLevel || !pszProfileName || !pszProfileName[0])
        return false;
    sProfileHeader *pHeader = pLevel->GetProfileHeader();
    if (SaveProfileLoadByName(pszProfileName, pHeader)) {
        ActivateLoadedProfile(pLevel, 0);
        return true;
    }
    if (!bCreateIfMissing) {
        SDL_Log("save: profile \"%s\" not found (pass --create-profile to create it)", pszProfileName);
        return false;
    }
    const int32 lDiff = SDL_clamp(lDefaultDifficulty, 0, OBM_DIFFICULTY_COUNT - 1);
    pLevel->Init(lDiff, pszProfileName, true);
    pHeader = pLevel->GetProfileHeader();
    pHeader->lSaveID = 0;
    if (!SaveProfileWriteHeader(pHeader))
        return false;
    pLevel->WriteGlobals();
    SDL_Log("save: created profile \"%s\" (difficulty %d)", pHeader->sProfileName, lDiff);
    return true;
}

void SaveProfileFrame()
{
    if (!s_bPendingLoadOptions)
        return;
    if (!g_pSysInterface || !g_pSysInterface->m_pSoundDll || !g_pGameData || !g_pGameData->GetMenuElements())
        return;
    s_bPendingLoadOptions = false;
    sProfileHeader *pHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
    if (s_bLoadedHeaderHasOptions)
        pHeader->LoadOptions();
    else
        pHeader->SaveOptions();
}

// A profile without options of its own (imported from the original game) takes
// the settings in effect, so that the menu's LoadOptions after it keeps them.
static void KeepCurrentOptions(sProfileHeader *pHeader)
{
    if (s_bLoadedHeaderHasOptions || !g_pSysInterface || !g_pSysInterface->m_pSoundDll || !g_pGameData || !g_pGameData->GetMenuElements())
        return;
    pHeader->SaveOptions();
}

// --- Active profile path resolution ---

// A profile listed or loaded from a file keeps that file while its name still
// matches, even when the file has been renamed away from <name>.obmprofile.json.
// Reads and writes must agree on the file, or a save written to one is looked
// for in the other.
static bool RegisteredProfilePath(int32 lSaveID, const char *pszName, char *pszPath, size_t lPathSize)
{
    if (lSaveID < 0 || lSaveID >= OBM_MAX_PROFILES || !s_aProfileSlots[lSaveID].bInUse)
        return false;
    if (pszName[0] && !ProfileNamesCollide(s_aProfileSlots[lSaveID].szProfileName, pszName))
        return false;
    SDL_strlcpy(pszPath, s_aProfileSlots[lSaveID].szFilePath, lPathSize);
    return true;
}

// The file a profile named pszName in slot lSaveID is written to: its
// registered file, or <name>.obmprofile.json for a new or renamed profile.
static void ProfileFilePath(int32 lSaveID, const char *pszName, char *pszPath, size_t lPathSize)
{
    // An unnamed Quick Play session can still have an index from the last
    // profile enumeration. Never use that index to select a campaign file.
    if (!pszName[0])
        StandalonePath(pszPath, lPathSize);
    else if (!RegisteredProfilePath(lSaveID, pszName, pszPath, lPathSize))
        SaveProfilePath(pszName, pszPath, lPathSize);
}

static void ResolveProfilePathForHeader(const sProfileHeader *pHeader, char *pszPath, size_t lPathSize)
{
    ProfileFilePath(pHeader ? pHeader->lSaveID : -1, pHeader ? pHeader->sProfileName : "", pszPath, lPathSize);
}

static void RegisterSlot(int32 lId, const char *pszName, const char *pszPath)
{
    if (lId < 0 || lId >= OBM_MAX_PROFILES)
        return;
    s_aProfileSlots[lId].bInUse = true;
    SDL_strlcpy(s_aProfileSlots[lId].szProfileName, pszName, sizeof(s_aProfileSlots[lId].szProfileName));
    SDL_strlcpy(s_aProfileSlots[lId].szFilePath, pszPath, sizeof(s_aProfileSlots[lId].szFilePath));
}

bool SaveProfileAutoLoad(ZLevelLinking *pLevel, const char *pszFileName)
{
    if (!pLevel || !pszFileName || !pszFileName[0])
        return false;
    // Resolve the selection again on Play. The order can change, and two
    // files can have the same display name. Only parse the selected file.
    char szDir[USER_FILE_MAX_PATH];
    SaveRootDir(szDir, sizeof(szDir));
    SScanProfiles Scan;
    ScanProfileFiles(szDir, Scan);
    int32 lSlot = -1;
    for (int32 i = 0; i < Scan.lCount; i++) {
        if (SDL_strcmp(Scan.apszNames[i], pszFileName) == 0)
            lSlot = i;
        SDL_free(Scan.apszNames[i]);
    }
    char szPath[USER_FILE_MAX_PATH];
    if (lSlot < 0 || SDL_snprintf(szPath, sizeof(szPath), "%s%s", szDir, pszFileName) >= USER_FILE_MAX_PATH)
        return false;
    sProfileHeader Header;
    SModJson *pDoc = LoadProfileHeaderWithBackup(szPath, &Header);
    const bool bLoaded = pDoc && !QuickSaveOnly(pDoc);
    ModJsonFree(pDoc);
    if (!bLoaded)
        return false;
    *pLevel->GetProfileHeader() = Header;
    SDL_zeroa(s_aProfileSlots);
    RegisterSlot(lSlot, Header.sProfileName, szPath);
    ActivateLoadedProfile(pLevel, lSlot);
    return true;
}

static char s_szNextSlotName[OBM_SAVE_SLOT_NAME_MAX];

// --- Quick-save (F5/F9) inside the active .obmprofile.json ---

bool SaveQuickSaveWrite(const void *pControl, size_t lControlSize, const void *pData, size_t lDataSize, int32 lLevelNum, const char *pszLevelName)
{
    if (!SaveStreamSizesReadable("quick save", lControlSize, lDataSize))
        return false;
    const sProfileHeader *pHeader = (g_pGameData && GetHM3GameData()->GetLevelLinking())
        ? GetHM3GameData()->GetLevelLinking()->GetProfileHeader()
        : 0;
    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pHeader, szPath, sizeof(szPath));
    bool bRecoveredFromBackup = false;
    SModJson *pDoc = LoadOrCreateProfileDoc(szPath, pHeader ? pHeader->sProfileName : nullptr, &bRecoveredFromBackup);
    if (!pDoc)
        return false;
    if (pHeader)
        WriteProfileHeaderFields(pDoc, *pHeader);
    else if (!ModJsonGet(pDoc, "profile_name"))
        SaveSet(pDoc, "profile_name", ModJsonNewString(STANDALONE_PROFILE));

    SModJson *pQuick = EncodeSaveStreams(pControl, lControlSize, pData, lDataSize);
    if (!pQuick) {
        ModJsonFree(pDoc);
        return false;
    }
    WriteSaveIdentity(pQuick, lLevelNum, pszLevelName, g_pSysFile ? g_pSysFile->GetCurrentFileTime() : 0, pHeader);
    SaveSet(pDoc, "quicksave", pQuick);
    const bool bOk = WriteJsonAtomic(szPath, pDoc, !bRecoveredFromBackup);
    ModJsonFree(pDoc);
    if (bOk)
        PortModOnGameSaved(-1);
    return bOk;
}

int32 SaveSlotCount()
{
    return OBM_SAVE_SLOTS;
}

void SaveSetNextSlotName(const char *pszName)
{
    SDL_strlcpy(s_szNextSlotName, pszName ? pszName : "", sizeof(s_szNextSlotName));
}

static ZLevelLinking *LoadSlotsDoc(SModJson **ppDoc)
{
    ZLevelLinking *pLevelLinking = g_pGameData ? GetHM3GameData()->GetLevelLinking() : 0;
    if (!pLevelLinking)
        return 0;
    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pLevelLinking->GetProfileHeader(), szPath, sizeof(szPath));
    *ppDoc = LoadProfileDocWithBackup(szPath);
    return pLevelLinking;
}

static SObmSaveSlotInfo SlotInfo(const SModJson *pSlot, const SModJson *pDoc, ZLevelLinking *pLevelLinking, bool bQuick)
{
    SObmSaveSlotInfo Info;
    SDL_zero(Info);
    Info.bEmpty = !SlotEntryValid(pSlot);
    Info.lLevel = -1;
    if (Info.bEmpty)
        return Info;
    Info.lLevel = JsonReadI32(pSlot, "level", -1);
    Info.lFileTime = JsonReadU64(pSlot, "file_time", 0);
    SDL_strlcpy(Info.szLevelName, ModJsonString(pSlot, "level_name", ""), sizeof(Info.szLevelName));
    SDL_strlcpy(Info.szName, ModJsonString(pSlot, "name", ""), sizeof(Info.szName));
    Info.bLoadable = CanLoadSlot(pSlot, pDoc, pLevelLinking, bQuick);
    return Info;
}

SObmSaveSlotInfo SaveQuickSlot()
{
    SModJson *pDoc = 0;
    ZLevelLinking *pLevelLinking = LoadSlotsDoc(&pDoc);
    const SObmSaveSlotInfo Info = SlotInfo(pDoc ? ModJsonGet(pDoc, "quicksave") : 0, pDoc, pLevelLinking, true);
    ModJsonFree(pDoc);
    return Info;
}

int32 SaveSlotList(SObmSaveSlotInfo *pOut, int32 lMaxCount)
{
    SModJson *pDoc = 0;
    ZLevelLinking *pLevelLinking = LoadSlotsDoc(&pDoc);
    if (!pLevelLinking)
        return 0;
    const SModJson *pSaves = pDoc ? ModJsonGet(pDoc, "saves") : 0;
    const int32 lCount = SDL_min(lMaxCount, static_cast<int32>(OBM_SAVE_SLOTS));
    for (int32 i = 0; i < lCount; i++) {
        const SModJson *pSlot =
            (pSaves && pSaves->eType == MOD_JSON_ARRAY && static_cast<uint32>(i) < pSaves->lCount) ? pSaves->ppItems[i] : 0;
        pOut[i] = SlotInfo(pSlot, pDoc, pLevelLinking, false);
    }
    ModJsonFree(pDoc);
    return lCount;
}

bool SaveQuickSaveLoad(char *pszControlUri, size_t lControlSize, char *pszDataUri, size_t lDataSize)
{
    ZLevelLinking *pLevelLinking = (g_pGameData && GetHM3GameData()->GetLevelLinking())
        ? GetHM3GameData()->GetLevelLinking()
        : 0;
    const sProfileHeader *pHeader = pLevelLinking ? pLevelLinking->GetProfileHeader() : 0;
    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pHeader, szPath, sizeof(szPath));
    SModJson *pDoc = LoadProfileDocWithBackup(szPath);
    const SModJson *pQuick = pDoc ? ModJsonGet(pDoc, "quicksave") : 0;
    if (!CanLoadSlot(pQuick, pDoc, pLevelLinking, true) || !PrepareSaveStreams(pQuick, -1)) {
        SDL_Log("quick load: no compatible quick save for this mission");
        ModJsonFree(pDoc);
        return false;
    }
    PackSavedLoadout(pQuick, pLevelLinking);
    ModJsonFree(pDoc);
    SDL_snprintf(pszControlUri, lControlSize, "%squicksave:control", URI_PREFIX);
    SDL_snprintf(pszDataUri, lDataSize, "%squicksave:data", URI_PREFIX);
    return true;
}

// --- ZLoadGameInfoPS2 ---

ZLoadGameInfoPS2::~ZLoadGameInfoPS2()
{
    ClearSaveStreams();
}

IInputStream *ZLoadGameInfoPS2::CreateStream(const char *filename)
{
    if (!filename || SDL_strncmp(filename, URI_PREFIX, sizeof(URI_PREFIX) - 1) != 0)
        return new ZMCInputStream(0, 0, filename);

    const char *pSpec = filename + (sizeof(URI_PREFIX) - 1);
    if (SDL_strncmp(pSpec, "quicksave:", 10) == 0)
        return TakeSaveStream(-1, SDL_strcmp(pSpec + 10, "data") == 0);
    if (SDL_strncmp(pSpec, "slot:", 5) != 0)
        return nullptr;
    const char *part = SDL_strchr(pSpec + 5, ':');
    return part ? TakeSaveStream(SDL_atoi(pSpec + 5), SDL_strcmp(part + 1, "data") == 0) : nullptr;
}

// --- ZHM3SavePS2 ---

void ZHM3SavePS2::ReadProductCode(const char *pszSystem)
{
    memset(m_szProductCode, 0, sizeof(m_szProductCode));
    strcpy(m_szProductCode, "BESLES-53028");
    if (!pszSystem)
        return;
    const char *p = strstr(pszSystem, "BOOT2");
    if (!p)
        return;
    p = strchr(p, '\\');
    if (!p)
        return;
    char result[20];
    memset(result, 0, sizeof(result));
    p++;
    if (strncmp(p, "SLES", 4) == 0)
        strcpy(result, "BESLES-");
    else if (strncmp(p, "SLUS", 4) == 0)
        strcpy(result, "BASLUS-");
    else
        return;
    p += 5;
    char *q = result + strlen(result);
    while (*p && *p != ';' && static_cast<size_t>(q - result) + 1 < sizeof(result)) {
        if (*p != '.')
            *q++ = *p;
        p++;
    }
    strcpy(m_szProductCode, result);
}

ZHM3SavePS2::ZHM3SavePS2()
{
    m_bProgressBarActive = false;
    m_iFreeSpace = 1000000;
    m_bSaveDeviceCheckFrontEnd = true; // This instance has yet to enumerate its directory.
    MakeTitleInfo(m_sInfo);
    m_pSysfilePS2 = 0;
    m_szFileDir[0] = 0;
    m_iMemoryCardState = MEMCARD_AVAILABLE;
    if (!IsKeepSave()) {
        sProfileHeader *pHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
        m_iProfileCRC = static_cast<uint32>(crc32(0, reinterpret_cast<const unsigned char *>(pHeader), sizeof(sProfileHeader)));
        m_iProfileFileTime = g_pSysFile ? g_pSysFile->GetCurrentFileTime() : 0;
        BeginCampaign(*pHeader, m_iProfileCRC, m_iProfileFileTime);
        if (pHeader->sProfileName[0]) {
            m_bProfileOnMC = true;
            if (pHeader->lSaveID < 0 || pHeader->lSaveID >= OBM_MAX_PROFILES)
                pHeader->lSaveID = 0;
            char szPath[USER_FILE_MAX_PATH];
            ProfileFilePath(pHeader->lSaveID, pHeader->sProfileName, szPath, sizeof(szPath));
            RegisterSlot(pHeader->lSaveID, pHeader->sProfileName, szPath);
        }
    }
}

void ZHM3SavePS2::ResetSaveDeviceChangeSinceLastSave()
{
    m_bMemoryCardChangedSinceLastSaved = false;
}

bool ZHM3SavePS2::SaveDeviceChangeSinceLastSave()
{
    return m_bMemoryCardChangedSinceLastSaved;
}

bool ZHM3SavePS2::CheckSaveDevice()
{
    return m_bSaveDeviceCheckFrontEnd || m_bCheckSaveDevice || (!m_bProfileOnMC && !g_pGameData->IsFrontEnd());
}

bool ZHM3SavePS2::ProfileOnSaveDevice()
{
    return m_bProfileOnMC;
}

void ZHM3SavePS2::ResetProfileOnSaveDevice()
{
    m_bProfileOnMC = false;
}

void ZHM3SavePS2::ForceCheckSaveDevice()
{
    m_bCheckSaveDevice = true;
}

int ZHM3SavePS2::BootCheck()
{
    return SUCCESS;
}

int ZHM3SavePS2::GetStatus()
{
    m_iFreeSpace = 1000000;
    return MEMCARD_AVAILABLE;
}

int ZHM3SavePS2::GetSaveGameSize()
{
    return 1;
}

int ZHM3SavePS2::MaxNumberOfSaveGames()
{
    return OBM_SAVE_SLOTS;
}

int ZHM3SavePS2::GetMaxNumberOfProfiles()
{
    return OBM_MAX_PROFILES;
}

int ZHM3SavePS2::GetMissingSpace()
{
    return 0;
}

int ZHM3SavePS2::Format(bool)
{
    return SUCCESS;
}

int ZHM3SavePS2::DoSaveDeviceCheck()
{
    m_iMemoryCardState = GetStatus();
    if (m_iMemoryCardState == MEMCARD_AVAILABLE) {
        if (CheckSaveDevice()) {
            m_bSaveDeviceCheckFrontEnd = false;
            m_bCheckSaveDevice = false;
            m_iMemoryCardState = EnumerateProfiles(true);
        } else if (GetEnumeratedProfiles()->size() != 0) {
            m_iMemoryCardState = SUCCESS;
        } else {
            m_iMemoryCardState = NO_SAVE_DATA_PRESENT;
        }
    }
    return m_iMemoryCardState;
}

int ZHM3SavePS2::CountProfiles()
{
    SObmProfileSummary aProfiles[OBM_MAX_PROFILES];
    return SaveProfileList(aProfiles, OBM_MAX_PROFILES);
}

int ZHM3SavePS2::GetProfileId()
{
    for (int i = 0; i < OBM_MAX_PROFILES; i++) {
        if (!s_aProfileSlots[i].bInUse)
            return i;
    }
    return -1;
}

int ZHM3SavePS2::EnumerateProfiles(bool bCheck)
{
    if (bCheck) {
        ClearEnumeratedProfiles();
        SDL_zeroa(s_aProfileSlots);
        SObmProfileSummary aProfiles[OBM_MAX_PROFILES];
        const int32 lCount = SaveProfileList(aProfiles, OBM_MAX_PROFILES);
        for (int32 i = 0; i < lCount; i++) {
            if (aProfiles[i].bQuickSaveOnly)
                continue;
            RegisterSlot(i, aProfiles[i].szName, aProfiles[i].szFilePath);
            SProfileInfo Info;
            Info.iProfileId = i;
            if (aProfiles[i].bCorrupt) {
                Info.sProfileName = g_pEngineData->m_pLocaleResources->GetResourceText("AllLevels/Interface/MemoryCard", "CorruptedSaveGame");
                Info.bCorrupt = true;
            } else {
                Info.sProfileName = aProfiles[i].szName;
                Info.bCorrupt = false;
            }
            AddProfile(Info);
        }
        if (GetEnumeratedProfiles()->size() == 0)
            return NO_SAVE_DATA_PRESENT;
    }
    return SUCCESS;
}

int ZHM3SavePS2::CreateNewProfile(bool bCheck)
{
    if (bCheck) {
        sProfileHeader *pProfileHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
        if (m_iMemoryCardState == MEMCARD_AVAILABLE || m_iMemoryCardState == SUCCESS) {
            const ENUMERATED_PROFILES *pEnumerated = GetEnumeratedProfiles();
            for (int i = 0; i < static_cast<int>(pEnumerated->size()); i++) {
                const SProfileInfo &ProfileInfo = (*pEnumerated)[i];
                const char *pszExisting = (ProfileInfo.iProfileId >= 0 && ProfileInfo.iProfileId < OBM_MAX_PROFILES &&
                                              s_aProfileSlots[ProfileInfo.iProfileId].bInUse)
                    ? s_aProfileSlots[ProfileInfo.iProfileId].szProfileName
                    : ProfileInfo.sProfileName.c_str();
                if (ProfileNamesCollide(pszExisting, pProfileHeader->sProfileName)) {
                    pProfileHeader->lSaveID = ProfileInfo.iProfileId;
                    return PROFILE_EXIST;
                }
            }
        }
        int iProfileId = GetProfileId();
        if (iProfileId == -1)
            return NO_AVAILABLE_PROFILES;
        pProfileHeader->lSaveID = iProfileId;
        return MEMCARD_AVAILABLE;
    }
    ClearEnumeratedGames();
    SaveProgress_Init(1, false, 1.0f);
    m_bProgressBarActive = true;
    int iResult = SaveProfile(EPROFILE_LEVELLINKING);
    m_bProgressBarActive = false;
    SaveProgress_End();
    return iResult;
}

int ZHM3SavePS2::LoadProfile(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    int iResult = LoadProfile(GetHM3GameData()->GetLevelLinking()->GetProfileHeader(), false);
    if (iResult == SUCCESS) {
        m_bProfileOnMC = true;
        m_bMemoryCardChangedSinceLastSaved = false;
    }
    if (iResult == LOAD_ERROR)
        m_bCheckSaveDevice = true;
    return iResult;
}

int ZHM3SavePS2::LoadProfile(sProfileHeader *pProfileHeader, bool)
{
    const int iProfileId = pProfileHeader->lSaveID;
    char szPath[USER_FILE_MAX_PATH];
    if (iProfileId >= 0 && iProfileId < OBM_MAX_PROFILES && s_aProfileSlots[iProfileId].bInUse)
        SDL_strlcpy(szPath, s_aProfileSlots[iProfileId].szFilePath, sizeof(szPath));
    else if (pProfileHeader->sProfileName[0])
        SaveProfilePath(pProfileHeader->sProfileName, szPath, sizeof(szPath));
    else
        return MISSING_FILE;

    bool missing = false;
    SModJson *pDoc = LoadProfileHeaderWithBackup(szPath, pProfileHeader, &missing);
    if (!pDoc)
        return missing ? MISSING_FILE : CORRUPTED_DATA;
    ModJsonFree(pDoc);
    pProfileHeader->lSaveID = iProfileId;
    KeepCurrentOptions(pProfileHeader);
    RegisterSlot(iProfileId, pProfileHeader->sProfileName, szPath);
    return SUCCESS;
}

int ZHM3SavePS2::SaveProfile(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    if (!m_bProgressBarActive)
        SaveProgress_Init(1, false, 1.0f);
    int iStatus = SaveProfile(EPROFILE_LEVELLINKING);
    if (iStatus == SAVE_ERROR)
        m_bCheckSaveDevice = true;
    if (!m_bProgressBarActive)
        SaveProgress_End();
    return iStatus;
}

static const sProfileHeader *ResolveProfileToWrite(sProfileHeader *pProfileHeader, ZHM3SavePS2::EProfile eProfile, sProfileHeader *pSnapshot)
{
    pProfileHeader->SaveOptions();
    if (eProfile == ZHM3SavePS2::EPROFILE_GLOBALCOM) {
        char tmp[65535];
        const int32 lBlockSize = g_pEngineData->GetGlobalCom()->GetVal("dataProfile", tmp);
        if (lBlockSize > 0 && static_cast<size_t>(lBlockSize) <= sizeof(*pSnapshot)) {
            *pSnapshot = sProfileHeader();
            memcpy(pSnapshot, tmp, static_cast<size_t>(lBlockSize));
            if (!pSnapshot->sProfileName[0])
                SDL_strlcpy(pSnapshot->sProfileName, pProfileHeader->sProfileName, sizeof(pSnapshot->sProfileName));
            return pSnapshot;
        }
    }
    return pProfileHeader;
}

int ZHM3SavePS2::SaveProfile(EProfile eProfile)
{
    sProfileHeader *pProfileHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
    sProfileHeader Snapshot;
    const sProfileHeader *pToWrite = ResolveProfileToWrite(pProfileHeader, eProfile, &Snapshot);

    char szPath[USER_FILE_MAX_PATH];
    ProfileFilePath(pProfileHeader->lSaveID, pToWrite->sProfileName, szPath, sizeof(szPath));
    if (!WriteProfileFile(szPath, *pToWrite))
        return SAVE_ERROR;

    if (pProfileHeader->lSaveID < 0 || pProfileHeader->lSaveID >= OBM_MAX_PROFILES)
        pProfileHeader->lSaveID = GetProfileId();
    RegisterSlot(pProfileHeader->lSaveID, pToWrite->sProfileName, szPath);

    SProfileInfo ProfileInfo;
    ProfileInfo.iProfileId = pProfileHeader->lSaveID;
    ProfileInfo.sProfileName = pToWrite->sProfileName;
    ProfileInfo.bCorrupt = false;
    m_bMemoryCardChangedSinceLastSaved = false;
    m_bProfileOnMC = true;
    AddProfile(ProfileInfo);
    return SUCCESS;
}

int ZHM3SavePS2::DeleteProfile(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    return DeleteProfile();
}

int ZHM3SavePS2::DeleteProfile()
{
    sProfileHeader *pProfileHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pProfileHeader, szPath, sizeof(szPath));
    SaveProgress_Init(1, false, 1.0f);
    bool bRemoved;
#if defined(SDL_PLATFORM_IOS)
    if (IosSharedPath(szPath)) {
        bRemoved = IosDeleteProfile(szPath);
    } else
#endif
    {
        bRemoved = !SDL_GetPathInfo(szPath, 0) || SDL_RemovePath(szPath);
        char szBackup[USER_FILE_MAX_PATH];
        if (bRemoved && ProfileBackupPath(szPath, szBackup, sizeof(szBackup)) && SDL_GetPathInfo(szBackup, 0))
            SDL_RemovePath(szBackup);
    }
    if (!bRemoved) {
        m_bCheckSaveDevice = true;
        SaveProgress_End();
        return DELETE_ERROR;
    }
    if (pProfileHeader->lSaveID >= 0 && pProfileHeader->lSaveID < OBM_MAX_PROFILES)
        SDL_zero(s_aProfileSlots[pProfileHeader->lSaveID]);
    SProfileInfo ProfileInfo;
    ProfileInfo.sProfileName = pProfileHeader->sProfileName;
    RemoveProfile(ProfileInfo);
    SaveProgress_End();
    return SUCCESS;
}

int ZHM3SavePS2::CreateNewSaveGame(bool bCheck)
{
    int iResult = SaveGame(bCheck);
    if (iResult == SAVE_ERROR)
        m_bCheckSaveDevice = true;
    return iResult;
}

int ZHM3SavePS2::SaveGame(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    char szSlotName[OBM_SAVE_SLOT_NAME_MAX];
    SDL_strlcpy(szSlotName, s_szNextSlotName, sizeof(szSlotName));
    s_szNextSlotName[0] = 0;
    SaveProgress_Init(1, false, 1.0f);
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    sProfileHeader *pProfileHeader = pLevelLinking->GetProfileHeader();
    const int iGameSlot = GetSaveGameSlot();
    if (iGameSlot < 0 || iGameSlot >= OBM_SAVE_SLOTS) {
        SaveProgress_End();
        return SAVE_ERROR;
    }

    ZMemOutputStream ControlStream;
    ZMemOutputStream DataStream;
    if (!g_pEngineData->SaveGame(ControlStream, DataStream) || ControlStream.Error() || DataStream.Error()) {
        SaveProgress_End();
        return SAVE_ERROR;
    }
    if (!SaveStreamsFitLoadBuffers(ControlStream.Size(), DataStream.Size())) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "save: refusing a save of %llu control and %llu data bytes; the game loads at most %d and %d",
            static_cast<unsigned long long>(ControlStream.Size()), static_cast<unsigned long long>(DataStream.Size()), SAVE_STREAM_CONTROL_SIZE,
            SAVE_STREAM_DATA_SIZE);
        SaveProgress_End();
        return SAVE_ERROR;
    }
    if (!SaveStreamSizesReadable("save", ControlStream.Size(), DataStream.Size())) {
        SaveProgress_End();
        return SAVE_ERROR;
    }

    sProfileHeader Snapshot;
    const sProfileHeader *pToWrite = ResolveProfileToWrite(pProfileHeader, EPROFILE_GLOBALCOM, &Snapshot);

    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pProfileHeader, szPath, sizeof(szPath));
    char szProfilePath[USER_FILE_MAX_PATH];
    ProfileFilePath(pProfileHeader->lSaveID, pToWrite->sProfileName, szProfilePath, sizeof(szProfilePath));
    const bool bSamePath = SDL_strcmp(szPath, szProfilePath) == 0;

    bool bRecoveredFromBackup = false;
    SModJson *pDoc = LoadOrCreateProfileDoc(szPath, pProfileHeader->sProfileName, &bRecoveredFromBackup);
    if (!pDoc) {
        SaveProgress_End();
        return SAVE_ERROR;
    }

    const int32 lLevelNum = pLevelLinking->GetCurrentLevelNum();
    const uint64 lFileTime = g_pSysFile ? g_pSysFile->GetCurrentFileTime() : 0;
    const char *pszLevelName = pLevelLinking->GetCurrentLevelName();

    SModJson *pSlot = EncodeSaveStreams(ControlStream.Data(), ControlStream.Size(), DataStream.Data(), DataStream.Size());
    if (!pSlot) {
        ModJsonFree(pDoc);
        SaveProgress_End();
        return SAVE_ERROR;
    }
    SaveSet(pSlot, "slot", ModJsonNewNumber(iGameSlot));
    WriteSaveIdentity(pSlot, lLevelNum, pszLevelName, lFileTime, pProfileHeader);
    if (szSlotName[0])
        SaveSet(pSlot, "name", ModJsonNewString(szSlotName));

    if (bSamePath) {
        WriteProfileHeaderFields(pDoc, *pToWrite);
        if (!ModJsonGet(pDoc, "quicksave"))
            SaveSet(pDoc, "quicksave", ModJsonNewNull());
    }

    SModJson *pSaves = ModJsonGetMut(pDoc, "saves");
    if (!pSaves || pSaves->eType != MOD_JSON_ARRAY) {
        pSaves = ModJsonNewArray();
        if (!SaveSet(pDoc, "saves", pSaves))
            pSaves = nullptr;
    }
    while (pSaves && pSaves->lCount < OBM_SAVE_SLOTS) {
        if (!SavePush(pSaves, ModJsonNewNull()))
            break;
    }
    if (!pSaves || pSaves->lCount < OBM_SAVE_SLOTS) {
        ModJsonFree(pSlot);
        ModJsonFree(pDoc);
        SaveProgress_End();
        return SAVE_ERROR;
    }
    ModJsonFree(pSaves->ppItems[iGameSlot]);
    pSaves->ppItems[iGameSlot] = pSlot;

    const bool bWritten = WriteJsonAtomic(szPath, pDoc, !bRecoveredFromBackup);
    ModJsonFree(pDoc);
    if (!bWritten) {
        SaveProgress_End();
        return SAVE_ERROR;
    }
    PortModOnGameSaved(iGameSlot);

    SGameInfo GameInfo;
    GameInfo.iLevelNum = lLevelNum;
    GameInfo.iFileTime = lFileTime;
    GameInfo.bEmpty = false;
    GameInfo.iSaveSlot = iGameSlot;
    UpdateSaveInfo(GameInfo);

    if (bSamePath) {
        if (pProfileHeader->lSaveID < 0 || pProfileHeader->lSaveID >= OBM_MAX_PROFILES)
            pProfileHeader->lSaveID = GetProfileId();
        RegisterSlot(pProfileHeader->lSaveID, pToWrite->sProfileName, szPath);
        SProfileInfo ProfileInfo;
        ProfileInfo.iProfileId = pProfileHeader->lSaveID;
        ProfileInfo.sProfileName = pToWrite->sProfileName;
        ProfileInfo.bCorrupt = false;
        m_bMemoryCardChangedSinceLastSaved = false;
        m_bProfileOnMC = true;
        AddProfile(ProfileInfo);
        SaveProgress_End();
        return SUCCESS;
    }

    int lRet = SaveProfile(EPROFILE_GLOBALCOM);
    SaveProgress_End();
    return lRet;
}

int ZHM3SavePS2::LoadGame(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    const int iSlot = GetSaveGameSlot();
    if (iSlot < 0 || iSlot >= OBM_SAVE_SLOTS)
        return LOAD_ERROR;
    sProfileHeader *pProfileHeader = GetHM3GameData()->GetLevelLinking()->GetProfileHeader();
    char path[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pProfileHeader, path, sizeof(path));
    SModJson *doc = LoadProfileDocWithBackup(path);
    const SModJson *slots = doc ? ModJsonGet(doc, "saves") : nullptr;
    const SModJson *entry = slots && slots->eType == MOD_JSON_ARRAY && static_cast<uint32>(iSlot) < slots->lCount
        ? slots->ppItems[iSlot]
        : nullptr;
    const bool loadable = CanLoadSlot(entry, doc, GetHM3GameData()->GetLevelLinking(), false) && PrepareSaveStreams(entry, iSlot);
    if (loadable)
        PackSavedLoadout(entry, GetHM3GameData()->GetLevelLinking());
    ModJsonFree(doc);
    if (!loadable)
        return LOAD_ERROR;
    char szControlUri[64];
    char szDataUri[64];
    SDL_snprintf(szControlUri, sizeof(szControlUri), "%sslot:%d:control", URI_PREFIX, iSlot);
    SDL_snprintf(szDataUri, sizeof(szDataUri), "%sslot:%d:data", URI_PREFIX, iSlot);
    KeepSave();
    ZLoadGameInfoPS2 *pInfo = new (s_LoadGameInfoMem.Address()) ZLoadGameInfoPS2();
    pInfo->SetFilenames(szControlUri, szDataUri);
    g_pEngineData->LoadGame();
    return SUCCESS;
}

int ZHM3SavePS2::EnumerateGames(bool bCheck)
{
    if (bCheck)
        return GetStatus();
    ClearEnumeratedGames();
    ZLevelLinking *pLevelLinking = GetHM3GameData()->GetLevelLinking();
    sProfileHeader *pProfileHeader = pLevelLinking->GetProfileHeader();
    char szPath[USER_FILE_MAX_PATH];
    ResolveProfilePathForHeader(pProfileHeader, szPath, sizeof(szPath));
    SModJson *pDoc = LoadProfileDocWithBackup(szPath);
    if (!pDoc)
        return SUCCESS;
    const SModJson *pSaves = pDoc ? ModJsonGet(pDoc, "saves") : nullptr;
    if (pSaves && pSaves->eType == MOD_JSON_ARRAY) {
        for (int32 i = 0; i < OBM_SAVE_SLOTS && static_cast<uint32>(i) < pSaves->lCount; i++) {
            const SModJson *pSlot = pSaves->ppItems[i];
            if (!CanLoadSlot(pSlot, pDoc, pLevelLinking, false))
                continue;
            const int32 lLevel = JsonReadI32(pSlot, "level", -1);
            const uint64 lFileTime = JsonReadU64(pSlot, "file_time", 0);
            SGameInfo GameInfo;
            GameInfo.iLevelNum = lLevel;
            GameInfo.iSaveSlot = i;
            GameInfo.iFileTime = lFileTime;
            GameInfo.bEmpty = false;
            UpdateSaveInfo(GameInfo);
        }
    }
    ModJsonFree(pDoc);
    return SUCCESS;
}

// Private legacy helpers still declared in src/hitman3/gui/saveps2.h.
int ZHM3SavePS2::CreateDirAndIcons() { return SUCCESS; }
int ZHM3SavePS2::CreateEmptySaveGames() { return SUCCESS; }
int ZHM3SavePS2::ValidateSaveFolder(int) { return SUCCESS; }
void ZHM3SavePS2::MakeFileDir(int iProfileSaveId)
{
    SDL_snprintf(m_szFileDir, sizeof(m_szFileDir), "profile_%d", iProfileSaveId);
}
void ZHM3SavePS2::MakeTitleInfo(STitleInfoPS2 &sInfo)
{
    memset(&sInfo, 0, sizeof(sInfo));
    sInfo.szTitleName = m_szSaveGameInfo;
    sInfo.szProductCode = m_szProductCode;
    sInfo.szDirName = m_szFileDir;
}
zstring ZHM3SavePS2::CreateGameControlFileName(int, int iSlot)
{
    zstring s;
    s.format("%sslot:%d:control", URI_PREFIX, iSlot);
    return s;
}
zstring ZHM3SavePS2::CreateGameDataFileName(int, int iSlot)
{
    zstring s;
    s.format("%sslot:%d:data", URI_PREFIX, iSlot);
    return s;
}
zstring ZHM3SavePS2::CreateGameInfoFileName(int)
{
    zstring s;
    return s;
}
