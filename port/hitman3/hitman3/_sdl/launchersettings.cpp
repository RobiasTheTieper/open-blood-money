#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "hitman3/gui/_sdl/saveimportsdl.h"
#include "hitman3/gui/_sdl/savesdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/debug/_sdl/debugserversdl.h"
#include "engine/drawing/old/_sdl/texturecachesdl.h"
#include "engine/mods/_sdl/modlua.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/webfilesdl.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/drawing/_sdl/loadersequencesdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include "engine/drawing/old/_sdl/viewportsdl.h"
#include "engine/zwindows/xmlinterface/system/_sdl/defaultoptionssdl.h"
#include "mobile/filepicker.h"
#include "hitman3/levelcontrol/levellinking.h"

namespace LauncherUI {

struct SWindowSize {
    int32 lWidth;
    int32 lHeight;
};

// Window sizes offered in windowed mode; the 4:3 ones show the game without
// bars, the wide ones leave room for them.
static const SWindowSize s_WindowSizes[] = {
    { 640, 480 }, { 960, 720 }, { 1024, 768 }, { 1280, 960 }, { 1440, 1080 }, { 1600, 1200 }, { 1920, 1440 },
    { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }
};

static const int32 s_Anisotropies[] = { 1, 2, 4, 8, 16 };

const char *const s_apszTabs[TAB_COUNT] = { "DISPLAY", "GRAPHICS", "AUDIO", "GAMEPLAY", "CONTROLS", "BUTTONS", "FILES" };
static const char *const s_apszTabHelp[TAB_COUNT] = {
    "Window mode, resolution, frame rate limit and brightness.",
    "Field of view, draw distance, anti-aliasing, ambient occlusion, lighting and textures.",
    "The game's volumes, EAX room reverb and subtitles.",
    "Default settings, fast loads, intro movies, HUD style, Instinct and photo mode.",
    "Controller status, sensitivity, dead zone, camera, aim assist and rumble.",
    "Bindings for game actions and port shortcuts, and the layouts' defaults.",
    "Game files and the directories used for saves and settings."
};

static void ModeName(const SDL_DisplayMode &Mode, char *pszName)
{
    SDL_snprintf(pszName, LAUNCHER_MODE_NAME, "%d x %d  %.0f HZ", Mode.w, Mode.h, static_cast<double>(Mode.refresh_rate));
}

static void DrawWindowSizeRow()
{
    SSettingsSDL &Display = Settings();
    static char s_aszNames[SDL_arraysize(s_WindowSizes) + 1][LAUNCHER_MODE_NAME];
    const char *apszNames[SDL_arraysize(s_WindowSizes) + 1];
    SWindowSize aSizes[SDL_arraysize(s_WindowSizes) + 1];
    int32 lCount = 0;
    int32 lCurrent = -1;
    for (uint32 i = 0; i != SDL_arraysize(s_WindowSizes); i++) {
        const SWindowSize &Size = s_WindowSizes[i];
        if (Size.lWidth == Display.lWindowWidth && Size.lHeight == Display.lWindowHeight)
            lCurrent = lCount;
        aSizes[lCount++] = Size;
    }
    if (lCurrent < 0) {
        lCurrent = lCount;
        aSizes[lCount].lWidth = Display.lWindowWidth;
        aSizes[lCount++].lHeight = Display.lWindowHeight;
    }
    for (int32 i = 0; i != lCount; i++) {
        SDL_snprintf(s_aszNames[i], LAUNCHER_MODE_NAME, "%d x %d%s", aSizes[i].lWidth, aSizes[i].lHeight,
            aSizes[i].lWidth * 3 == aSizes[i].lHeight * 4 ? "  (4:3)" : "");
        apszNames[i] = s_aszNames[i];
    }
    if (ChoiceRow("Window size", "Window size in pixels. Smaller displays fit the window to the available space.", &lCurrent, lCount,
            apszNames)) {
        Display.lWindowWidth = aSizes[lCurrent].lWidth;
        Display.lWindowHeight = aSizes[lCurrent].lHeight;
        GpuApplyDisplaySettings(0, s_Launcher.pWindow);
    }
}

static void DrawResolutionRow()
{
    SSettingsSDL &Display = Settings();
    static char s_aszNames[LAUNCHER_MAX_MODES + 1][LAUNCHER_MODE_NAME];
    const char *apszNames[LAUNCHER_MAX_MODES + 1];
    SDL_strlcpy(s_aszNames[0], "DESKTOP", LAUNCHER_MODE_NAME);
    apszNames[0] = s_aszNames[0];
    int32 lCurrent = 0;
    for (int32 i = 0; i != s_Launcher.lNrModes; i++) {
        const SDL_DisplayMode &Mode = s_Launcher.aModes[i];
        ModeName(Mode, s_aszNames[i + 1]);
        apszNames[i + 1] = s_aszNames[i + 1];
        if (Display.lFullscreenWidth > 0 && Mode.w == Display.lFullscreenWidth && Mode.h == Display.lFullscreenHeight &&
            SDL_fabsf(Mode.refresh_rate - Display.fFullscreenRefresh) < 0.5f)
            lCurrent = i + 1;
    }
    if (!ChoiceRow("Resolution", "The display mode in fullscreen. Desktop keeps the current one.", &lCurrent, s_Launcher.lNrModes + 1,
            apszNames))
        return;
    if (lCurrent == 0) {
        Display.lFullscreenWidth = 0;
        Display.lFullscreenHeight = 0;
        Display.fFullscreenRefresh = 0.0f;
    } else {
        const SDL_DisplayMode &Mode = s_Launcher.aModes[lCurrent - 1];
        Display.lFullscreenWidth = Mode.w;
        Display.lFullscreenHeight = Mode.h;
        Display.fFullscreenRefresh = Mode.refresh_rate;
    }
    GpuApplyDisplaySettings(0, s_Launcher.pWindow);
}

static const char *const s_apszWindowModes[WINDOW_MODE_COUNT] = { "WINDOWED", "BORDERLESS", "FULLSCREEN" };
static const char *const s_apszGraphicsApis[GRAPHICS_API_COUNT] = { "AUTO", "VULKAN", "DIRECTX 12" };
static const int32 s_RenderScales[] = { RENDER_SCALE_MIN, 67, 75, RENDER_SCALE_NATIVE, 200, 300, RENDER_SCALE_MAX };
static const char *const s_apszRenderScales[] = { "50%", "67%", "75%", "100%", "200%", "300%", "400%" };
static const char *const s_apszAnisotropy[] = { "OFF", "2X", "4X", "8X", "16X" };
static const char *const s_apszAntiAliasing[ANTI_ALIASING_COUNT] = { "OFF", "FXAA", "4X SSAA", "2X MSAA", "4X MSAA", "8X MSAA" };
static const char *const s_apszLauncherThemes[LAUNCHER_THEME_COUNT] = { "AUTOMATIC", "LIGHT", "DARK" };
static const int32 s_FrameRates[] = { FRAME_RATE_PS2, FRAME_RATE_HIGH, 120, 144, FRAME_RATE_MAX, FRAME_RATE_DISPLAY };
static const char *const s_apszFrameRates[] = { "30", "60", "120", "144", "240", "MATCH DISPLAY" };

// One of a mod's settings as a row: on the mod's card on the MODS page, and on
// the Settings tab it names ("tab" in mod.json). A setting whose "requires" is
// off (or a built-in mod's setting while the mod's toggle is off) shows but
// cannot be changed.
void ModSettingRow(int32 lMod, int32 lSetting, const char *pszFallbackHelp)
{
    const SModSettingDef *pDef = ModManagerSettingGet(lMod, lSetting);
    const SModInfo *pMod = ModManagerGet(lMod);
    if (!pDef || !pMod)
        return;
    const bool bEnabled = (pMod->bBuiltin || !ModManagerSafeMode()) && ModManagerSettingEnabled(lMod, lSetting);
    const char *pszHelp = pDef->szHelp[0] ? pDef->szHelp : pszFallbackHelp;
    const char *pszLabel = SentenceCase(pDef->szLabel);
    if (pDef->eType == MOD_SETTING_BOOL && pDef->lChoiceCount == 2) {
        // A bool with names for off and on ("Classic", "Modern").
        static char s_aszBoolNames[2][48];
        const char *apszNames[2];
        for (int32 c = 0; c < 2; c++) {
            SDL_strlcpy(s_aszBoolNames[c], Upper(pDef->aszChoices[c]), sizeof(s_aszBoolNames[c]));
            apszNames[c] = s_aszBoolNames[c];
        }
        int32 lChoice = pDef->bValueBool ? 1 : 0;
        if (ChoiceRow(pszLabel, pszHelp, &lChoice, 2, apszNames) && bEnabled)
            ModManagerSettingSetBool(lMod, lSetting, lChoice != 0);
    } else if (pDef->eType == MOD_SETTING_BOOL) {
        bool bVal = pDef->bValueBool;
        if (ToggleRow(pszLabel, pszHelp, &bVal, bEnabled))
            ModManagerSettingSetBool(lMod, lSetting, bVal);
    } else if (pDef->eType == MOD_SETTING_INT) {
        int32 lVal = static_cast<int32>(pDef->dValueNum);
        int32 lStep = SDL_max(1, static_cast<int32>(pDef->dStep));
        if (IntRow(pszLabel, pszHelp, &lVal, static_cast<int32>(pDef->dMin), static_cast<int32>(pDef->dMax), lStep, "%d", 0,
                static_cast<int32>(pDef->dDefaultNum)) &&
            bEnabled)
            ModManagerSettingSetNumber(lMod, lSetting, static_cast<double>(lVal));
    } else if (pDef->eType == MOD_SETTING_FLOAT) {
        float fVal = static_cast<float>(pDef->dValueNum);
        float fStep = pDef->dStep > 0.0 ? static_cast<float>(pDef->dStep) : 0.1f;
        if (FloatRow(pszLabel, pszHelp, &fVal, static_cast<float>(pDef->dMin), static_cast<float>(pDef->dMax), fStep, "%.2f",
                static_cast<float>(pDef->dDefaultNum)) &&
            bEnabled)
            ModManagerSettingSetNumber(lMod, lSetting, static_cast<double>(fVal));
    } else if (pDef->eType == MOD_SETTING_CHOICE && pDef->lChoiceCount > 0) {
        static char s_aszSetChoices[MOD_MAX_SETTING_CHOICES][48];
        const char *apszSetChoices[MOD_MAX_SETTING_CHOICES];
        for (int32 c = 0; c < pDef->lChoiceCount; c++) {
            SDL_strlcpy(s_aszSetChoices[c], Upper(pDef->aszChoices[c]), sizeof(s_aszSetChoices[c]));
            apszSetChoices[c] = s_aszSetChoices[c];
        }
        int32 lChoice = pDef->lValueChoice;
        if (ChoiceRow(pszLabel, pszHelp, &lChoice, pDef->lChoiceCount, apszSetChoices) && bEnabled)
            ModManagerSettingSetChoice(lMod, lSetting, lChoice);
    } else if (pDef->eType == MOD_SETTING_STRING) {
        char szEdited[MOD_SETTING_STRING_MAX + 1];
        if (TextRow(pszLabel, pszHelp, pDef->szValueStr, pDef->lMaxLength, szEdited, sizeof(szEdited), bEnabled))
            ModManagerSettingSetString(lMod, lSetting, szEdited);
    } else if (pDef->eType == MOD_SETTING_ACTION) {
        if (ActionRow(pszLabel, pszHelp, "APPLY", bEnabled))
            ModManagerSettingActivate(lMod, lSetting);
    }
}

// The heading a mod's setting sits under on a Settings tab: its "group", or
// for an installed mod that names none, the mod's name, so the player sees
// where it comes from. A built-in mod's ungrouped settings sit with the tab's own.
static const char *ModSettingGroup(const SModInfo *pMod, const SModSettingDef *pDef)
{
    if (pDef->szGroup[0])
        return pDef->szGroup;
    return pMod->bBuiltin ? "" : pMod->szName;
}

// Only the built-in mods' settings sit on the Settings tabs; an installed
// mod's are on its own page, opened from the MODS list.
static bool ModSettingOnTab(const SModInfo *pMod, const SModSettingDef *pDef, const char *pszTab)
{
    return pMod && !pMod->bError && pMod->bBuiltin && SDL_strcmp(pDef->szTab, pszTab) == 0;
}

// The mods' settings for a tab's group (the tab draws the heading).
static void DrawModSettings(const char *pszTab, const char *pszGroup)
{
    const int32 lCount = ModManagerCount();
    for (int32 i = 0; i < lCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        for (int32 s = 0; pMod && s < pMod->lSettingCount; s++) {
            const SModSettingDef *pDef = &pMod->aSettings[s];
            if (ModSettingOnTab(pMod, pDef, pszTab) && ModManagerSettingVisible(i, s) &&
                SDL_strcasecmp(ModSettingGroup(pMod, pDef), pszGroup) == 0)
                ModSettingRow(i, s, pMod->szDescription);
        }
    }
}

// The mods' settings for a tab in the groups the tab does not draw itself,
// each under its heading.
void DrawOtherModSettings(const char *pszTab, const char *const *ppszDrawn, int32 lDrawn)
{
    const char *apszGroups[MOD_MAX_COUNT * MOD_MAX_SETTINGS];
    int32 lGroups = 0;
    const int32 lCount = ModManagerCount();
    for (int32 i = 0; i < lCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        for (int32 s = 0; pMod && s < pMod->lSettingCount; s++) {
            const SModSettingDef *pDef = &pMod->aSettings[s];
            if (!ModSettingOnTab(pMod, pDef, pszTab))
                continue;
            const char *pszGroup = ModSettingGroup(pMod, pDef);
            bool bKnown = false;
            for (int32 d = 0; d < lDrawn && !bKnown; d++)
                bKnown = SDL_strcasecmp(ppszDrawn[d], pszGroup) == 0;
            for (int32 g = 0; g < lGroups && !bKnown; g++)
                bKnown = SDL_strcasecmp(apszGroups[g], pszGroup) == 0;
            if (!bKnown)
                apszGroups[lGroups++] = pszGroup;
        }
    }
    for (int32 g = 0; g < lGroups; g++) {
        if (apszGroups[g][0])
            GroupLabel(Upper(apszGroups[g]));
        DrawModSettings(pszTab, apszGroups[g]);
    }
}

void ResetDisplay()
{
    SSettingsSDL &Display = Settings();
    SSettingsSDL Defaults;
    SettingsDefaults(&Defaults);
    Display.lWindowMode = Defaults.lWindowMode;
    Display.lWindowWidth = Defaults.lWindowWidth;
    Display.lWindowHeight = Defaults.lWindowHeight;
    Display.lFullscreenWidth = Defaults.lFullscreenWidth;
    Display.lFullscreenHeight = Defaults.lFullscreenHeight;
    Display.fFullscreenRefresh = Defaults.fFullscreenRefresh;
    Display.bVSync = Defaults.bVSync;
    Display.lAspect = Defaults.lAspect;
    Display.lRenderScale = Defaults.lRenderScale;
    Display.lBrightness = Defaults.lBrightness;
    Display.lFrameRate = Defaults.lFrameRate;
    Display.lUiScale = Defaults.lUiScale;
    Display.lLauncherTheme = Defaults.lLauncherTheme;
    GpuApplyDisplaySettings(0, s_Launcher.pWindow);
}

static void DrawRenderScaleRow()
{
    SSettingsSDL &S = Settings();
    int32 lChoice = 0;
    for (uint32 i = 0; i != SDL_arraysize(s_RenderScales); i++) {
        if (s_RenderScales[i] <= S.lRenderScale)
            lChoice = static_cast<int32>(i);
    }
    const char *pszHelp = DISPLAY_FULLSCREEN_ONLY
        ? "100% draws the game at the screen's own resolution. Lower draws fewer pixels and scales them up: a softer picture, "
          "HUD included, that runs faster and saves battery. 200% and up draw it larger and scale it down for smoother edges, at a "
          "much higher cost."
        : "100% draws the game at the window's own resolution. Lower draws fewer pixels and scales them up: a softer picture, HUD "
          "included, and the biggest saving on a slow graphics card. 200% and up draw it larger and scale it down for smoother "
          "edges, at a much higher cost.";
    if (ChoiceRow("Render resolution", RestartHelp(pszHelp), &lChoice, SDL_arraysize(s_RenderScales), s_apszRenderScales))
        S.lRenderScale = s_RenderScales[lChoice];
}

// The row's positions: Original (desktop only), Auto, then UI_SCALE_MIN to
// UI_SCALE_MAX a step apart.
static void DrawUiScaleRow()
{
    enum {
        POSITION_ORIGINAL,
        POSITION_AUTO,
        POSITION_MIN,
        POSITION_MAX = POSITION_MIN + (UI_SCALE_MAX - UI_SCALE_MIN) / UI_SCALE_STEP
    };
    SSettingsSDL &S = Settings();
    GpuUpdateUiScale();
    char szValue[16];
    int32 lPosition;
    if (S.lUiScale == UI_SCALE_ORIGINAL) {
        lPosition = POSITION_ORIGINAL;
        SDL_strlcpy(szValue, "ORIGINAL", sizeof(szValue));
    } else if (S.lUiScale == UI_SCALE_AUTO) {
        const bool bPc = !DISPLAY_FULLSCREEN_ONLY && PcGameAvailable() && !Xbox360Source(S.szPcInstallPath) && !TouchControlsActive();
        lPosition = POSITION_AUTO;
        SDL_strlcpy(szValue, bPc ? "AUTO (PC)" : "AUTO", sizeof(szValue));
    } else {
        lPosition = POSITION_MIN + (S.lUiScale - UI_SCALE_MIN) / UI_SCALE_STEP;
        // IntRow's format: the percent sign stays doubled.
        SDL_snprintf(szValue, sizeof(szValue), "%d%%%%", S.lUiScale);
    }
    if (!IntRow("UI scale",
            DISPLAY_FULLSCREEN_ONLY
                ? "Auto follows the display density. 100% uses the PC game's pixel size."
                : "The size of the HUD and menus. Original draws them as small as the PC game does, and as at 1080p on larger screens. A "
                  "percentage fills the same share of the picture at every resolution; 100% is the Xbox 360's size. Auto is Original with "
                  "the PC game's files and 100% otherwise.",
            &lPosition, DISPLAY_FULLSCREEN_ONLY ? POSITION_AUTO : POSITION_ORIGINAL, POSITION_MAX, 1, szValue, 0, POSITION_AUTO))
        return;
    if (lPosition == POSITION_ORIGINAL)
        S.lUiScale = UI_SCALE_ORIGINAL;
    else if (lPosition == POSITION_AUTO)
        S.lUiScale = UI_SCALE_AUTO;
    else
        S.lUiScale = UI_SCALE_MIN + (lPosition - POSITION_MIN) * UI_SCALE_STEP;
}

static void DrawDisplayTab()
{
    SSettingsSDL &S = Settings();
    if (DISPLAY_FULLSCREEN_ONLY) {
        int lWidth = 0, lHeight = 0;
        char szSize[LAUNCHER_MODE_NAME];
        if (SDL_GetWindowSizeInPixels(s_Launcher.pWindow, &lWidth, &lHeight)) {
            SDL_snprintf(szSize, sizeof(szSize), "%d X %d", lWidth, lHeight);
            InfoRow("Fullscreen resolution", szSize);
        }
    } else {
        if (ChoiceRow("Window mode", "Windowed, borderless fullscreen or exclusive fullscreen. F11 switches in game.",
                &S.lWindowMode, WINDOW_MODE_COUNT, s_apszWindowModes))
            GpuApplyDisplaySettings(0, s_Launcher.pWindow);
        if (S.lWindowMode == WINDOW_MODE_WINDOWED)
            DrawWindowSizeRow();
        else if (S.lWindowMode == WINDOW_MODE_FULLSCREEN)
            DrawResolutionRow();
    }
    DrawRenderScaleRow();
#if defined(SDL_PLATFORM_WINDOWS)
    // The device is made at start (the game keeps the launcher's), so a change
    // takes effect next time.
    const char *pszDriver = s_Launcher.pDevice ? SDL_GetGPUDeviceDriver(s_Launcher.pDevice) : 0;
    const char *pszNow = "Vulkan";
    if (!pszDriver)
        pszNow = "none";
    else if (SDL_strcmp(pszDriver, "direct3d12") == 0)
        pszNow = "DirectX 12";
    char szApiHelp[256];
    SDL_snprintf(szApiHelp, sizeof(szApiHelp),
        "Auto uses Vulkan, or DirectX 12 where Vulkan is missing. If something draws wrongly, try the other. Takes effect the next "
        "time Open Blood Money starts (now %s).",
        pszNow);
    ChoiceRow("Graphics API", szApiHelp, &S.lGraphicsApi, GRAPHICS_API_COUNT, s_apszGraphicsApis);
#endif
    int32 lRate = 0;
    for (uint32 i = 0; i != SDL_arraysize(s_FrameRates); i++) {
        if (s_FrameRates[i] == S.lFrameRate ||
            (S.lFrameRate != FRAME_RATE_DISPLAY && s_FrameRates[i] != FRAME_RATE_DISPLAY && s_FrameRates[i] < S.lFrameRate))
            lRate = static_cast<int32>(i);
    }
    if (ChoiceRow("Frame rate limit", "The most frames a second the game draws. Match Display runs at your monitor's refresh rate.", &lRate,
            SDL_arraysize(s_FrameRates), s_apszFrameRates))
        S.lFrameRate = s_FrameRates[lRate];
    if (!DISPLAY_FULLSCREEN_ONLY || s_Launcher.bCanDisableVSync)
        ToggleRow("Vertical sync",
            "Wait for the display's refresh: no tearing, and at your display's rate each refresh shows one new frame. Off can "
            "drop or repeat frames now and then.",
            &S.bVSync);
    DrawUiScaleRow();
    IntRow("Brightness", "Adjust overall image brightness. The tick marks the default.", &S.lBrightness, BRIGHTNESS_MIN,
        BRIGHTNESS_MAX, 5, "%d%%", 0, BRIGHTNESS_DEFAULT);
    ChoiceRow("Launcher theme", "The launcher's colours. Automatic follows your system's light or dark mode.", &S.lLauncherTheme,
        LAUNCHER_THEME_COUNT, s_apszLauncherThemes);
    if (s_Page.bPageActive && s_Input.bReset)
        ResetDisplay();
    DrawOtherModSettings("display", 0, 0);
}

// The texture cache (texturecachesdl.cpp): whether this device needs it, and
// the folder's size, measured again every few seconds.
static void DrawTextureCacheRows()
{
    SSettingsSDL &S = Settings();
    SDL_GPUDevice *pDevice = s_Launcher.pDevice;
    const char *pszHelp =
        "Convert each level's textures once, in the background the first time you play it, for graphics chips that cannot read "
        "the PC version's own (most phones). Afterwards they load without decoding and take a quarter of the memory. About 80 MB "
        "of storage a level.";
    if (pDevice && TextureCodecSupported(pDevice, TEXTURE_CODEC_BC1))
        pszHelp =
            "Compress the detailed textures of custom levels once, the first time you load the level. Afterwards it loads faster. "
            "At most 350 MB of storage a level. This graphics chip reads the PC version's textures as they are.";
    else if (pDevice && !TextureCodecSupported(pDevice, TEXTURE_CODEC_ASTC_4X4))
        pszHelp = "Not available here: this graphics chip reads neither the PC version's textures nor the converted ones.";
    ToggleRow("Texture cache", pszHelp, &S.bTextureCache);
    static uint64 s_lSize;
    static uint64 s_lMeasured;
    const uint64 lNow = SDL_GetTicks();
    if (!s_lMeasured || lNow - s_lMeasured > 3000) {
        s_lSize = TextureCacheSize();
        s_lMeasured = lNow;
    }
    char szValue[32];
    SDL_snprintf(szValue, sizeof(szValue), "CLEAR (%.0f MB)", static_cast<double>(s_lSize) / (1024.0 * 1024.0));
    if (ActionRow("Clear texture cache", "Delete the converted textures. Each level converts again the next time it is played.",
            szValue, s_lSize != 0)) {
        TextureCacheClear();
        s_lMeasured = 0;
    }
}

static void DrawGraphicsTab()
{
    SSettingsSDL &S = Settings();
    IntRow("Field of view", "Horizontal field of view in degrees for gameplay cameras. Cutscenes and scopes keep theirs.",
        &S.lFieldOfView, FIELD_OF_VIEW_MIN, FIELD_OF_VIEW_MAX, 1, "%d\xC2\xB0", 0, FIELD_OF_VIEW_DEFAULT);
    if (IntRow("Draw distance", "Scenery, character detail, fog and grass reach further, within the rooms the mission already shows.",
            &S.lDrawDistance, 1, DRAW_DISTANCE_MAX, 1, "%dX", 0, 1))
        S.lCharacterDetail = SDL_clamp(S.lDrawDistance, 1, static_cast<int>(CHARACTER_DETAIL_MAX));
#if defined(SDL_PLATFORM_EMSCRIPTEN)
    int32 aa = S.lAntiAliasing >= ANTI_ALIASING_MSAA_2 ? ANTI_ALIASING_OFF : S.lAntiAliasing;
    if (ChoiceRow("Anti-aliasing", RestartHelp("FXAA smooths the final image. 4x SSAA renders at 200% and downsamples."),
            &aa, ANTI_ALIASING_MSAA_2, s_apszAntiAliasing))
        S.lAntiAliasing = aa;
#else
    ChoiceRow("Anti-aliasing", RestartHelp("FXAA smooths the final image. 4x SSAA renders at 200% and downsamples. "
                                           "2x, 4x and 8x MSAA smooth geometry edges at the selected resolution on supported GPUs."),
        &S.lAntiAliasing, ANTI_ALIASING_COUNT, s_apszAntiAliasing);
#endif
    ToggleRow("Hide cutscene bars", "Show the full camera view in real-time cutscenes.", &S.bHideCutsceneBars);
    ToggleRow("Fill screen in movies", "Zoom pre-rendered movies to fill the screen. The sides or top and bottom may be cropped.", &S.bFillMovies);
    // On is one strength (the config file takes 0 to AMBIENT_OCCLUSION_MAX).
    bool bAmbientOcclusion = S.lAmbientOcclusion > 0;
    if (ToggleRow("Ambient occlusion", "Softly darken corners and the places where things meet. Characters keep their own shading.",
            &bAmbientOcclusion))
        S.lAmbientOcclusion = bAmbientOcclusion ? AMBIENT_OCCLUSION_ON : 0;
    int32 lAnisotropy = 0;
    for (uint32 i = 0; i != SDL_arraysize(s_Anisotropies); i++) {
        if (s_Anisotropies[i] == S.lAnisotropy)
            lAnisotropy = static_cast<int32>(i);
    }
    if (ChoiceRow("Texture filtering", RestartHelp("Anisotropic filtering keeps floors and walls sharp at an angle."), &lAnisotropy,
            SDL_arraysize(s_Anisotropies), s_apszAnisotropy))
        S.lAnisotropy = s_Anisotropies[lAnisotropy];
    ToggleRow("Mipmaps", RestartHelp("Blend smoothly between a texture's sizes in the distance, as the PC version does."), &S.bMipmaps);
    ToggleRow("Texture streaming",
        "Prepare textures seen for the first time in the background, showing a blurry version for a frame or two, instead of "
        "pausing the game. Off avoids the blur but can stutter on a slow phone or PC.",
        &S.bTextureStreaming);
    ToggleRow("High-precision bloom", "Remove the banding in bright halos and blurs.", &S.bHdrBloom);
    ToggleRow("Per-pixel lighting", "Light non-bump-mapped characters per pixel instead of per vertex.", &S.bPixelLighting);
    DrawModSettings("graphics", "CHARACTERS");
    static const char *const s_apszDrawn[] = { "CHARACTERS" };
    DrawOtherModSettings("graphics", s_apszDrawn, 1);
    DrawTextureCacheRows();
}

static void DrawAutoLoadProfileRow(bool bRefresh)
{
    // A profile may contain several large saves. Read the headers once per tab visit.
    static SObmProfileSummary s_aProfiles[OBM_MAX_PROFILES];
    static int32 s_lCount;
    if (bRefresh) {
        // List Play's saves even after returning from a mode with its own folder.
        char szMode[MOD_ID_MAX_LENGTH + 1];
        SDL_strlcpy(szMode, ModManagerLaunchGamemode(), sizeof(szMode));
        ModManagerSetLaunchGamemode("");
        s_lCount = SaveProfileList(s_aProfiles, OBM_MAX_PROFILES);
        ModManagerSetLaunchGamemode(szMode);
    }
    SSettingsSDL &S = Settings();
    const char *apszNames[OBM_MAX_PROFILES + 1] = { "OFF" };
    const char *apszFiles[OBM_MAX_PROFILES + 1] = { "" };
    int32 lCount = 1;
    int32 lCurrent = S.szAutoLoadProfile[0] ? -1 : 0;
    for (int32 i = 0; i < s_lCount; i++) {
        const SObmProfileSummary &Profile = s_aProfiles[i];
        if (Profile.bCorrupt || Profile.bQuickSaveOnly)
            continue;
        apszNames[lCount] = Profile.szName;
        apszFiles[lCount] = PortHostBaseName(Profile.szFilePath);
        if (SDL_strcmp(S.szAutoLoadProfile, apszFiles[lCount]) == 0)
            lCurrent = lCount;
        lCount++;
    }
    const bool bMissing = lCurrent < 0;
    const bool bEnabled = bMissing || lCount > 1;
    static char szHelp[SETTINGS_PATH_MAX + 128];
    if (bMissing)
        SDL_snprintf(szHelp, sizeof(szHelp), "Play will ask you to choose a profile. Could not load %s.", S.szAutoLoadProfile);
    else if (lCurrent)
        SDL_snprintf(szHelp, sizeof(szHelp), "Play loads %s and opens the main menu. Quick Play is unchanged.", S.szAutoLoadProfile);
    else
        SDL_strlcpy(szHelp, "Choose an existing profile to load when you select Play. Off keeps the profile menu.", sizeof(szHelp));
    SRow Row = BeginRow("Auto-load profile", szHelp, SettingRowHeight(), SettingFontSize(), bEnabled);
    const char *pszValue = bMissing ? "UNAVAILABLE" : apszNames[lCurrent];
    if (!bEnabled)
        pszValue = "NO PROFILES";
    const int32 lDelta = RowValue(Row, pszValue, -1.0f, bEnabled);
    if (lDelta) {
        const int32 lNext = bMissing ? 0 : (lCurrent + lDelta + lCount) % lCount;
        SDL_strlcpy(S.szAutoLoadProfile, apszFiles[lNext], sizeof(S.szAutoLoadProfile));
    }
}

// Photo mode, Instinct, HUD style and slow aim are built-in mods
// (port/builtin_mods); their settings come with them.
static void DrawGameplayTab(bool bEntering)
{
    SSettingsSDL &S = Settings();
    if (ActionRow("Choose default settings", "Set the HUD, controls, Instinct and weapon handling as the PC version or Reprisal has them.", 0))
        OpenDefaultsChoice(true);
    if (!s_Overlay.bOpen)
        DrawAutoLoadProfileRow(bEntering);
    ToggleRow("Fast loads", "Skip the loading animation once the mission is ready.", &S.bFastLoads);
    ToggleRow("Skip game intro movies", "Skip the logos and trailer at startup.", &S.bSkipIntros);
    ToggleRow("Skip level intros", "Skip the cutscene that opens each mission.", &S.bSkipLevelIntros);
    IntRow("Ragdoll limit",
        "How many bodies fall as ragdolls at once. The original game's 4, marked by the tick, runs out in a big shootout, and "
        "the rest fall in a canned death pose.",
        &S.lRagdollLimit, RAGDOLL_LIMIT_ORIGINAL, RAGDOLL_LIMIT_MAX, 4, "%d", 0, RAGDOLL_LIMIT_ORIGINAL);
    DrawModSettings("gameplay", "");
    static const char *const s_apszDrawn[] = { "" };
    DrawOtherModSettings("gameplay", s_apszDrawn, 1);
}

// The game's Sound menu, the same settings (audio.*): its five volumes in its
// order and steps, then its EAX toggle.
static void DrawAudioTab()
{
    SSettingsSDL &S = Settings();
    static const char *const s_apszLabels[AUDIO_VOLUME_COUNT] = { "Effects volume", "Speech volume", "Music volume",
        "Ambience volume", "Movie volume" };
    static const char *const s_apszHelp[AUDIO_VOLUME_COUNT] = { "Sound effects: gunshots, footsteps, doors.",
        "Dialogue and what people say.", "The music.", "The background sound of each place.", "Sound in the movies." };
    for (int32 i = 0; i != AUDIO_VOLUME_COUNT; i++) {
        char szHelp[160];
        SDL_snprintf(szHelp, sizeof(szHelp), "%s Also in the game's Sound menu.", s_apszHelp[i]);
        IntRow(s_apszLabels[i], szHelp, SettingsVolume(&S, i), 0, AUDIO_VOLUME_MAX, AUDIO_VOLUME_STEP, "%d%%", "OFF");
    }
    // audio.reverb, the Sound menu's EAX toggle.
    bool bReverb = S.lReverb == REVERB_ROOM;
    if (ToggleRow("EAX room reverb",
            "Give each room the echo the PC version's EAX sound gave it, and muffle sounds behind closed doors as it did. Also in the game's Sound menu.",
            &bReverb))
        S.lReverb = bReverb ? REVERB_ROOM : REVERB_OFF;
    ToggleRow("Subtitles", "Show what people say, in play and in the movies. Also in the game's Graphic menu.", &S.bSubtitles);
    DrawModSettings("audio", "");
    static const char *const s_apszDrawn[] = { "" };
    DrawOtherModSettings("audio", s_apszDrawn, 1);
}

static void FileRow(const char *pszLabel, const char *pszHelp, char *pszPath, int32 lTarget)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), true);
    const char *pszValue = pszPath[0] ? Upper(PortHostBaseName(pszPath)) : "NONE";
    char szValue[128];
    if (lTarget == DIALOG_PC_DATA && pszPath[0]) {
        // Which kind of source it is, before its name.
        SDL_PathInfo Info;
        const bool bFolder = SDL_GetPathInfo(pszPath, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY;
        const bool bIso = PcGameAvailable() ? Xbox360Source(pszPath) : PortEndsWithNoCase(pszPath, ".iso");
        const char *kind = bFolder ? "FOLDER" : (bIso ? "ISO" : "ZIP");
        SDL_snprintf(szValue, sizeof(szValue), "%s: %s", kind, pszValue);
        pszValue = szValue;
    }
    RowValue(Row, pszValue, -1.0f, false);
    ChevronRight(ImGui::GetWindowDrawList(), ValueRight(Row) - Scaled(4.0f), (Row.Min.y + Row.Max.y) * 0.5f, Scaled(6.5f),
        Row.bFocused ? COLOR_ON_RED : COLOR_MUTED, 1.7f);
    if (Row.bClicked || (Row.bFocused && s_Input.bAccept)) {
        if (lTarget == DIALOG_PC_DATA || lTarget == DIALOG_HD_FONTS)
            SelectGameFile(static_cast<EDialogTarget>(lTarget));
        else
            SelectFolder(lTarget, pszPath);
    }
    if (Row.bFocused)
        s_Page.bFocusClears = true;
    if (Row.bFocused && s_Input.bClear)
        pszPath[0] = 0;
}

