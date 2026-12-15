#include "engine/system/_sdl/crashsdl.h"

#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)

// Keep Android's native crash handler installed so debuggerd can capture the
// original fault and report library-relative addresses in logcat.
void InstallCrashHandler() {}
void CrashHandlerSetReportPath() {}

const char *CrashReportPath()
{
    return "";
}

#else

#include "engine/debug/_sdl/logcapturesdl.h"
#include "engine/system/_sdl/crashcontext.h"
#include "engine/system/_sdl/userfiles.h"
#include "openblood/scriptlevel.h"
#include <signal.h>
#include <string.h>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <sys/stat.h>
#else
#include <execinfo.h>
#include <fcntl.h>
#include <unistd.h>
#endif

static const int CRASH_MAX_FRAMES = 64;
static const int CRASH_STDERR = 2;
// The log lines a report ends with: the whole of a usual mission start.
static const uint32 CRASH_LOG_LINES = 120;

// The report goes to stderr and to a file in the port's user directory, so a
// crash from a normal Finder or Explorer launch (where stderr is not visible)
// can still be read afterwards, from the debug overlay's performance tab or by
// hand.
static int s_iCrashFile = -1;
static char s_szCrashPath[USER_FILE_MAX_PATH];

static void WriteBytes(int iFileDescriptor, const char *pData, size_t lSize)
{
#if defined(_WIN32)
    int iWritten = _write(iFileDescriptor, pData, static_cast<unsigned>(lSize));
#else
    ssize_t iWritten = write(iFileDescriptor, pData, lSize);
#endif
    (void)iWritten;
}

static void WriteText(const char *pszText)
{
    WriteBytes(CRASH_STDERR, pszText, strlen(pszText));
    if (s_iCrashFile >= 0)
        WriteBytes(s_iCrashFile, pszText, strlen(pszText));
}

static void WriteChar(char c)
{
    WriteBytes(CRASH_STDERR, &c, 1);
    if (s_iCrashFile >= 0)
        WriteBytes(s_iCrashFile, &c, 1);
}

static void WriteHexDigits(uint64 lValue, int iDigits)
{
    static const char s_aDigits[] = "0123456789abcdef";
    WriteText("0x");
    for (int i = iDigits - 1; i >= 0; i--)
        WriteChar(s_aDigits[(lValue >> (i * 4)) & 0xf]);
}

static void WriteDecimal(uint32 lValue)
{
    char szDigits[12];
    int iCount = 0;
    do {
        szDigits[iCount++] = static_cast<char>('0' + lValue % 10);
        lValue /= 10;
    } while (lValue && iCount < static_cast<int>(sizeof(szDigits)));
    while (iCount)
        WriteChar(szDigits[--iCount]);
}

static void WriteHex(const char *pszName, uint64 lValue)
{
    WriteText(pszName);
    WriteHexDigits(lValue, 16);
}

extern uint32 g_ScriptMessageCounts[0x10000];
extern uint32 g_lLastScriptMessage;

static void WriteScriptMessages()
{
    WriteText("last script message: ");
    WriteHexDigits(g_lLastScriptMessage, 4);
    WriteText("\ntop script messages:");
    uint32 aUsed[8];
    for (int rank = 0; rank < 8; rank++) {
        uint32 lBest = 0;
        uint32 lBestCount = 0;
        for (uint32 i = 0; i < 0x10000; i++) {
            bool bUsed = false;
            for (int j = 0; j < rank; j++) {
                if (aUsed[j] == i) {
                    bUsed = true;
                    break;
                }
            }
            if (!bUsed && g_ScriptMessageCounts[i] > lBestCount) {
                lBest = i;
                lBestCount = g_ScriptMessageCounts[i];
            }
        }
        if (!lBestCount)
            break;
        aUsed[rank] = lBest;
        WriteText(" ");
        WriteHexDigits(lBest, 4);
        WriteText(" x");
        WriteDecimal(lBestCount);
    }
    WriteText("\n");
}

static void WriteScriptState()
{
    WriteText("script: ");
    WriteText(ScriptRunningName());
    WriteHex(" object=", ScriptRunningObject());
    WriteText("\n");
}

// The part of the report every platform writes: what the game was doing.
static void WriteGameState()
{
    CrashContextWrite(CRASH_STDERR);
    if (s_iCrashFile >= 0)
        CrashContextWrite(s_iCrashFile);
    WriteScriptState();
    WriteScriptMessages();
}

