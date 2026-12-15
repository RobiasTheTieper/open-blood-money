#include "engine/system/_sdl/crashcontext.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>
#include <stdarg.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <io.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif
#if (defined(__x86_64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
#include <cpuid.h>
#define CRASH_CONTEXT_CPUID 1
#endif

#ifndef OPENBLOOD_VERSION
#define OPENBLOOD_VERSION "v0.1.0"
#endif

#if defined(__x86_64__) || defined(_M_X64)
#define CRASH_CONTEXT_ARCH "x86_64"
#elif defined(__aarch64__) || defined(_M_ARM64)
#define CRASH_CONTEXT_ARCH "arm64"
#elif defined(__wasm__)
#define CRASH_CONTEXT_ARCH "wasm"
#else
#define CRASH_CONTEXT_ARCH "unknown architecture"
#endif

enum ECrashInfo {
    CRASH_INFO_BUILD,
    CRASH_INFO_SYSTEM,
    CRASH_INFO_GPU,
    CRASH_INFO_COUNT,
    CRASH_INFO_SIZE = 256
};

struct SCrashContext {
    char aszInfo[CRASH_INFO_COUNT][CRASH_INFO_SIZE];
    char szScene[128];
    char szHeader[160];
    char aLines[CRASH_CONTEXT_LINES][CRASH_CONTEXT_LINE_SIZE];
    uint32 lLine;
    uint32 lCount;
    uint32 lFrame;
    bool bHeaderValid;
};

static SCrashContext s_Context;

// Writes all of the text, a part at a time if the descriptor takes less; stops
// at an error (there is nothing more a crash handler can do about it).
static void WriteText(int iFileDescriptor, const char *pszText)
{
    size_t lLeft = pszText ? strlen(pszText) : 0;
    while (lLeft) {
#if defined(_WIN32)
        const int lWritten = _write(iFileDescriptor, pszText, static_cast<unsigned>(lLeft));
#else
        const ssize_t lWritten = write(iFileDescriptor, pszText, lLeft);
#endif
        if (lWritten <= 0)
            return;
        pszText += lWritten;
        lLeft -= static_cast<size_t>(lWritten);
    }
}

void CrashContextSetScene(const char *pszScene)
{
    if (!pszScene)
        pszScene = "";
    if (SDL_strcmp(s_Context.szScene, pszScene) == 0)
        return;
    SDL_strlcpy(s_Context.szScene, pszScene, sizeof(s_Context.szScene));
    s_Context.bHeaderValid = false;
}

// OPENBLOOD_CRASH_TEST=<frame> writes through a null pointer at that game
// frame, to try the crash report, minidump and dialog.
static void CrashTest(uint32 lFrame)
{
    static int32 s_lCrashFrame = -2;
    if (s_lCrashFrame == -2) {
        const char *pszFrame = SDL_getenv("OPENBLOOD_CRASH_TEST");
        s_lCrashFrame = pszFrame && pszFrame[0] ? SDL_atoi(pszFrame) : -1;
    }
    if (s_lCrashFrame >= 0 && lFrame >= static_cast<uint32>(s_lCrashFrame)) {
        SDL_Log("crash test: crashing at frame %u (OPENBLOOD_CRASH_TEST)", lFrame);
        *static_cast<volatile int *>(0) = 0;
    }
}

void CrashContextSetFrame(uint32 lFrame, float fTime)
{
    if (lFrame == s_Context.lFrame)
        return;
    CrashTest(lFrame);
    s_Context.lFrame = lFrame;
    SDL_snprintf(s_Context.szHeader, sizeof(s_Context.szHeader), "context: scene \"%s\", frame %u, game time %.2f s\n",
        s_Context.szScene, lFrame, static_cast<double>(fTime));
    s_Context.bHeaderValid = true;
}

void CrashContextAdd(const char *pszFormat, ...)
{
    char szLine[CRASH_CONTEXT_LINE_SIZE];
    va_list Arguments;
    va_start(Arguments, pszFormat);
    SDL_vsnprintf(szLine, sizeof(szLine), pszFormat, Arguments);
    va_end(Arguments);
    SDL_strlcpy(s_Context.aLines[s_Context.lLine], szLine, CRASH_CONTEXT_LINE_SIZE);
    s_Context.lLine = (s_Context.lLine + 1) % CRASH_CONTEXT_LINES;
    if (s_Context.lCount < CRASH_CONTEXT_LINES)
        s_Context.lCount++;
}