#if !defined(SDL_PLATFORM_EMSCRIPTEN)
// A directory chosen with the system's folder picker: the folder's name, or
// DEFAULT. Enter or a click opens the picker; Delete or Triangle / Y goes
// back to the default. Returns true when it was cleared.
static bool FolderRow(const char *pszLabel, const char *pszHelp, const char *pszPath, int32 lTarget, bool bEnabled = true)
{
    SRow Row = BeginRow(pszLabel, pszHelp, SettingRowHeight(), SettingFontSize(), bEnabled);
    RowValue(Row, pszPath[0] ? Upper(PortHostBaseName(pszPath)) : "DEFAULT", -1.0f, false);
    if (!Row.bEnabled)
        return false;
    ChevronRight(ImGui::GetWindowDrawList(), ValueRight(Row) - Scaled(4.0f), (Row.Min.y + Row.Max.y) * 0.5f, Scaled(6.5f),
        Row.bFocused ? COLOR_ON_RED : COLOR_MUTED, 1.7f);
    if (Row.bClicked || (Row.bFocused && s_Input.bAccept))
        SelectFolder(lTarget, pszPath);
    if (Row.bFocused)
        s_Page.bFocusClears = true;
    return Row.bFocused && s_Input.bClear;
}
#endif

static void DrawFilesTab()
{
    SSettingsSDL &S = Settings();
#if !defined(SDL_PLATFORM_IOS) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_EMSCRIPTEN)
    const char *pszPcHelp = "Choose a PC ZIP, HitmanBloodMoney.exe or an Xbox 360 retail ISO. "
                            "Delete or Triangle / Y clears it.";
#elif defined(SDL_PLATFORM_IOS)
    const char *pszPcHelp = "Choose a PC installation ZIP or an English Xbox 360 retail ISO. The app copies it into Documents.";
#else
    const char *pszPcHelp = "Choose a PC installation ZIP or an English Xbox 360 retail ISO from local storage.";
#endif
    FileRow("Game data location", pszPcHelp, S.szPcInstallPath, DIALOG_PC_DATA);
    const char *pszPcState = 0;
#if defined(SDL_PLATFORM_EMSCRIPTEN)
    // The browser could not reopen the file from an earlier visit.
    if (S.szPcInstallPath[0] && !WebFileKnown(S.szPcInstallPath))
        pszPcState = "CHOOSE THE FILE AGAIN";
#endif
    if (!pszPcState && !PcGameAvailable()) {
        if (PortEndsWithNoCase(S.szPcInstallPath, ".iso"))
            pszPcState = "CHECK ENGLISH RETAIL ISO";
        else
            pszPcState = S.szPcInstallPath[0] ? "NOT A BLOOD MONEY INSTALLATION" : "NO INSTALLATION CHOSEN";
    }
    if (pszPcState)
        InfoRow("", pszPcState);
    // A browser has no folders to choose: the texture pack, save and settings
    // folders are the desktop's.
#if !defined(SDL_PLATFORM_IOS) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_EMSCRIPTEN)
    if (Xbox360Source(S.szPcInstallPath))
        InfoRow("HD fonts", "FROM DISC");
    else
        FileRow("HD fonts", "Choose the Xbox 360 demo package for sharper text at any aspect ratio. Delete or Triangle / Y restores the PC fonts.",
            S.szHdFontsPath, DIALOG_HD_FONTS);
    FileRow("Texture pack", "A folder of replacement textures by scene and texture ID. Enter to choose, Delete or Triangle / Y to clear.",
        S.szTexturePackPath, DIALOG_TEXTURE_PACK);
#endif
#if !defined(SDL_PLATFORM_EMSCRIPTEN)
    const bool bConfigOverride = UserConfigPathOverridden();
    const char *pszConfigHelp = bConfigOverride ? "The settings file is selected by a startup override."
                                                : "Moves the settings to the folder chosen. Delete or Triangle / Y returns to the default user directory.";
#endif
#if !defined(SDL_PLATFORM_IOS) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_EMSCRIPTEN)
    if (FolderRow("Save directory", "Profiles and saved games use this folder. Delete or Triangle / Y returns to the default.",
            S.szSaveDirectory, DIALOG_SAVE_FOLDER) &&
        S.szSaveDirectory[0]) {
        S.szSaveDirectory[0] = 0;
        s_pszPathError = SettingsSave() ? 0 : "Unable to save the new directory.";
    }
    if (FolderRow("Settings directory", pszConfigHelp, UserConfigDirectory(), DIALOG_SETTINGS_FOLDER, !bConfigOverride) &&
        UserConfigDirectory()[0])
        s_pszPathError = SettingsMoveConfig("") ? 0 : "Unable to change the settings directory.";
#elif defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
    // Android has no folder picker: the paths are typed. iOS chooses a shared
    // save folder in iCloud Drive.
    char szEdited[SETTINGS_PATH_MAX];
#endif
#if defined(SDL_PLATFORM_IOS)
    char folderLabel[SETTINGS_PATH_MAX];
    IosSaveFolderLabel(S.szSaveDirectory, folderLabel, sizeof(folderLabel));
    if (ActionRow("Shared save folder", "Choose the same folder in iCloud Drive on each device. Existing local profiles stay in place.",
            folderLabel))
        SelectSharedSaveFolder();
    if (IosSharedPath(S.szSaveDirectory)) {
        if (ActionRow("Use local saves", "Return to this device's default save directory.", 0)) {
            S.szSaveDirectory[0] = 0;
            SettingsSave();
        }
    } else
#endif
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
        if (TextRow("Save directory", "Profiles and saved games use this directory. Paths can be absolute or relative to the default user directory. Leave blank for the default.",
                S.szSaveDirectory, SETTINGS_PATH_MAX - 1, szEdited, sizeof(szEdited))) {
        char szDirectory[USER_FILE_MAX_PATH];
        if (UserResolveDirectory(szEdited, szDirectory) && SDL_CreateDirectory(szDirectory)) {
            char szPrevious[SETTINGS_PATH_MAX];
            SDL_strlcpy(szPrevious, S.szSaveDirectory, sizeof(szPrevious));
            SDL_strlcpy(S.szSaveDirectory, szEdited, sizeof(S.szSaveDirectory));
            if (SettingsSave()) {
                s_pszPathError = 0;
            } else {
                SDL_strlcpy(S.szSaveDirectory, szPrevious, sizeof(S.szSaveDirectory));
                s_pszPathError = "Unable to save the new directory.";
            }
        } else {
            s_pszPathError = "Unable to open the save directory.";
        }
    }
    if (TextRow("Settings directory", bConfigOverride ? pszConfigHelp : "Copy the current settings to this directory. Leave blank for the default user directory.",
            UserConfigDirectory(), SETTINGS_PATH_MAX - 1, szEdited, sizeof(szEdited), !bConfigOverride))
        s_pszPathError = SettingsMoveConfig(szEdited) ? 0 : "Unable to change the settings directory.";
#endif
    if (s_pszPathError)
        InfoRow("", s_pszPathError);
#if !defined(SDL_PLATFORM_IOS)
    if (ActionRow("Import save",
            "Adds the campaign of an original PS2 or PC save as a new profile: a PCSX2 memory card (.ps2), a .psu, "
            "a PS2 save's profile file (or any file in its folder) or the PC version's Profile.pro. Missions in progress are not carried over.",
            0))
        SelectImportSave();
    if (s_szImportMessage[0])
        InfoRow("", s_szImportMessage);
#endif
    DrawOtherModSettings("files", 0, 0);
}