// The report's end, in the file only (stderr already has the log): the last
// lines of the log, then where to send the report.
static void WriteLogTail()
{
    if (s_iCrashFile < 0)
        return;
    WriteBytes(s_iCrashFile, "last log lines:\n", 16);
    LogCaptureWriteTail(s_iCrashFile, CRASH_LOG_LINES);
    static const char s_szReport[] =
        "\nTo report this crash, open an issue at https://github.com/RobiasTheTieper/open-blood-money/issues\n"
        "and attach this file (crash.txt) and log.txt from the same folder"
#if defined(_WIN32)
        ", and crash.dmp if it is there"
#endif
        ".\n";
    WriteBytes(s_iCrashFile, s_szReport, sizeof(s_szReport) - 1);
}

#if defined(_WIN32)
// Windows: aborts (the guest's usage errors, ZDebugBreak) arrive as SIGABRT and
// faults as structured exceptions. The stack is named from openbloodmoney.pdb, next
// to the executable, through dbghelp.
static volatile LONG s_lReporting;

// The report's and the minidump's paths in UTF-16, made before any crash: a
// user directory under a name outside the ANSI code page opens only that way.
static wchar_t s_wszCrashPath[USER_FILE_MAX_PATH];
static wchar_t s_wszDumpPath[USER_FILE_MAX_PATH];
// Whether a player is there to be told (CrashHandlerSetReportPath).
static bool s_bCrashDialog;
// The executable's folder, where the release has openbloodmoney.pdb: dbghelp
// looks only in the working directory, which a shortcut can set elsewhere.
static wchar_t s_wszSymbolPath[USER_FILE_MAX_PATH];

static void OpenCrashFile()
{
    if (s_wszCrashPath[0])
        s_iCrashFile = _wopen(s_wszCrashPath, _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY, _S_IREAD | _S_IWRITE);
}

// crash.dmp: the threads, their stacks and the memory they point at, for a
// debugger with the release's openbloodmoney.pdb. A few megabytes; not the
// game's heap.
static void WriteMinidump(EXCEPTION_POINTERS *pPointers)
{
    if (!s_wszDumpPath[0])
        return;
    HANDLE hFile = CreateFileW(s_wszDumpPath, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (hFile == INVALID_HANDLE_VALUE)
        return;
    MINIDUMP_EXCEPTION_INFORMATION Exception;
    Exception.ThreadId = GetCurrentThreadId();
    Exception.ExceptionPointers = pPointers;
    Exception.ClientPointers = FALSE;
    const MINIDUMP_TYPE eType = static_cast<MINIDUMP_TYPE>(MiniDumpWithIndirectlyReferencedMemory | MiniDumpScanMemory |
        MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
    const BOOL bWritten = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hFile, eType, pPointers ? &Exception : 0, 0, 0);
    CloseHandle(hFile);
    if (!bWritten)
        DeleteFileW(s_wszDumpPath);
}

// A full screen game window would cover the box. The crashed thread hides
// the windows it owns itself (it waits for the box, so a message to it would
// never be read); another thread's window is asked without waiting.
static BOOL CALLBACK HideProcessWindow(HWND hWindow, LPARAM)
{
    DWORD lProcess = 0;
    const DWORD lThread = GetWindowThreadProcessId(hWindow, &lProcess);
    if (lProcess != GetCurrentProcessId() || !IsWindowVisible(hWindow))
        return TRUE;
    if (lThread == GetCurrentThreadId())
        ShowWindow(hWindow, SW_HIDE);
    else
        ShowWindowAsync(hWindow, SW_HIDE);
    return TRUE;
}

// On its own thread, so the box's message loop does not run the crashed
// thread's window procedures.
static DWORD WINAPI CrashDialogThread(void *)
{
    static const wchar_t s_wszText[] =
        L"Open Blood Money has crashed.\n\n"
        L"A crash report (crash.txt) and the game's log (log.txt) were saved in your Open Blood Money folder. "
        L"To report the crash, open an issue on the project's GitHub page and attach both files.\n\n"
        L"Open the folder now?";
    const int lAnswer = MessageBoxW(0, s_wszText, L"Open Blood Money", MB_YESNO | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
    if (lAnswer == IDYES) {
        // Explorer, with crash.txt selected.
        wchar_t wszCommand[USER_FILE_MAX_PATH + 64];
        _snwprintf(wszCommand, SDL_arraysize(wszCommand), L"explorer.exe /select,\"%ls\"", s_wszCrashPath);
        wszCommand[SDL_arraysize(wszCommand) - 1] = 0;
        STARTUPINFOW Startup;
        memset(&Startup, 0, sizeof(Startup));
        Startup.cb = sizeof(Startup);
        PROCESS_INFORMATION Process;
        if (CreateProcessW(0, wszCommand, 0, 0, FALSE, 0, 0, 0, &Startup, &Process)) {
            CloseHandle(Process.hThread);
            CloseHandle(Process.hProcess);
        }
    }
    return 0;
}

static void ShowCrashDialog()
{
    if (!s_bCrashDialog || !s_wszCrashPath[0] || IsDebuggerPresent())
        return;
    EnumWindows(HideProcessWindow, 0);
    HANDLE hThread = CreateThread(0, 0, CrashDialogThread, 0, 0, 0);
    if (!hThread)
        return;
    WaitForSingleObject(hThread, INFINITE);
    CloseHandle(hThread);
}

static void CloseCrashFile()
{
    if (s_iCrashFile >= 0) {
        _close(s_iCrashFile);
        s_iCrashFile = -1;
    }
}

// An address as an offset into the executable, or as MODULE+offset when another
// image holds it (a level's script library, a system DLL).
static void WriteAddress(uint64 lAddress)
{
    HMODULE hExe = GetModuleHandleA(0);
    HMODULE hModule = 0;
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(lAddress), &hModule) &&
        hModule && hModule != hExe) {
        char szPath[MAX_PATH];
        DWORD lLength = GetModuleFileNameA(hModule, szPath, sizeof(szPath));
        const char *pszName = szPath;
        for (DWORD i = 0; i < lLength; i++) {
            if (szPath[i] == '\\' || szPath[i] == '/')
                pszName = szPath + i + 1;
        }
        WriteText(lLength ? pszName : "?");
        WriteText("+");
        WriteHexDigits(lAddress - reinterpret_cast<uint64>(hModule), 8);
        return;
    }
    WriteHexDigits(lAddress - reinterpret_cast<uint64>(hExe), 8);
}