// The operating system and its version, as the kernel reports it. Windows'
// own version call answers for the manifest's compatibility, so ntdll's is
// asked; Wine (and Proton) says so there as well.
static void SystemName(char *pszName, size_t lSize)
{
#if defined(_WIN32)
    SDL_strlcpy(pszName, "Windows", lSize);
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (!hNtdll)
        return;
    typedef LONG(WINAPI * FRtlGetVersion)(OSVERSIONINFOW *);
    typedef const char *(CDECL * FWineGetVersion)();
    FRtlGetVersion pfnGetVersion = reinterpret_cast<FRtlGetVersion>(reinterpret_cast<void *>(GetProcAddress(hNtdll, "RtlGetVersion")));
    OSVERSIONINFOW Version;
    SDL_zero(Version);
    Version.dwOSVersionInfoSize = sizeof(Version);
    if (pfnGetVersion && pfnGetVersion(&Version) == 0) {
        SDL_snprintf(pszName, lSize, "Windows %lu.%lu build %lu", static_cast<unsigned long>(Version.dwMajorVersion),
            static_cast<unsigned long>(Version.dwMinorVersion), static_cast<unsigned long>(Version.dwBuildNumber));
    }
    FWineGetVersion pfnWine = reinterpret_cast<FWineGetVersion>(reinterpret_cast<void *>(GetProcAddress(hNtdll, "wine_get_version")));
    if (pfnWine) {
        const size_t lUsed = SDL_strlen(pszName);
        SDL_snprintf(pszName + lUsed, lSize - lUsed, " (Wine %s)", pfnWine());
    }
#else
    struct utsname Name;
    if (uname(&Name) == 0)
        SDL_snprintf(pszName, lSize, "%s %s %s", Name.sysname, Name.release, Name.machine);
    else
        SDL_strlcpy(pszName, SDL_GetPlatform(), lSize);
#endif
}

// The processor's own name (x86 only), or "" where it cannot be read.
static void ProcessorName(char *pszName, size_t lSize)
{
    pszName[0] = 0;
#if defined(CRASH_CONTEXT_CPUID)
    unsigned int aBrand[12];
    unsigned int lMax = __get_cpuid_max(0x80000000u, 0);
    if (lMax < 0x80000004u || lSize < 2)
        return;
    for (unsigned int i = 0; i < 3; i++)
        __get_cpuid(0x80000002u + i, &aBrand[i * 4], &aBrand[i * 4 + 1], &aBrand[i * 4 + 2], &aBrand[i * 4 + 3]);
    char szBrand[sizeof(aBrand) + 1];
    SDL_memcpy(szBrand, aBrand, sizeof(aBrand));
    szBrand[sizeof(aBrand)] = 0;
    const char *pszBrand = szBrand;
    while (*pszBrand == ' ')
        pszBrand++;
    SDL_strlcpy(pszName, pszBrand, lSize);
    size_t lLength = SDL_strlen(pszName);
    while (lLength && pszName[lLength - 1] == ' ')
        pszName[--lLength] = 0;
#endif
}

static void SetInfo(ECrashInfo eInfo, const char *pszFormat, ...)
{
    va_list Arguments;
    va_start(Arguments, pszFormat);
    SDL_vsnprintf(s_Context.aszInfo[eInfo], CRASH_INFO_SIZE, pszFormat, Arguments);
    va_end(Arguments);
    SDL_Log("%s", s_Context.aszInfo[eInfo]);
}

// Windows: the executable's CodeView signature (the GUID and age its .pdb
// carries), which names the one build a backtrace or minidump goes with;
// "" when the executable has none.
static void BuildSignature(char *pszSignature, size_t lSize)
{
    pszSignature[0] = 0;
#if defined(_WIN32)
    struct SCodeView {
        DWORD lMagic;
        uint8 aGuid[16];
        DWORD lAge;
    };
    const uint8 *pBase = reinterpret_cast<const uint8 *>(GetModuleHandleW(0));
    const IMAGE_DOS_HEADER *pDos = reinterpret_cast<const IMAGE_DOS_HEADER *>(pBase);
    if (!pBase || pDos->e_magic != IMAGE_DOS_SIGNATURE)
        return;
    const IMAGE_NT_HEADERS *pNt = reinterpret_cast<const IMAGE_NT_HEADERS *>(pBase + pDos->e_lfanew);
    if (pNt->Signature != IMAGE_NT_SIGNATURE)
        return;
    const IMAGE_DATA_DIRECTORY &Directory = pNt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
    const IMAGE_DEBUG_DIRECTORY *pDebug = reinterpret_cast<const IMAGE_DEBUG_DIRECTORY *>(pBase + Directory.VirtualAddress);
    for (DWORD i = 0; Directory.VirtualAddress && i < Directory.Size / sizeof(IMAGE_DEBUG_DIRECTORY); i++) {
        if (pDebug[i].Type != IMAGE_DEBUG_TYPE_CODEVIEW || !pDebug[i].AddressOfRawData || pDebug[i].SizeOfData < sizeof(SCodeView))
            continue;
        const SCodeView *pView = reinterpret_cast<const SCodeView *>(pBase + pDebug[i].AddressOfRawData);
        if (pView->lMagic != 0x53445352) // "RSDS"
            continue;
        // As symbol servers write it: Data1-3 little endian, then the bytes, then the age.
        const uint8 *g = pView->aGuid;
        SDL_snprintf(pszSignature, lSize, "%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%02X%X", g[3], g[2],
            g[1], g[0], g[5], g[4], g[7], g[6], g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15],
            static_cast<unsigned>(pView->lAge));
        return;
    }
