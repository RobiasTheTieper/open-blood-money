#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "engine/system/_sdl/frameratesdl.h"
#include "openblood/scriptrandom.h"
#include "hitman3/gui/_sdl/savetestsdl.h"
#include "hitman3/gui/_sdl/quicksavesdl.h"
#include "hitman3/gui/_sdl/savesdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/system/_sdl/crashcontext.h"
#include "engine/debug/_sdl/debugui.h"
#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/zwindows/xmlinterface/system/_sdl/defaultoptionssdl.h"
#include "engine/drawing/old/_sdl/renderdllsdl.h"
#include "engine/drawing/_sdl/loadersequencesdl.h"
#include "engine/drawing/renderbase.h"
#include "engine/audio/soundengine/_sdl/soundsdl.h"
#include "engine/system/sysfile.h"
#include "engine/system/sysinput.h"
#include "engine/system/cconfiguration.h"
#include "engine/enginedata/enginedatabase.h"
#include "engine/enginedata/gamedata.h"
#include "engine/zwindows/xmlinterface/system/menuelements.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "engine/zwindows/xmlinterface/windows/windowinterface.h"
#include "hitman3/gui/gui.h"
#include "hitman3/levelcontrol/levelcontrolbase.h"
#include "openblood/crt.h"
#include <SDL3/SDL.h>

char *stristr(const char *pString, const char *pSubString);

extern ZSysFile *g_pSysFile;
extern ZSysInterface *g_pSysInterface;
extern ZRenderBaseDll *g_pRenderDll;
extern ZGameData *g_pGameData;

ZEngineDataBase *g_pEngineData = 0;
int g_lDemoTimeOutMS = 0;
int g_lDemoGameplayTimeOutMS = 0;
int g_lDemoFinalTimeOutMS = 0;

static const float MAX_FRAME_STEP_SECONDS = 0.1f;
// The engine's cycle budgets are in EE cycles: ZScheduledUpdate runs scripts
// for up to 1,000,000 of them a frame (3.4 ms) and a script yields after
// 5,000 (17 us). The time stamp counter therefore ticks at the EE clock, not
// at the host counter's rate, which made those budgets 12 times longer on a
// 24 MHz counter and let polling scripts take 42 ms of every frame.
static const uint64 EE_CYCLES_PER_SECOND = 294912000;

// OPENBLOOD_DETERMINISTIC=1 runs the game on a virtual clock, so the random
// seed, every frame time and every cycle budget are the same from run to run.
// Each frame is exactly one frame long, and within a frame each read of the
// counter on the main thread moves it on by a fixed step: the translator's
// loops still time out and yield (SF_CheckTimeout), after the same number of
// reads every run. Reads from other threads see the clock without moving it.
// By default traces omit audio. OPENBLOOD_DETERMINISTIC_AUDIO enables
// voice processing on this same clock without opening a playback device.
static int s_lDeterministic = -1;
static uint64 s_lVirtualFrame = 0;
static uint64 s_lVirtualCycles = 0;
static SDL_ThreadID s_lMainThread = 0;
static const uint64 VIRTUAL_CYCLES_PER_READ = 100;
// OPENBLOOD_FRAMES=N quits after N frames, so two traced runs end at the same point.
static int64 s_lFramesLeft = -2;

bool DeterministicSDL()
{
    if (s_lDeterministic < 0)
        s_lDeterministic = SDL_getenv("OPENBLOOD_DETERMINISTIC") ? 1 : 0;
    return s_lDeterministic != 0;
}

uint64 ClockTicksNS()
{
    if (!DeterministicSDL())
        return SDL_GetTicksNS();
    return static_cast<uint64>(static_cast<double>(s_lVirtualFrame) * 1e9 / static_cast<double>(EE_CYCLES_PER_SECOND));
}

static int s_lHostOptions = 0;
static char **s_ppHostOptions = 0;
// 0 until first asked: then the launcher's setting, or the FrameRate option.
static uint32 s_lFrameRate = 0;