// Handles keyboard & controller navigation on the Settings category sidebar
// before the right-hand options table is drawn so transitions happen on the
// same frame with zero color desync.
// Over the game the Files tab is left out: its folders and game files are
// taken at startup (LauncherSettingsOpen).
int32 SettingsTabCount()
{
    return s_Overlay.bOpen ? static_cast<int32>(TAB_FILES) : static_cast<int32>(TAB_COUNT);
}

void UpdateSettingsSidebarInput()
{
    const int32 lTabs = SettingsTabCount();
    if (s_Input.bTabPrev) {
        nav.lTab = (nav.lTab + lTabs - 1) % lTabs;
        s_Page.bScrollToFocus = true;
    }
    if (s_Input.bTabNext) {
        nav.lTab = (nav.lTab + 1) % lTabs;
        s_Page.bScrollToFocus = true;
    }
    if (nav.bSettingsInOptions)
        return;
    const int32 lStep = s_Input.bDown ? 1 : (s_Input.bUp ? -1 : 0);
    if (lStep < 0 && nav.lTab == 0) {
        nav.bBackFocused = true;
    } else if (lStep) {
        nav.lTab = (nav.lTab + lStep + lTabs) % lTabs;
        s_Page.bScrollToFocus = true;
    }
    if (s_Input.bAccept || s_Input.bRight) {
        nav.bSettingsInOptions = true;
        s_Page.bScrollToFocus = true;
        s_Input.bAccept = false;
        s_Input.bRight = false;
    }
}