#else
    (void)lSize;
#endif
}

void CrashContextNoteSystem()
{
    const int lSdl = SDL_GetVersion();
    char szSignature[48];
    BuildSignature(szSignature, sizeof(szSignature));
    SetInfo(CRASH_INFO_BUILD, "build: Open Blood Money %s (%s%s%s), SDL %d.%d.%d", OPENBLOOD_VERSION, CRASH_CONTEXT_ARCH,
        szSignature[0] ? ", pdb " : "", szSignature, SDL_VERSIONNUM_MAJOR(lSdl), SDL_VERSIONNUM_MINOR(lSdl),
        SDL_VERSIONNUM_MICRO(lSdl));
    char szSystem[128];
    char szProcessor[64];
    SystemName(szSystem, sizeof(szSystem));
    ProcessorName(szProcessor, sizeof(szProcessor));
    SetInfo(CRASH_INFO_SYSTEM, "system: %s, %s%s%d logical cores, %d MB memory", szSystem, szProcessor,
        szProcessor[0] ? ", " : "", SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
}

void CrashContextNoteGpu(SDL_GPUDevice *pDevice)
{
    if (!pDevice)
        return;
    const SDL_PropertiesID Props = SDL_GetGPUDeviceProperties(pDevice);
    const char *pszName = SDL_GetStringProperty(Props, SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown device");
    const char *pszDriverName = SDL_GetStringProperty(Props, SDL_PROP_GPU_DEVICE_DRIVER_NAME_STRING, "");
    // The detailed version is the one that matches the vendor's release
    // numbers (NVIDIA's 566.36 rather than Vulkan's packed number).
    const char *pszVersion = SDL_GetStringProperty(Props, SDL_PROP_GPU_DEVICE_DRIVER_INFO_STRING, "");
    if (!pszVersion[0])
        pszVersion = SDL_GetStringProperty(Props, SDL_PROP_GPU_DEVICE_DRIVER_VERSION_STRING, "");
    char szInfo[CRASH_INFO_SIZE];
    SDL_snprintf(szInfo, sizeof(szInfo), "gpu: %s through %s%s%s%s%s", pszName, SDL_GetGPUDeviceDriver(pDevice),
        pszDriverName[0] ? ", driver " : "", pszDriverName, pszVersion[0] ? " " : "", pszVersion);
    if (SDL_strcmp(szInfo, s_Context.aszInfo[CRASH_INFO_GPU]) == 0)
        return;
    SetInfo(CRASH_INFO_GPU, "%s", szInfo);
}

void CrashContextWrite(int iFileDescriptor)
{
    for (int i = 0; i < CRASH_INFO_COUNT; i++) {
        if (!s_Context.aszInfo[i][0])
            continue;
        WriteText(iFileDescriptor, s_Context.aszInfo[i]);
        WriteText(iFileDescriptor, "\n");
    }
    if (s_Context.bHeaderValid) {
        WriteText(iFileDescriptor, s_Context.szHeader);
    } else {
        WriteText(iFileDescriptor, "context: scene \"");
        WriteText(iFileDescriptor, s_Context.szScene);
        WriteText(iFileDescriptor, "\"\n");
    }
    if (!s_Context.lCount)
        return;
    WriteText(iFileDescriptor, "recent actions (oldest first):\n");
    uint32 lStart = (s_Context.lLine + CRASH_CONTEXT_LINES - s_Context.lCount) % CRASH_CONTEXT_LINES;
    for (uint32 i = 0; i != s_Context.lCount; i++) {
        WriteText(iFileDescriptor, "  ");
        WriteText(iFileDescriptor, s_Context.aLines[(lStart + i) % CRASH_CONTEXT_LINES]);
        WriteText(iFileDescriptor, "\n");
    }
}