// The refresh rate of the chosen fullscreen mode, or of the primary display.
static uint32 DisplayFrameRate()
{
    float fRefresh = 0.0f;
    if (!DISPLAY_FULLSCREEN_ONLY && Settings().lWindowMode == WINDOW_MODE_FULLSCREEN && Settings().lFullscreenWidth > 0)
        fRefresh = Settings().fFullscreenRefresh;
    if (fRefresh <= 0.0f && SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        const SDL_DisplayMode *pMode = SDL_GetCurrentDisplayMode(SDL_GetPrimaryDisplay());
        if (pMode)
            fRefresh = pMode->refresh_rate;
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    return fRefresh > 0.0f ? static_cast<uint32>(fRefresh + 0.5f) : FRAME_RATE_HIGH;
}

static uint32 FrameRateFromValue(int32 lValue)
{
    uint32 lRate = lValue == FRAME_RATE_DISPLAY ? DisplayFrameRate() : static_cast<uint32>(lValue);
    return SDL_clamp(lRate, static_cast<uint32>(FRAME_RATE_PS2), static_cast<uint32>(FRAME_RATE_MAX));
}

// Seconds of real time the last frame took, clamped to the engine's longest
// step and not scaled by the time multiplier.
static float s_fRealFrameSeconds = 1.0f / FRAME_RATE_PS2;

float PS2FrameFraction()
{
    // A cap of 30 does not guarantee a 33 ms frame. Use the same
    // unscaled delta as StepTime, including frames that missed their slot.
    return s_fRealFrameSeconds * FRAME_RATE_PS2;
}

static GameplayCadence s_cadence;
static FrameTicks s_pauseTicks;
static bool s_gameplayPaused;
static int s_boundaryTicks;
static int s_previousBoundaryTicks;
static int s_intervalTicks;
static TimeScaleStep s_timeScale;

void HoldTimeScaleUntilBoundary(float scale)
{
    if (!s_cadence.endsFrame) {
        s_timeScale.heldScale = scale;
        s_timeScale.remaining = static_cast<float>(s_cadence.BoundaryOffset());
    }
}

void TimeScalePulse(float multiplier, float pulse, float retention)
{
    s_timeScale.pulseScale = multiplier;
    s_timeScale.pulse = pulse;
    s_timeScale.retention = retention;
}

float TimeScaleActiveSeconds()
{
    return s_timeScale.activeSeconds;
}

void BeginGameplayScene()
{
    s_cadence.BeginScene();
}

unsigned GameplaySceneFrame()
{
    return s_cadence.sceneFrame;
}

int GameplayBoundaryTicks()
{
    return s_boundaryTicks;
}

int GameplayStepStartTick()
{
    return g_pSysInterface->PreFrameTime.secs + (s_cadence.startsFrame ? s_previousBoundaryTicks : 0);
}

int GameplayIntervalStartTick()
{
    return g_pSysInterface->FrameTime.secs - s_intervalTicks;
}

bool ScriptFrameTick()
{
    return !s_gameplayPaused && s_cadence.startsFrame;
}

bool PS2FrameRate()
{
    return FrameRateSDL() == FRAME_RATE_PS2;
}

bool PS2FrameTick()
{
    return !s_gameplayPaused && s_cadence.endsFrame;
}

float PS2FrameDecay(float fFactor)
{
    return FrameDecay(fFactor, PS2FrameFraction());
}

float PS2FrameLerp(float fFraction)
{
    return FrameBlend(fFraction, PS2FrameFraction());
}

float PS2FieldFraction()
{
    return PS2FrameFraction() * 2.0f;
}

uint32 FrameRateSDL()
{
    if (!s_lFrameRate)
        s_lFrameRate = FrameRateFromValue(Settings().lFrameRate);
    return s_lFrameRate;
}

void FrameRateApplySettings()
{
    char *pData = 0;
    if (g_pSysInterface && g_pSysInterface->GetOption("FrameRate", &pData))
        return;
    s_lFrameRate = 0;
}

void SetHostOptions(int lCount, char **ppOptions)
{
    s_lHostOptions = lCount;
    s_ppHostOptions = ppOptions;
}

static void ApplyHostOptions(ZSysInterface *pSysInterface)
{
    for (int i = 0; i < s_lHostOptions; i++) {
        MYSTR sName(s_ppHostOptions[i]);
        char *pszName = sName;
        char *pszValue = strchr(pszName, '=');
        if (pszValue)
            *pszValue++ = 0;
        else
            pszValue = const_cast<char *>("1");
        pSysInterface->SetOption(pszName, pszValue);
    }
}

static ZSysInputSDL *Input()
{
    return static_cast<ZSysInputSDL *>(SysInput::instance);
}

static int32 TimeOutOption(const char *pszName)
{
    char *pszValue;
    if (g_pSysInterface->GetOption(pszName, &pszValue))
        return atol(pszValue);
    return -1;
}

static bool IsTimeOutAllowed(const char *pzScene)
{
    return stristr(pzScene, "hitmanbl") != 0;
}

bool IsGameplayTimeOutAllowed(const char *pzScene)
{
    if (g_pSysInterface->GetOption("DisableAutoIngamePause", 0))
        return false;
    if (stristr(pzScene, "_main"))
        return true;
    return stristr(pzScene, "hideout") != 0;
}

static bool IsDialogOnTop(ZXMLGUISystem *pXMLGUISystem)
{
    IWindowInterface *pTop = pXMLGUISystem->GetTopWindow();
    return pTop && (pTop->IsDialog() || pTop->IsTRC());
}

static void DemoCallback()
{
    SysInput::instance->UnSetTimeoutCallback();
    ZXMLGUISystem *pXMLGUISystem = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    IWindowInterface *pTop = pXMLGUISystem->GetTopWindow();
    if (IsDialogOnTop(pXMLGUISystem) || (pTop && stristr(pTop->GetName(), "CreditsMenu"))) {
        Input()->ClearInactiveTime();
        SysInput::instance->SetTimeoutCallback(DemoCallback, g_lDemoTimeOutMS);
        return;
    }
    g_pEngineData->LoadScene("attractmode.gms");
    g_pEngineData->ControlSceneChange();
}

void DemoGameplayCallback()
{
    SysInput::instance->UnSetTimeoutCallback();
    ZXMLGUISystem *pXMLGUISystem = g_pGameData->GetMenuElements()->GetXMLGUISystem();
    ZGui *pGUI = static_cast<ZHM3GameData *>(g_pGameData)->GetGUI();
    if (pXMLGUISystem->GetNumOfWindows() > 0 || IsDialogOnTop(pXMLGUISystem) || pGUI->IsMapOpen() || g_pSysInterface->m_bMoviePlaying) {
        Input()->ClearInactiveTime();
        SysInput::instance->SetTimeoutCallback(DemoGameplayCallback, g_lDemoGameplayTimeOutMS);
        return;
    }
    pGUI->MenuOpened(true, ZGui::eHM3IngameMenu);
    pXMLGUISystem->ActivateMenu("IngameMenu", true);
}

ZSysInterfaceSDL::ZSysInterfaceSDL(int32 hInstance)
    : ZSysInterface(hInstance)
{
    m_bAfterNuke = false;
    m_bStillFrame = false;
    m_bRestartEngineFlag = false;
    m_lTimeOffset = 0;
    m_lActualTime = 0;
    m_lStartUpperLeftPos[0] = -1;
    m_lStartUpperLeftPos[1] = -1;
    m_hInstance = hInstance;
    m_lResolution[0] = 0;
    m_lResolution[1] = 0;
    m_refZCamera = 0;
    g_pRenderDll = 0;
    m_pSetupWindow = 0;
    m_bViewsLocked = false;
    m_bInitialized = false;
    m_pSoundDll = 0;
    MasterHwnd = 0;
    MainhWnd = 0;
    FrameTime = 0;
    PreFrameTime = 0;
    m_pEngineData = 0;
    m_pConfiguration = 0;
    g_pSysInterface = this;
    WindowFirst = 0;
    m_bFullScreen = true;
    g_pEngineData = 0;
    m_bScriptDebug = false;
    m_bScriptDebugPrint = false;
    m_bUseGameController = true;
    m_iHeroControlMode = 1;
}

ZSysInterfaceSDL::~ZSysInterfaceSDL()
{
    g_pSysInterface = 0;
}

void ZSysInterfaceSDL::Init()
{
    if (!m_bAfterNuke) {
        g_lDemoTimeOutMS = 0;
        g_lDemoGameplayTimeOutMS = 0;
        g_lDemoFinalTimeOutMS = 0;
    }
    SetGameName(0);
    m_bRestartEngineFlag = true;
}

void ZSysInterfaceSDL::PrintStatus(bool)
{
    g_pSysFile->PrintStatus();
}

void ZSysInterfaceSDL::ParseOptions()
{
    s_lFrameRate = 0;
    ApplyHostOptions(this);
    if (CliOptions().szScene[0])
        SetOption("DefaultScene", CliOptions().szScene);
    // On PC, ZHitman3::Initialize leaves auto-aim off by default (the PS2 code
    // asks CConfiguration::GetGenericBool("AutoAim", true), which falls back to
    // GetOption when the profile has no saved entry).
    char *pExistingAutoAim = 0;
    if (Settings().bPcTuning && !GetOption("AutoAim", &pExistingAutoAim))
        SetOption("AutoAim", "0");
    ZSysInterface::ParseOptions();
    char *pData;
    if (GetOption("ProjectPath", &pData)) {
        m_sProjectPath = pData;
        NormalizePath(&m_sProjectPath);
        if (strcasecmp(m_sProjectPath, "host0:\\") == 0)
            m_sProjectPath = "host0:";
    }
    if (GetOption("ScriptDebugPrint", &pData))
        m_bScriptDebugPrint = true;
    if (GetOption("LoadFilter", &pData))
        g_pSysFile->SetLoadFilter(pData);
    // openbloodmoney <disc> FrameRate=60 (or =display) overrides the launcher, for
    // test scripts.
    if (GetOption("FrameRate", &pData))
        s_lFrameRate = FrameRateFromValue(SettingsParseFrameRate(pData));
    if (FrameRateSDL() != FRAME_RATE_PS2)
        SDL_Log("frame rate: %u fps", FrameRateSDL());
}

void ZSysInterfaceSDL::InitConfiguration()
{
    CConfiguration *pConfiguration = new CConfiguration;
    m_pConfiguration = pConfiguration;
    pConfiguration->Load();
    // The look options and subtitles are the port's settings.
    DefaultOptionsApplySettings();
    // The scripted target PIP is on by default. Its first frame still paints
    // the whole picture with the camera backdrop (see
    // docs/development/port/stability.md); OPENBLOOD_PIP=0 turns it off for a
    // session where that frame wedges the GPU.
    const char *pszPip = SDL_getenv("OPENBLOOD_PIP");
    if (pszPip && atoi(pszPip) == 0)
        pConfiguration->SetGenericOption("PipCamEnabled", false);
}

bool ZSysInterfaceSDL::IsControllerConnected(uint32 iControllerNum)
{
    return SysInput::instance->IsControllerConnected(static_cast<uint8>(iControllerNum));
}

void ZSysInterfaceSDL::SetGameName(const char *NewGameName)
{
    m_sGameName = NewGameName;
}

void ZSysInterfaceSDL::SetEngineData(ZEngineDataBase *pEngineData)
{
    ZEngineDataBase *pPrevious = m_pEngineData;
    m_pEngineData = 0;
    if (pPrevious)
        delete pPrevious;
    m_pEngineData = pEngineData;
    g_pEngineData = pEngineData;
}

MYSTR ZSysInterfaceSDL::ConvertFileName(const char *pName)
{
    MYSTR sFileName;
    if (strlen(pName) >= 2 && pName[1] != ':' && memcmp(pName, "\\\\", 2) != 0 && m_sProjectPath.Length() != 0)
        sFileName += m_sProjectPath;
    sFileName += pName;
    return sFileName;
}

void ZSysInterfaceSDL::RunMain(char *StartCmdLine)
{
    SetCmdLine(StartCmdLine);
    while (RunMainOnce(true)) {
    }
}

bool ZSysInterfaceSDL::RunMainOnce(bool UpdateViews)
{
    PumpEvents();
    if (m_bQuit)
        return false;
    if (!m_bInitialized) {
        if (!m_bRestartEngineFlag)
            return false;
        SetGameName(0);
        m_bRestartEngineFlag = false;
        g_pSysFile->Restart();
        if (!StartUpMain())
            return false;
        m_bInitialized = true;
    }
    NormalMainLoop(UpdateViews);
    return !m_bQuit;
}

bool ZSysInterfaceSDL::StartUpMain()
{
    const char *pFileName;
    if (!m_bAfterNuke) {
        if (!ReadCmdLine(m_sCmdLine))
            return false;
        ParseOptions();
        pFileName = m_sDefaultScene.AsChar();
        if (!*pFileName)
            pFileName = m_sProjectFile.AsChar();
    } else {
        pFileName = m_sCmdLine.AsChar();
    }
    m_bDisplayStatCounter = true;
    InitConfiguration();
    ResetTime();
    CalcCycSec();
    ZRenderDllSDL *pRenderDll = new ZRenderDllSDL;
    g_pRenderDll = pRenderDll;
    pRenderDll->Init();
    LoaderSequenceRegisterSDL();
    // Quick Play may need the renderer to present the native loader while
    // preparing a world. Keep the configured startup scene if validation fails.
    if (!m_bAfterNuke && !CliOptions().szScene[0]) {
        if (const char *scene = LauncherQuickStartScene()) {
            m_sDefaultScene = scene;
            pFileName = m_sDefaultScene.AsChar();
        }
    }
    if (!strcasecmp(pFileName, "bootmenu.gms") || !strcasecmp(pFileName, "attractmode.gms"))
        g_pSysInterface->WindowFirst->ProgressBar(0.1f, 0xff7f0000, 0xff7f0000);
    CrashContextSetScene(pFileName);
    ZEngineDataBase *pEngineData = new ZEngineDataBase(pFileName);
    m_pEngineData = pEngineData;
    g_pEngineData = pEngineData;
    m_pSoundDll = 0;
    // Script traces normally omit sound. AI replays can opt into a silent
    // mixer whose sample clock advances with the deterministic frame.
    if (!GetOption("DisableAudio", 0) && (!DeterministicSDL() || SDL_getenv("OPENBLOOD_DETERMINISTIC_AUDIO")))
        m_pSoundDll = new ZDllSoundSDL;
    m_pEngineData->StartUp();
    ResetTime();
    m_lIsActive = 1;
    return true;
}

static double InterfaceDeltaMilliseconds(uint64 lStart)
{
    static uint64 lFrequency = SDL_GetPerformanceFrequency();
    return static_cast<double>(SDL_GetPerformanceCounter() - lStart) * 1000.0 / static_cast<double>(lFrequency);
}

void ZSysInterfaceSDL::NormalMainLoop(bool UpdateViews)
{
    bool bHeld = false;
    while (DebugServerHoldFrame() && !m_bQuit) {
        bHeld = true;
        PumpEvents();
    }
    if (bHeld && !DeterministicSDL())
        m_lTimeOffset = TimeStampCounter(0, 0) - static_cast<int64>(EE_CYCLES_PER_SECOND / FrameRateSDL());
    DebugUiApplyPending();
    if (g_pEngineData && g_pSysInterface) {
        CrashContextSetScene(g_pEngineData->GetSceneName());
        CrashContextSetFrame(g_pSysInterface->m_lFrameCount, static_cast<float>(g_pSysInterface->m_fRealTime.secs >> 10));
    }
    if (g_lDemoFinalTimeOutMS == 0)
        g_lDemoFinalTimeOutMS = TimeOutOption("DemoFinalTimeOut");
    if (g_lDemoGameplayTimeOutMS == 0) {
        g_lDemoGameplayTimeOutMS = TimeOutOption("DemoGameplayTimeOut");
        if (g_lDemoGameplayTimeOutMS > 0 && IsGameplayTimeOutAllowed(m_sDefaultScene.AsChar()))
            SysInput::instance->SetTimeoutCallback(DemoGameplayCallback, g_lDemoGameplayTimeOutMS);
    }
    if (g_lDemoFinalTimeOutMS >= 0 && g_lDemoFinalTimeOutMS < m_fRealTime.secs) {
        g_pEngineData->LoadScene("hitmanbloodmoney.gms");
        g_pEngineData->ControlSceneChange();
    }
    if (g_lDemoTimeOutMS == 0) {
        g_lDemoTimeOutMS = TimeOutOption("DemoTimeOut");
        if (g_lDemoTimeOutMS > 0 && IsTimeOutAllowed(m_sDefaultScene.AsChar()))
            SysInput::instance->SetTimeoutCallback(DemoCallback, g_lDemoTimeOutMS);
    }
    if (!m_lIsActive)
        return;
    StepFrameTime();
    if (FrameTime.secs < 0) {
        m_pEngineData->LoadScene(m_pEngineData->GetSceneName());
        m_pEngineData->ControlSceneChange();
        return;
    }
    if (SaveTestFrame() || QuickSaveFrame())
        return;
    SaveProfileFrame();
    CliMenuFrame();
    ModRuntimeFrame();
    uint64 lStart = SDL_GetPerformanceCounter();
    if (Input())
        Input()->BeginFrame();
    m_pEngineData->MainLoop(UpdateViews);
    DebugStatsAddMainLoop(static_cast<float>(InterfaceDeltaMilliseconds(lStart)));
}

void ZSysInterfaceSDL::PumpEvents()
{
    SDL_Event Event;
    while (SDL_PollEvent(&Event)) {
        if (Event.type == SDL_EVENT_QUIT)
            m_bQuit = true;
        // The launcher's settings over the game take the input.
        if (LauncherSettingsProcessEvent(Event))
            continue;
        if (Event.type == SDL_EVENT_KEY_DOWN && !Event.key.repeat &&
            SettingsActionMatchesKey(INPUT_ACTION_RELOAD_MODS, Event.key.scancode))
            ModRuntimeReload();
        if (Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN &&
            SettingsActionMatchesGamepad(INPUT_ACTION_RELOAD_MODS, Event.gbutton.button))
            ModRuntimeReload();
        InputHandleEvent(Event);
    }
}

void ZSysInterfaceSDL::DumpAutoShots() {}

TIMETYPE ZSysInterfaceSDL::StepTime()
{
    if (m_fTimeMultiplier_override != -1.0f) {
        Set_TimeMultiplier(m_fTimeMultiplier_override);
        m_fTimeMultiplier_override = -1.0f;
    }
    int64 lPrevious = m_lTimeOffset;
    m_lTimeOffset = TimeStampCounter(0, 0);
    int64 lTimePassed = m_lTimeOffset - lPrevious;
    if (s_lFramesLeft == -2) {
        const char *pszFrames = SDL_getenv("OPENBLOOD_FRAMES");
        s_lFramesLeft = pszFrames ? SDL_strtoll(pszFrames, 0, 10) : -1;
    }
    if (s_lFramesLeft >= 0 && s_lFramesLeft-- == 0) {
        m_bQuit = true;
        // OPENBLOOD_RETURN_TO_LAUNCHER=N: the first N sessions that --frames
        // ends go back to the launcher instead, as its Quit to launcher does,
        // and the next session counts its frames again (with
        // OPENBLOOD_LAUNCHER_PLAY=quick the launcher starts the mission again).
        static int32 s_lReturnsLeft = -2;
        if (s_lReturnsLeft == -2) {
            const char *pszReturns = SDL_getenv("OPENBLOOD_RETURN_TO_LAUNCHER");
            s_lReturnsLeft = pszReturns ? SDL_atoi(pszReturns) : 0;
        }
        if (s_lReturnsLeft > 0) {
            s_lReturnsLeft--;
            LauncherRequestReturn();
            s_lFramesLeft = -2;
        }
    }
    if (DeterministicSDL()) {
        lTimePassed = static_cast<int64>(EE_CYCLES_PER_SECOND / FrameRateSDL());
        s_lVirtualFrame += lTimePassed;
        s_lVirtualCycles = s_lVirtualFrame;
        m_lTimeOffset = static_cast<int64>(s_lVirtualFrame);
    }
    // Not CycSec: save states carry it, and one written before the counter
    // ran at the EE clock would scale time by the old host rate.
    const float fCycSec = static_cast<float>(EE_CYCLES_PER_SECOND);
    // A replay advances exactly one frame. The integer EE cycle count
    // above truncates at rates that don't divide the counter frequency.
    s_fRealFrameSeconds = DeterministicSDL() ? 1.0f / FrameRateSDL() : static_cast<float>(lTimePassed) / fCycSec;
    if (s_fRealFrameSeconds > MAX_FRAME_STEP_SECONDS)
        s_fRealFrameSeconds = MAX_FRAME_STEP_SECONDS;
    // StepFrameTime freezes gameplay via FrameTimeOffset. Menus and audio
    // still need a running clock, without consuming gameplay's fractional ticks.
    // Mask the previous script and vision events until the cadence resumes.
    s_gameplayPaused = g_pEngineData && g_pEngineData->IsPaused() && g_pEngineData->m_lDontDrawFrame < 0;
    if (s_gameplayPaused) {
        m_lActualTime += lTimePassed;
        m_fRealPreTime = m_fActualTime;
        m_fRealTimeDelta = s_fRealFrameSeconds;
        m_fActualTimeDelta = s_fRealFrameSeconds;
        m_fActualTime.secs += s_pauseTicks.Advance(s_fRealFrameSeconds);
        m_fRealTime = m_fActualTime;
        return m_fActualTime;
    }
    // Give the scheduler one full budget at the start of each 30 Hz
    // interval. The very first pass must run before any actor can move.
    s_cadence.Advance(s_fRealFrameSeconds, PS2FrameRate());
    // Instinct mode and Lua time-dilation mods can scale gameplay time.
    float scale;
    m_fActualTimeDelta = s_timeScale.Advance(s_fRealFrameSeconds, m_fTimeMultiplier, PortModTimeScale(), scale);
    m_lActualTime += lTimePassed;
    m_fRealPreTime = m_fActualTime;
    m_fRealTimeDelta = m_fActualTimeDelta;
    const int deltaTicks = m_frameTicks.Advance(m_fActualTimeDelta);
    m_fActualTime.secs += deltaTicks;
    // Keep the scaled ticks from the last boundary, including the part
    // of the previous render step that crossed it. Pauses add no time.
    s_intervalTicks = (s_cadence.startsFrame ? -s_boundaryTicks : s_intervalTicks) + deltaTicks;
    s_previousBoundaryTicks = s_boundaryTicks;
    s_boundaryTicks = m_frameTicks.Offset(s_cadence.BoundaryOffset() * scale);
    m_fRealTime = m_fActualTime;
    return m_fActualTime;
}

void ZSysInterfaceSDL::StillFrame()
{
    m_bStillFrame = true;
}

void ZSysInterfaceSDL::ClearTime()
{
    m_fRealTime = 0;
    PreFrameTime = 0;
    m_fActualTime = 0;
    m_frameTicks = FrameTicks();
    s_pauseTicks = FrameTicks();
    s_cadence = GameplayCadence();
    s_gameplayPaused = false;
    s_timeScale = TimeScaleStep();
    s_previousBoundaryTicks = 0;
    s_intervalTicks = 0;
    s_boundaryTicks = 0;
    ResetScriptRandom(m_bSRandDone ? m_lRandSeed : 0);
    m_lActualTime = 0;
    FrameTime = 0;
    DeltaFrameTime = 0;
    m_fActualTimeDelta = 0;
    m_fRealTimeDelta = 0;
    PortActionResetTimers();
    ResetTime();
}

void ZSysInterfaceSDL::ResetTime()
{
    m_fFrameTimeLastKey = 0;
    m_lTimeOffset = TimeStampCounter(0, 0);
}

void ZSysInterfaceSDL::CalcCycSec()
{
    CycSec = static_cast<float>(EE_CYCLES_PER_SECOND);
}

void ZSysInterfaceSDL::Sleep(V1 fMiliSeconds)
{
    SDL_DelayPrecise(static_cast<Uint64>(fMiliSeconds * 1000000.0f));
}

// The EE's cycle register for game code that budgets its own work per frame
// (ZActor::MoveToPosition allows 200,000 cycles of path requests). The host's
// own counter runs at another rate and differs from run to run, which made
// the scripts see a path ready in one deterministic run and not in the next.
uint32 HostCycleCount()
{
    return static_cast<uint32>(g_pSysInterface->TimeStampCounter(0, 0));
}

// EE cycles since the counter started. The value needs the EE's 64-bit long: as
// a 32-bit long (Windows) it wrapped every 14.6 s and the game clock jumped back.
ee_long ZSysInterfaceSDL::TimeStampCounter(char *, int32)
{
    if (DeterministicSDL()) {
        if (!s_lMainThread)
            s_lMainThread = SDL_GetCurrentThreadID();
        if (SDL_GetCurrentThreadID() == s_lMainThread)
            s_lVirtualCycles += VIRTUAL_CYCLES_PER_READ;
        return static_cast<ee_long>(s_lVirtualCycles);
    }
    static const uint64 s_lFrequency = SDL_GetPerformanceFrequency();
    const uint64 lCounter = SDL_GetPerformanceCounter();
    const uint64 lSeconds = lCounter / s_lFrequency;
    const uint64 lRemainder = lCounter % s_lFrequency;
    return static_cast<ee_long>(lSeconds * EE_CYCLES_PER_SECOND + lRemainder * EE_CYCLES_PER_SECOND / s_lFrequency);
}