// Vertical left category sidebar on Settings: holds the persistent crimson
// highlight block when navigating tabs, and switches to heavy black when focus
// moves into the right-hand options.
void DrawSettingsSidebar(const ImVec2 &Origin, float fWidth)
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fSize = Scaled(34.0f);
    const float fStride = Scaled(44.0f);
    const float fPadX = Scaled(14.0f);
    const float fPadY = Scaled(3.0f);
    ImVec2 aSizes[TAB_COUNT];
    bool abHovered[TAB_COUNT];
    const bool bWasInOptions = nav.bSettingsInOptions;
    for (int32 i = 0; i != SettingsTabCount(); i++) {
        aSizes[i] = TextSize(HeavyFont(), fSize, s_apszTabs[i]);
        const ImVec2 Pos(Origin.x - fPadX, Origin.y + static_cast<float>(i) * fStride);
        ImGui::SetCursorScreenPos(Pos);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##tab", ImVec2(fWidth + fPadX, fStride));
        abHovered[i] = ImGui::IsItemHovered();
        const bool bClicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::PopID();
        if (!nav.bSettingsInOptions && abHovered[i] && s_Input.bMouseMoved) {
            nav.lTab = i;
            nav.bBackFocused = false;
            s_Page.bScrollToFocus = true;
        }
        if (bClicked) {
            nav.lTab = i;
            nav.bBackFocused = false;
            nav.bSettingsInOptions = true;
            s_Page.bScrollToFocus = true;
        }
    }
    if (!nav.bSettingsInOptions && !nav.bBackFocused) {
        const float fRowY = Origin.y + static_cast<float>(nav.lTab) * fStride;
        const float fBoxH = SDL_min(aSizes[nav.lTab].y + fPadY * 2.0f, fStride - Scaled(4.0f));
        const float fBoxY = fRowY + (fStride - fBoxH) * 0.5f;
        SetFocusTarget(ImVec2(Origin.x - fPadX, fBoxY), ImVec2(Origin.x + aSizes[nav.lTab].x + fPadX, fBoxY + fBoxH));
        s_Page.pszHelp = s_apszTabHelp[nav.lTab];
    } else if (!bWasInOptions && s_FocusAnim.bInit) {
        // Keep the highlight visible for this frame while transitioning into the clicked tab's options.
        s_FocusAnim.bHasTarget = true;
    }
    for (int32 i = 0; i != SettingsTabCount(); i++) {
        const float fRowY = Origin.y + static_cast<float>(i) * fStride;
        const ImVec2 TextPos(Origin.x, fRowY + (fStride - aSizes[i].y) * 0.5f);
        const bool bSelected = i == nav.lTab;
        const ImU32 lBase = bSelected ? COLOR_TEXT : (abHovered[i] ? s_pPalette->lTabHover : COLOR_MUTED);
        const float fCover = FocusItemCoverage(TextPos, ImVec2(TextPos.x + aSizes[i].x, TextPos.y + aSizes[i].y),
            !nav.bSettingsInOptions && !nav.bBackFocused && bSelected);
        StyledTextAt(pDraw, fSize, TextPos, LerpColor(lBase, COLOR_ON_RED, fCover), s_apszTabs[i], WEIGHT_HEAVY);
    }
}

void DrawSettingsTab(float fListBottom)
{
    static int32 s_lLastTab = -1;
    const bool bEntering = s_Launcher.entering || s_lLastTab != nav.lTab;
    s_lLastTab = nav.lTab;
    BeginPage(-1);
    if (nav.lTab == TAB_BUTTONS)
        BindingHeader();
    BeginScrollList("Settings", SDL_max(fListBottom - ImGui::GetCursorScreenPos().y, Scaled(120.0f)));
    switch (nav.lTab) {
    case TAB_DISPLAY:
        DrawDisplayTab();
        break;
    case TAB_GRAPHICS:
        DrawGraphicsTab();
        break;
    case TAB_AUDIO:
        DrawAudioTab();
        break;
    case TAB_GAMEPLAY:
        DrawGameplayTab(bEntering);
        break;
    case TAB_CONTROLS:
        DrawControlsTab();
        break;
    case TAB_BUTTONS:
        DrawButtonsTab();
        break;
    case TAB_FILES:
        DrawFilesTab();
        break;
    }
    ImGui::Dummy(ImVec2(0.0f, Scaled(16.0f)));
    EndScrollList();
    EndPage(-1);
}

} // namespace LauncherUI