static void WriteBacktrace()
{
    void *apFrames[CRASH_MAX_FRAMES];
    USHORT iCount = RtlCaptureStackBackTrace(0, CRASH_MAX_FRAMES, apFrames, 0);
    HANDLE hProcess = GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS);
    bool bSymbols = SymInitializeW(hProcess, s_wszSymbolPath[0] ? s_wszSymbolPath : 0, TRUE) != FALSE;
    WriteText("backtrace:\n");
    for (USHORT i = 0; i != iCount; i++) {
        const uint64 lAddress = reinterpret_cast<uint64>(apFrames[i]);
        WriteText("  ");
        WriteAddress(lAddress);
        if (bSymbols) {
            union {
                SYMBOL_INFO Info;
                char aBuffer[sizeof(SYMBOL_INFO) + 256];
            } Symbol;
            memset(&Symbol, 0, sizeof(Symbol));
            Symbol.Info.SizeOfStruct = sizeof(SYMBOL_INFO);
            Symbol.Info.MaxNameLen = 255;
            DWORD64 lDisplacement = 0;
            if (SymFromAddr(hProcess, lAddress, &lDisplacement, &Symbol.Info)) {
                WriteText(" ");
                WriteText(Symbol.Info.Name);
            }
            IMAGEHLP_LINE64 Line;
            memset(&Line, 0, sizeof(Line));
            Line.SizeOfStruct = sizeof(Line);
            DWORD lLineDisplacement = 0;
            if (SymGetLineFromAddr64(hProcess, lAddress, &lLineDisplacement, &Line)) {
                WriteText(" ");
                WriteText(Line.FileName);
                WriteText(":");
                WriteDecimal(Line.LineNumber);
            }
        }
        WriteText("\n");
    }
    if (bSymbols)
        SymCleanup(hProcess);
}

static void WriteReport(const char *pszWhat, DWORD lCode, uint64 lAddress, EXCEPTION_POINTERS *pPointers = 0)
{
    if (InterlockedExchange(&s_lReporting, 1))
        return;
    const EXCEPTION_RECORD *pRecord = pPointers ? pPointers->ExceptionRecord : 0;
    OpenCrashFile();
    WriteText(pszWhat);
    if (lCode) {
        WriteText(" code ");
        WriteHexDigits(lCode, 8);
        WriteText(" at ");
        WriteAddress(lAddress);
        // An access violation names the address it touched.
        if (pRecord && lCode == EXCEPTION_ACCESS_VIOLATION && pRecord->NumberParameters >= 2) {
            WriteText(pRecord->ExceptionInformation[0] == 1 ? " writing " : " reading ");
            WriteHexDigits(pRecord->ExceptionInformation[1], 16);
        }
    }
    WriteText("\n");
    WriteGameState();
    WriteBacktrace();
    WriteLogTail();
    CloseCrashFile();
    WriteMinidump(pPointers);
    ShowCrashDialog();
}

static LONG WINAPI ExceptionFilter(EXCEPTION_POINTERS *pPointers)
{
    const EXCEPTION_RECORD *pRecord = pPointers->ExceptionRecord;
    WriteReport("fatal exception", pRecord->ExceptionCode, reinterpret_cast<uint64>(pRecord->ExceptionAddress), pPointers);
    return EXCEPTION_CONTINUE_SEARCH;
}

