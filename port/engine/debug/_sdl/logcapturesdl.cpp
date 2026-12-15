#include "engine/debug/_sdl/logcapturesdl.h"

#include <stdio.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

// The ring of kept lines. A message with line breaks is kept as one line per
// break, so the Log tab can give every line the same height.
static SLogCaptureLine s_aLines[LOG_CAPTURE_LINES];
static uint64 s_lTotal;
static uint64 s_lFirst;
static uint64 s_lDropped;
static SDL_Mutex *s_pMutex;
static SDL_LogOutputFunction s_pDefaultOutput;
static void *s_pDefaultUserData;

#if defined(_WIN32)
// Where the lines are written: the redirected file or pipe, or a console.
static HANDLE s_hOutput;
static bool s_bOutputConsole;
#endif

// log.txt, and how much of it is written. Lines go to the system as they are
// logged, with no buffer of the program's own to lose in a crash, and without
// waiting for the disk (which SDL_FlushIO does).
#if defined(_WIN32)
static HANDLE s_hLogFile = INVALID_HANDLE_VALUE;
#else
static int s_iLogFile = -1;
#endif
static bool s_bLogFileOpen;
static uint64 s_lLogFileSize;

static bool OpenLogFile(const char *pszPath)
{
#if defined(_WIN32)
    wchar_t szWide[1024];
    if (MultiByteToWideChar(CP_UTF8, 0, pszPath, -1, szWide, SDL_arraysize(szWide)) <= 0)
        return false;
    s_hLogFile = CreateFileW(szWide, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    return s_hLogFile != INVALID_HANDLE_VALUE;
#else
    s_iLogFile = open(pszPath, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    return s_iLogFile >= 0;
#endif
}

static void WriteLogFileText(const char *pszText, int lLength)
{
#if defined(_WIN32)
    DWORD lWritten = 0;
    WriteFile(s_hLogFile, pszText, static_cast<DWORD>(lLength), &lWritten, 0);
#else
    while (lLength > 0) {
        const ssize_t lWritten = write(s_iLogFile, pszText, static_cast<size_t>(lLength));
        if (lWritten <= 0)
            return;
        pszText += lWritten;
        lLength -= static_cast<int>(lWritten);
    }
#endif
}

static void CloseLogFile()
{
#if defined(_WIN32)
    CloseHandle(s_hLogFile);
    s_hLogFile = INVALID_HANDLE_VALUE;
#else
    close(s_iLogFile);
    s_iLogFile = -1;
#endif
}

// SDL's prefixes (SDL_log.c, GetLogPriorityPrefix), so redirected logs read as
// they did when SDL wrote them.
static const char *PriorityPrefix(SDL_LogPriority ePriority)
{
    switch (ePriority) {
    case SDL_LOG_PRIORITY_WARN:
        return "WARNING: ";
    case SDL_LOG_PRIORITY_ERROR:
    case SDL_LOG_PRIORITY_CRITICAL:
        return "ERROR: ";
    default:
        return "";
    }
}

// A kept line as log.txt has it: the seconds since start, then the text.
// Formats without allocating, for the crash handler.
static int FormatLine(const SLogCaptureLine &Line, char *pszText, size_t lSize)
{
    const uint64 lSeconds = Line.lTicksMs / 1000;
    const uint32 lMilliseconds = static_cast<uint32>(Line.lTicksMs % 1000);
    const int lLength = SDL_snprintf(pszText, lSize, "[%5llu.%03u] %s%s\n", static_cast<unsigned long long>(lSeconds),
        lMilliseconds, PriorityPrefix(Line.ePriority), Line.szText);
    return SDL_min(lLength, static_cast<int>(lSize) - 1);
}

static void WriteLogFile(const SLogCaptureLine &Line)
{
    if (!s_bLogFileOpen || s_lLogFileSize >= LOG_FILE_LIMIT)
        return;
    char szText[LOG_CAPTURE_TEXT + 32];
    int lLength = FormatLine(Line, szText, sizeof(szText));
    s_lLogFileSize += static_cast<uint64>(lLength);
    if (s_lLogFileSize >= LOG_FILE_LIMIT) {
        lLength = SDL_snprintf(szText, sizeof(szText), "log: log.txt is full (%d MB); later lines are only in the Log tab\n",
            LOG_FILE_LIMIT >> 20);
    }
    if (lLength > 0)
        WriteLogFileText(szText, lLength);
}

void LogCaptureLock()
{
    if (s_pMutex)
        SDL_LockMutex(s_pMutex);
}

void LogCaptureUnlock()
{
    if (s_pMutex)
        SDL_UnlockMutex(s_pMutex);
}

uint32 LogCaptureCount()
{
    return static_cast<uint32>(s_lTotal - s_lFirst);
}

const SLogCaptureLine &LogCaptureLine(uint32 lIndex)
{
    return s_aLines[(s_lFirst + lIndex) % LOG_CAPTURE_LINES];
}

uint64 LogCaptureDropped()
{
    return s_lDropped;
}

void LogCaptureClear()
{
    LogCaptureLock();
    s_lFirst = s_lTotal;
    s_lDropped = 0;
    LogCaptureUnlock();
}

static void KeepLine(int lCategory, SDL_LogPriority ePriority, uint64 lTicksMs, const char *pszText, size_t lLength)
{
    SLogCaptureLine &Line = s_aLines[s_lTotal % LOG_CAPTURE_LINES];
    Line.lTicksMs = lTicksMs;
    Line.ePriority = ePriority;
    Line.lCategory = lCategory;
    if (lLength >= sizeof(Line.szText))
        lLength = sizeof(Line.szText) - 1;
    SDL_memcpy(Line.szText, pszText, lLength);
    Line.szText[lLength] = 0;
    WriteLogFile(Line);
    s_lTotal++;
    if (s_lTotal - s_lFirst > LOG_CAPTURE_LINES) {
        s_lFirst = s_lTotal - LOG_CAPTURE_LINES;
        s_lDropped++;
    }
}

static void KeepMessage(int lCategory, SDL_LogPriority ePriority, const char *pszMessage)
{
    const uint64 lTicksMs = SDL_GetTicks();
    const char *pszLine = pszMessage;
    for (;;) {
        const char *pszEnd = SDL_strchr(pszLine, '\n');
        size_t lLength = pszEnd ? static_cast<size_t>(pszEnd - pszLine) : SDL_strlen(pszLine);
        if (lLength && pszLine[lLength - 1] == '\r')
            lLength--;
        // A trailing line break ends the message rather than adding an empty line.
        if (pszEnd || lLength || pszLine == pszMessage)
            KeepLine(lCategory, ePriority, lTicksMs, pszLine, lLength);
        if (!pszEnd || !pszEnd[1])
            break;
        pszLine = pszEnd + 1;
    }
}

#if defined(_WIN32)
static void WriteOutput(SDL_LogPriority ePriority, const char *pszMessage)
{
    const bool bDebugger = IsDebuggerPresent() != 0;
    if (!s_hOutput && !bDebugger)
        return;
    const char *pszPrefix = PriorityPrefix(ePriority);
    const size_t lLength = SDL_strlen(pszPrefix) + SDL_strlen(pszMessage) + 3;
    char *pszOutput = static_cast<char *>(SDL_malloc(lLength));
    if (!pszOutput)
        return;
    SDL_snprintf(pszOutput, lLength, "%s%s\r\n", pszPrefix, pszMessage);
    if (bDebugger || s_bOutputConsole) {
        const int lWide = MultiByteToWideChar(CP_UTF8, 0, pszOutput, -1, 0, 0);
        wchar_t *pszWide = lWide > 0 ? static_cast<wchar_t *>(SDL_malloc(lWide * sizeof(wchar_t))) : 0;
        if (pszWide && MultiByteToWideChar(CP_UTF8, 0, pszOutput, -1, pszWide, lWide) > 0) {
            if (bDebugger)
                OutputDebugStringW(pszWide);
            DWORD lWritten = 0;
            if (s_hOutput && s_bOutputConsole)
                WriteConsoleW(s_hOutput, pszWide, static_cast<DWORD>(lWide - 1), &lWritten, 0);
        }
        SDL_free(pszWide);
    }
    if (s_hOutput && !s_bOutputConsole) {
        DWORD lWritten = 0;
        WriteFile(s_hOutput, pszOutput, static_cast<DWORD>(SDL_strlen(pszOutput)), &lWritten, 0);
    }
    SDL_free(pszOutput);
}
#endif

static void SDLCALL LogOutput(void *pUserData, int lCategory, SDL_LogPriority ePriority, const char *pszMessage)
{
    if (!pszMessage)
        return;
    LogCaptureLock();
    KeepMessage(lCategory, ePriority, pszMessage);
#if defined(_WIN32)
    (void)pUserData;
    WriteOutput(ePriority, pszMessage);
#else
    if (s_pDefaultOutput)
        s_pDefaultOutput(s_pDefaultUserData ? s_pDefaultUserData : pUserData, lCategory, ePriority, pszMessage);
#endif
    LogCaptureUnlock();
}

void LogCaptureInstall()
{
    if (s_pMutex)
        return;
    s_pMutex = SDL_CreateMutex();
    SDL_GetLogOutputFunction(&s_pDefaultOutput, &s_pDefaultUserData);
    SDL_SetLogOutputFunction(LogOutput, 0);
}

bool LogFileOpen(const char *pszPath, const char *pszPreviousPath)
{
    LogCaptureLock();
    if (s_bLogFileOpen) {
        LogCaptureUnlock();
        return true;
    }
    // The last run's log, kept for a crash noticed after starting again.
    if (pszPreviousPath && pszPreviousPath[0])
        SDL_RenamePath(pszPath, pszPreviousPath);
    // Lines logged from here on wait for the file, so none is written twice
    // or missed while the kept ones are copied in.
    s_bLogFileOpen = OpenLogFile(pszPath);
    if (s_bLogFileOpen) {
        s_lLogFileSize = 0;
        for (uint64 i = s_lFirst; i != s_lTotal; i++)
            WriteLogFile(s_aLines[i % LOG_CAPTURE_LINES]);
    }
    const bool bOpen = s_bLogFileOpen;
    LogCaptureUnlock();
    if (!bOpen)
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "log: cannot write %s", pszPath);
    return bOpen;
}

void LogFileClose()
{
    LogCaptureLock();
    if (s_bLogFileOpen)
        CloseLogFile();
    s_bLogFileOpen = false;
    LogCaptureUnlock();
}

void LogCaptureWriteTail(int iFileDescriptor, uint32 lLines)
{
    const uint64 lTotal = s_lTotal;
    const uint64 lKept = SDL_min(lTotal, static_cast<uint64>(LOG_CAPTURE_LINES - 1));
    const uint64 lCount = SDL_min(lKept, static_cast<uint64>(lLines));
    for (uint64 i = lTotal - lCount; i != lTotal; i++) {
        char szText[LOG_CAPTURE_TEXT + 32];
        int lLength = FormatLine(s_aLines[i % LOG_CAPTURE_LINES], szText, sizeof(szText));
        const char *pszText = szText;
        while (lLength > 0) {
#if defined(_WIN32)
            const int lWritten = _write(iFileDescriptor, pszText, static_cast<unsigned>(lLength));
#else
            const int lWritten = static_cast<int>(write(iFileDescriptor, pszText, static_cast<size_t>(lLength)));
#endif
            if (lWritten <= 0)
                break;
            pszText += lWritten;
            lLength -= lWritten;
        }
    }
}

bool LogConsoleRequested(int argc, char **argv)
{
    const char *pszEnv = SDL_getenv("OPENBLOOD_CONSOLE");
    if (pszEnv && pszEnv[0] && SDL_strcmp(pszEnv, "0") != 0)
        return true;
    for (int i = 1; i < argc; i++) {
        if (argv[i] && SDL_strcmp(argv[i], "--console") == 0)
            return true;
    }
    return false;
}

void LogConsoleSetup(bool bConsole)
{
#if defined(_WIN32)
    LogCaptureLock();
    // Output a tool redirected to a file or pipe, or a console the program was
    // started with, is used as it is.
    HANDLE hError = GetStdHandle(STD_ERROR_HANDLE);
    const DWORD lType = hError && hError != INVALID_HANDLE_VALUE ? GetFileType(hError) : FILE_TYPE_UNKNOWN;
    DWORD lMode = 0;
    if (lType == FILE_TYPE_DISK || lType == FILE_TYPE_PIPE) {
        s_hOutput = hError;
        s_bOutputConsole = false;
    } else if (lType == FILE_TYPE_CHAR && GetConsoleMode(hError, &lMode)) {
        s_hOutput = hError;
        s_bOutputConsole = true;
    } else if (bConsole && (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole())) {
        // --console: the terminal the game was started from, or a new window.
        HANDLE hConsole = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
            OPEN_EXISTING, 0, 0);
        if (hConsole != INVALID_HANDLE_VALUE) {
            SetStdHandle(STD_OUTPUT_HANDLE, hConsole);
            SetStdHandle(STD_ERROR_HANDLE, hConsole);
            FILE *pStream = 0;
            freopen_s(&pStream, "CONOUT$", "w", stdout);
            freopen_s(&pStream, "CONOUT$", "w", stderr);
            s_hOutput = hConsole;
            s_bOutputConsole = true;
        }
    }
    LogCaptureUnlock();
#else
    (void)bConsole;
#endif
}