static void AbortHandler(int)
{
    WriteReport("fatal signal SIGABRT", 0, 0);
    signal(SIGABRT, SIG_DFL);
}

void InstallCrashHandler()
{
    SetUnhandledExceptionFilter(ExceptionFilter);
    signal(SIGABRT, AbortHandler);
}
#else
static void CrashHandler(int iSignal, siginfo_t *pInfo, void *)
{
    if (s_szCrashPath[0])
        s_iCrashFile = open(s_szCrashPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    WriteText(iSignal == SIGSEGV ? "fatal signal SIGSEGV\n" : iSignal == SIGBUS ? "fatal signal SIGBUS\n"
            : iSignal == SIGILL                                                 ? "fatal signal SIGILL\n"
            : iSignal == SIGFPE                                                 ? "fatal signal SIGFPE\n"
            : iSignal == SIGTRAP                                                ? "fatal signal SIGTRAP (ZDebugBreak)\n"
                                                                                : "fatal signal SIGABRT\n");
    if (pInfo && (iSignal == SIGSEGV || iSignal == SIGBUS)) {
        WriteText("fault address: ");
        WriteHexDigits(reinterpret_cast<uintptr>(pInfo->si_addr), 16);
        WriteText("\n");
    }
    WriteGameState();
    WriteText("backtrace:\n");
    void *apFrames[CRASH_MAX_FRAMES];
    int iCount = backtrace(apFrames, CRASH_MAX_FRAMES);
    backtrace_symbols_fd(apFrames, iCount, STDERR_FILENO);
    if (s_iCrashFile >= 0)
        backtrace_symbols_fd(apFrames, iCount, s_iCrashFile);
    WriteLogTail();
    if (s_iCrashFile >= 0) {
        close(s_iCrashFile);
        s_iCrashFile = -1;
    }
    signal(iSignal, SIG_DFL);
    raise(iSignal);
}

void InstallCrashHandler()
{
    void *apUnwinderLoad[1];
    backtrace(apUnwinderLoad, 1);
    static const int Signals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGTRAP, SIGABRT };
    struct sigaction Action;
    memset(&Action, 0, sizeof(Action));
    Action.sa_sigaction = CrashHandler;
    Action.sa_flags = SA_SIGINFO;
    sigemptyset(&Action.sa_mask);
    for (unsigned i = 0; i != sizeof(Signals) / sizeof(Signals[0]); i++)
        sigaction(Signals[i], &Action, 0);
}
#endif

#if defined(_WIN32)
// A run a tool started, with its output read or a frame limit, or one that
// asked for no dialog (OPENBLOOD_NO_CRASH_DIALOG), ends without waiting for
// anyone to answer a box.
static bool CrashDialogWanted()
{
    if (SDL_getenv("OPENBLOOD_NO_CRASH_DIALOG") || SDL_getenv("OPENBLOOD_FRAMES") || SDL_getenv("OPENBLOOD_CAPTURE_DIR"))
        return false;
    HANDLE hError = GetStdHandle(STD_ERROR_HANDLE);
    const DWORD lType = hError && hError != INVALID_HANDLE_VALUE ? GetFileType(hError) : FILE_TYPE_UNKNOWN;
    return lType != FILE_TYPE_DISK && lType != FILE_TYPE_PIPE;
}

static void WidePath(const char *pszPath, wchar_t *pwszPath)
{
    if (MultiByteToWideChar(CP_UTF8, 0, pszPath, -1, pwszPath, USER_FILE_MAX_PATH) <= 0)
        pwszPath[0] = 0;
}
#endif

void CrashHandlerSetReportPath()
{
    UserFilePath("crash.txt", s_szCrashPath);
    UserFileMakeParent(s_szCrashPath);
#if defined(_WIN32)
    char szDumpPath[USER_FILE_MAX_PATH];
    UserFilePath("crash.dmp", szDumpPath);
    WidePath(s_szCrashPath, s_wszCrashPath);
    WidePath(szDumpPath, s_wszDumpPath);
    s_bCrashDialog = CrashDialogWanted();
    DWORD lLength = GetModuleFileNameW(0, s_wszSymbolPath, USER_FILE_MAX_PATH);
    if (lLength >= USER_FILE_MAX_PATH)
        lLength = 0;
    s_wszSymbolPath[lLength] = 0;
    for (DWORD i = lLength; i-- > 0;) {
        if (s_wszSymbolPath[i] == L'\\' || s_wszSymbolPath[i] == L'/') {
            s_wszSymbolPath[i] = 0;
            break;
        }
    }
#endif
}

const char *CrashReportPath()
{
    return s_szCrashPath;
}

#endif
