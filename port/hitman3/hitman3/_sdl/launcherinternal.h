#pragma once

// Private interface shared by the launcher's screens and game overlay.
#include "hitman3/hitman3/_sdl/launchersdl.h"
#include "hitman3/hitman3/_sdl/launchertouch.h"
#include "hitman3/hitman3/_sdl/launcherartsdl.h"
#include "engine/mods/_sdl/modmanager.h"
#include "engine/mods/_sdl/modjson.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/inputportsdl.h"
#include "imgui.h"
#include <SDL3/SDL.h>

namespace LauncherUI {

enum ELauncherScreen {
    LAUNCHER_SCREEN_MAIN,
    LAUNCHER_SCREEN_QUICK_START,
    LAUNCHER_SCREEN_CONTRACTS,
    LAUNCHER_SCREEN_MODS,
    LAUNCHER_SCREEN_SETTINGS,
    // A main-menu gamemode's page (ModManagerMenuGamemode): the Randomiser.
    LAUNCHER_SCREEN_RANDOMISER,
    LAUNCHER_SCREEN_LUA,
    LAUNCHER_SCREEN_COUNT
};

// What a click on a binding waits for: a key for one of the two keyboard
// slots, or a gamepad button or trigger.
enum ECaptureSlot {
    CAPTURE_NONE = -1,
    CAPTURE_KEY_PRIMARY = 0,
    CAPTURE_KEY_ALTERNATE = 1,
    CAPTURE_GAMEPAD = 2
};

enum {
    LAUNCHER_MAX_MODES = 64,
    LAUNCHER_MODE_NAME = 48
};

// What the open dialog is choosing; its answer goes to that setting.
enum EDialogTarget {
    // Game data from a PC ZIP, installation folder or Xbox 360 ISO.
    DIALOG_PC_DATA = 1,
    DIALOG_HD_FONTS,
    DIALOG_TEXTURE_PACK,
    DIALOG_SAVE_FOLDER,
    DIALOG_SETTINGS_FOLDER,
    // A save of the original game to import (SaveImportVanilla).
    DIALOG_IMPORT_SAVE
};

struct SLauncher {
    SDL_GPUDevice *pDevice;
    SDL_Window *pWindow;
    bool bCanDisableVSync;
    // Inter Bold (labels, values, keycaps) and Inter Display Black (display headings & tabs).
    ImFont *pBoldFont;
    ImFont *pHeavyFont;
    bool bRunning;
    bool bPlay;
    ELauncherScreen eScreen;
    bool bPcGame;
    char szCheckedPcPath[SETTINGS_PATH_MAX];
    int32 lCaptureAction;
    int32 lCaptureSlot;
    SDL_JoystickID activePad;
    Uint64 captureDeadline;
    bool blockBack;
    bool entering;
    ELauncherScreen lastDrawn;
    SDL_DisplayMode aModes[LAUNCHER_MAX_MODES];
    int32 lNrModes;
    // The file dialog answers on its own thread: the path is written first,
    // then the flag, which the main loop reads.
    SDL_AtomicInt lDialogDone;
    char szDialogPath[SETTINGS_PATH_MAX];
    int32 lDialogTarget;
    bool dialogOpen;
    // OPENBLOOD_LAUNCHER_CAPTURE: draw a few frames into a texture, save the
    // last one as a PNG and quit. OPENBLOOD_LAUNCHER_SCREEN=settings (with
    // OPENBLOOD_LAUNCHER_TAB=display|graphics|audio|gameplay|controls|buttons|files
    // and OPENBLOOD_LAUNCHER_ROW, a row or "back"), quick_start, setup, contracts, mods, bindings,
    // buttons_defaults (the Buttons tab's reset) or touch_layout (with touch controls supported) choose what it shows; OPENBLOOD_LAUNCHER_PLAY=1 presses Play and =quick
    // starts OPENBLOOD_LAUNCHER_MISSION when the chosen version can be played.
    const char *pszCapturePath;
    bool bCaptureModel;
    // Benchmarks: OPENBLOOD_LAUNCHER_FRAMES=N closes the launcher after N frames
    // (without playing or saving the settings), OPENBLOOD_PERF_LOG=N logs every N
    // frames' time, the part spent waiting for the swapchain and the rest (the
    // CPU's), and OPENBLOOD_LAUNCHER_UNCAPPED presents without vsync, so the
    // wait is the GPU's.
    int64 lFramesLeft;
    uint32 lPerfEvery;
    uint32 lPerfFrames;
    Uint64 lPerfStartNs;
    Uint64 lPerfWaitNs;
    Uint64 lPerfWorstNs;
    int32 lCaptureFrames;
};

// The settings screen over the game (LauncherSettingsOpen): its own ImGui
// context on the game's device and window, made the first time it opens.
struct SLauncherOverlay {
    SDL_GPUDevice *pDevice;
    SDL_Window *pWindow;
    SDL_GPUTextureFormat Format;
    ImGuiContext *pContext;
    ImFont *pBoldFont;
    ImFont *pHeavyFont;
    bool bOpen;
    bool bFrameReady;
    // After it closes, until the keys and buttons are let go, so the one that
    // closed it does not reach the game's menu.
    bool bWaitRelease;
    bool bVSyncAtOpen;
};

// What a binding row binds: one of the game's actions (EInputActionSDL), from
// BINDING_MOD_FIRST on a mod's binding, MOD_MAX_BINDINGS to a mod in the
// ModManager's order, or from BINDING_KBM_FIRST one of the modern keyboard and
// mouse layout's actions (EModernKbmAction).
enum {
    BINDING_MOD_FIRST = INPUT_ACTION_COUNT,
    BINDING_KBM_FIRST = BINDING_MOD_FIRST + MOD_MAX_COUNT * MOD_MAX_BINDINGS,
    BINDING_ROW_COUNT = BINDING_KBM_FIRST + KBM_ACTION_COUNT
};

// White Room aesthetic: warm alabaster canvas (#F3F2EE), crisp deep black ink
// (#0B0B0C), solid flat Hitman crimson selection bars (#CE0C24) with white
// type, neutral gray inactive navigation, and hairline row dividers. The dark
// theme (launcher.theme) keeps the layout and the crimson on warm charcoal
// (#151517) with off-white ink. UpdateTheme picks one each frame.
struct SLauncherPaletteSDL {
    ImU32 lBg;
    ImU32 lText;
    ImU32 lBody;
    ImU32 lMuted;
    ImU32 lDisabled;
    ImU32 lRule;
    ImU32 lTrack;
    // A value that is off, a hovered tab, a picture's ground before it is
    // drawn, and an enabled mod.
    ImU32 lOff;
    ImU32 lTabHover;
    ImU32 lPictureGround;
    ImU32 lModActive;
    // Type on a control filled with the ink colour.
    ImU32 lOnInk;
    // ImGui's own widgets (SetStyleColors).
    ImVec4 Surface;
    ImVec4 Field;
    ImVec4 FieldHover;
    ImVec4 Border;
};

#define COLOR_BG (s_pPalette->lBg)
#define COLOR_TEXT (s_pPalette->lText)
#define COLOR_LABEL (s_pPalette->lText)
#define COLOR_BODY (s_pPalette->lBody)
#define COLOR_VALUE_IDLE (s_pPalette->lText)
#define COLOR_MUTED (s_pPalette->lMuted)
#define COLOR_DISABLED (s_pPalette->lDisabled)
#define COLOR_RULE (s_pPalette->lRule)
#define COLOR_HOVER (WithAlpha(COLOR_TEXT, 14))
#define COLOR_TRACK (s_pPalette->lTrack)
#define COLOR_ON_INK (s_pPalette->lOnInk)
static const ImU32 COLOR_RED = IM_COL32(206, 12, 36, 255);
static const ImU32 COLOR_ON_RED = IM_COL32(255, 255, 255, 255);
enum ESettingsTab {
    TAB_DISPLAY = 0,
    TAB_GRAPHICS,
    TAB_AUDIO,
    TAB_GAMEPLAY,
    TAB_CONTROLS,
    TAB_BUTTONS,
    TAB_FILES,
    TAB_COUNT
};

enum {
    PAGE_MAX_ROWS = 64,
    // Rows kept in view past the focused one as up and down move through a list.
    PAGE_SCROLL_AHEAD_ROWS = 3
};

// One frame's menu input, from the keyboard, the pad (fed to ImGui as keys by
// UpdateMenuGamepad) and the mouse.
struct SMenuInput {
    bool bUp;
    bool bDown;
    bool bLeft;
    bool bRight;
    bool bAccept;
    bool bBack;
    bool bClear;
    bool bReset;
    bool bTabPrev;
    bool bTabNext;
    // Start the mission from anywhere on the quick start page.
    bool bStart;
    bool bMouseMoved;
};

// The rows of the page being drawn: which one has focus, which can take it,
// and the width rows are drawn at.
struct SPage {
    int32 lFocus;
    int32 lCount;
    bool abEnabled[PAGE_MAX_ROWS];
    bool bScrollToFocus;
    // What the focused row takes, for the footer's prompts.
    bool bFocusChanges;
    bool bFocusClears;
    const char *pszHelp;
    // The chosen row's name, for the settings help card.
    char szFocusLabel[96];
    float fScale;
    bool bPhoneMenu;
    float fRowWidth;
    float fTableLeft;
    bool bPageActive;
    bool bInScroll;
    ImVec2 ScrollMin;
    ImVec2 ScrollMax;
    SListTouch touch;
};

// Persistent animated crimson highlight block shared across the main menu,
// settings sidebar tabs, and right-column rows.
struct SFocusHighlightAnim {
    bool bInit;
    bool bHasTarget;
    bool bSteppedThisFrame;
    bool bHasClip;
    float fX;
    float fY;
    float fW;
    float fH;
    float fTargetX;
    float fTargetY;
    float fTargetW;
    float fTargetH;
    ImVec2 ClipMin;
    ImVec2 ClipMax;
};

enum EFontWeight {
    WEIGHT_REGULAR = 0,
    WEIGHT_BOLD = 1,
    WEIGHT_HEAVY = 2
};

// A row the width of the table. Focused rows take a solid flat crimson bar
// (#CE0C24) with white type; unfocused rows sit cleanly over 1px hairlines.
struct SRow {
    ImVec2 Min;
    ImVec2 Max;
    int32 lIndex;
    bool bFocused;
    bool bHovered;
    bool bClicked;
    bool bEnabled;
};

enum EQuickItem {
    QUICK_MISSION = 0,
    QUICK_DIFFICULTY,
    QUICK_GAMEMODE,
    QUICK_SLOT,
    // The gun slots in ELoadoutGunSlot order, then the equipment.
    QUICK_PISTOL,
    QUICK_SMG,
    QUICK_LARGE,
    QUICK_EQUIPMENT,
    QUICK_MODE,
    QUICK_START,
    QUICK_BACK,
    QUICK_NOTORIETY,
    QUICK_ITEM_COUNT
};

enum {
    QUICK_MAX_NAV = 64,
    QUICK_MAX_MISSIONS = 48
};

enum EPromptCap {
    PROMPT_TEXT = 0,
    PROMPT_UP_DOWN,
    PROMPT_LEFT_RIGHT
};

struct SPrompt {
    int32 lCap;
    const char *pszKey;
    const char *pszAction;
};

enum {
    DEFAULTS_PC = 0,
    DEFAULTS_REPRISAL = 1,
    DEFAULTS_COUNT = 2,
    DEFAULTS_POINTS = 4
};

// Navigation persists between frames, including the focus restored by Back.
struct Navigation {
    int32 lSelectedMod = -1;
    // The installed mod whose own page (its on/off switch and its settings) the
    // MODS screen shows, by id, or "" for the list; the list's focus to go back
    // to; the page's title; and a mod the list's focus should follow after Q/E
    // moved it.
    char szModPageId[64];
    int32 lModsListFocus;
    // The Randomiser's Customise page, opened from its main page, and the main
    // page's focus to go back to.
    bool bRandomiserCustomise;
    int32 lRandomiserMainFocus;
    char szModPageTitle[160];
    char szFocusModId[64];
    // Set during a frame, it becomes szFocusModId on the next one, when the
    // list has its new rows (the moved mod, the Active gamemode row).
    char szPendingFocusModId[64];

    // A subpage header's BACK has the focus: Up from the Settings tabs' first, or
    // from a Mods or Contracts list's first row, as on Quick Play.
    bool bBackFocused;
    int32 alFocus[LAUNCHER_SCREEN_COUNT];
    int32 alTabFocus[TAB_COUNT];
    int32 lTab;
    bool bSettingsInOptions;

    const SModInfo *pPageMod;
    SModJson *pLuaPage;

    const SModJson *pConfirmRow;
    int32 lConfirmFocus;

    int32 lQuickFocus = QUICK_MISSION;
    // The picker open over the screen (QUICK_PISTOL to QUICK_EQUIPMENT, or QUICK_NOTORIETY) or -1, the
    // one to open with the screen (--launcher quick_start:large), and the item
    // focused in it (-1: the chosen option, on the first frame).
    int32 lQuickPanel = -1;
    int32 lQuickPanelOnEnter = -1;
    int32 lPanelFocus = -1;
    int32 lPanelItems;
    float fCarousel = -1.0f;
    float fCarouselWheel;
    int32 lBindingCell = CAPTURE_KEY_PRIMARY;
    bool editingTouchLayout;
    int32 lSelectedContract = 0;

    bool bChooseDefaults;
    // The Buttons tab's reset (aButtonsChoices) rather than the defaults for
    // everything.
    bool bDefaultsButtons;
    // Opened from Settings rather than on first run: Back leaves it unchanged.
    bool bDefaultsCancellable;
    int32 lDefaultsFocus;
    float afDefaultsCover[DEFAULTS_COUNT];
};

extern Navigation nav;
extern SLauncher s_Launcher;
extern SLauncherOverlay s_Overlay;
extern SMenuInput s_Input;
extern SPage s_Page;
extern SFocusHighlightAnim s_FocusAnim;
extern const SLauncherPaletteSDL *s_pPalette;
extern const char *const s_MissionNames[13];
extern const char *const s_Difficulties[4];
extern const char *const s_apszTabs[TAB_COUNT];
extern int s_iMission, s_iDifficulty, s_iNotoriety;
extern bool s_bQuickStart, s_bAutoLoadProfile;
extern ELauncherScreen s_eQuickPlayScreen;
extern char s_szImportMessage[256];
extern const char *s_pszPathError;
extern int32 s_lDraggingSliderRow, s_lDraggingSliderPage;

// launchersdl.cpp
float PromptWidth(const SPrompt &Prompt);
float DrawPrompt(ImDrawList *pDraw, float x, float fCentreY, const SPrompt &Prompt);

// launcherstate.cpp
const SModLevelDef *CustomMissionAt(int iMission);
bool HasLoadout();
void ResetFocus(ELauncherScreen eScreen);
void ReadLauncherPage(const SModInfo *pMod, const char *pszAction);
int32 LauncherModeCount(const SModInfo **ppFirst);
void Back();
void StartGame(bool bQuickStart, const char *pszGamemode = "");

// launcherinput.cpp
constexpr int MENU_STICK_THRESHOLD = 16000;
bool AnyInputHeld();
bool PcGameAvailable();
bool CanPlay();
#if defined(SDL_PLATFORM_IOS)
void SelectSharedSaveFolder();
#endif
void SelectGameFile(EDialogTarget eTarget);
void SelectImportSave();
void SelectFolder(int32 lTarget, const char *pszCurrent);
void PollDialog();
void LoadDisplayModes();
void CloseGamepads();
void RefreshGamepads();
void UpdateMenuGamepad();
const char *PadLabel(SDL_GamepadButton button);
int32 ModBindingId(int32 lMod, int32 lBinding);
void StopCapture();
bool CaptureEvent(const SDL_Event &Event);
void ProcessEvents();
void ReadMenuInput();
void ProcessMenuEvent(const SDL_Event &Event);
void BeginMenuInputFrame();

// launcherwidgets.cpp
const char *RestartHelp(const char *pszHelp);
ImU32 WithAlpha(ImU32 lColor, int iAlpha);
void DrawBackdrop(const ImVec2 &origin, const ImVec2 &size);
void SetFocusTarget(const ImVec2 &Min, const ImVec2 &Max, bool bClip = false, const ImVec2 &ClipMin = ImVec2(0.0f, 0.0f),
    const ImVec2 &ClipMax = ImVec2(0.0f, 0.0f));
float FocusItemCoverage(const ImVec2 &Min, const ImVec2 &Max, bool bFocused);
float Scaled(float fSize);
float MenuSize(float fSize, float fPhoneSize);
const char *EllipsizeLines(ImFont *pFont, float fSize, const char *pszText, float fMaxW, int32 lLines);
const char *Ellipsize(ImFont *pFont, float fSize, const char *pszText, float fMaxW);
ImFont *BodyFont();
ImFont *BoldFont();
ImFont *HeavyFont();
void BeginPage(int32 lScreenKey);
void EndPage(int32 lScreenKey);
void TextAt(ImDrawList *pDraw, ImFont *pFont, float fSize, const ImVec2 &Position, ImU32 lColor, const char *pszText);
ImVec2 TextSize(ImFont *pFont, float fSize, const char *pszText);
ImU32 LerpColor(ImU32 lA, ImU32 lB, float t);
void StyledTextAt(ImDrawList *pDraw, float fSize, const ImVec2 &Pos, ImU32 lColor, const char *pszText, int32 lWeight);
float TrackedTextWidth(float fSize, const char *pszText, float fTracking, int32 lWeight = WEIGHT_BOLD);
void TrackedTextAt(ImDrawList *pDraw, float fSize, const ImVec2 &Pos, ImU32 lColor, const char *pszText, float fTracking, int32 lWeight);
void ChevronLeft(ImDrawList *pDraw, float x, float y, float s, ImU32 lColor, float fThick = 1.6f);
void ChevronRight(ImDrawList *pDraw, float x, float y, float s, ImU32 lColor, float fThick = 1.6f);
const char *SentenceCase(const char *pszText);
SRow BeginRow(const char *pszLabel, const char *pszHelp, float fHeight, float fFontSize, bool bEnabled, const char *pszSubLabel = 0, bool bHasValue = true);
float SettingRowHeight();
float SettingFontSize();
float ValueRight(const SRow &Row);
int32 RowValue(const SRow &Row, const char *pszValue, float fFraction, bool bArrows, float fDefault = -1.0f, bool bOff = false,
    float *pfDragFraction = 0);
bool ToggleRow(const char *pszLabel, const char *pszHelp, bool *pbValue, bool bEnabled = true);
bool ChoiceRow(const char *pszLabel, const char *pszHelp, int32 *plIndex, int32 lCount, const char *const *ppszNames);
bool IntRow(const char *pszLabel, const char *pszHelp, int32 *plValue, int32 lMin, int32 lMax, int32 lStep, const char *pszFormat,
    const char *pszZero = 0, int32 lDefault = -1);
bool FloatRow(const char *pszLabel, const char *pszHelp, float *pfValue, float fMin, float fMax, float fStep, const char *pszFormat,
    float fDefault = -1.0f);
bool TextRow(const char *pszLabel, const char *pszHelp, const char *pszValue, int32 lMaxBytes, char *pszEdited,
    size_t lEditedSize, bool bEnabled = true);
bool ActionRow(const char *pszLabel, const char *pszHelp, const char *pszValue, bool bEnabled = true);
void InfoRow(const char *pszLabel, const char *pszValue);
void GroupLabel(const char *pszLabel);
void DrawSubpageHeader(const ImVec2 &Origin, float fMargin, const char *pszTitle);
const char *Upper(const char *pszText);
void BeginScrollList(const char *pszId, float fHeight);
void EndScrollList();
float DrawHelpCard(const ImVec2 &Min, float fWidth, const char *pszTitle, const char *pszHelp);

// launchermain.cpp
void DrawMainEyebrow(const ImVec2 &Origin, const ImVec2 &Area, float fMargin);
void DrawMainScreen();

// launcherquickplay.cpp
void DrawCover(ImDrawList *pDraw, const SLauncherImage &Image, const ImVec2 &Min, const ImVec2 &Max, float fFocusV, ImU32 lTint);
bool DrawWeaponPicture(ImDrawList *pDraw, const char *pszModel, uint64 lUpgrades, bool bTurning, const ImVec2 &Centre, float fMaxW, float fMaxH,
    ImU32 lTint, bool bRight = false);
void EnsureQuickArt();
void DrawQuickPlay(const ImVec2 &Origin, const ImVec2 &Area, float fMargin, float fBottom);

// launchersettings.cpp
void ModSettingRow(int32 lMod, int32 lSetting, const char *pszFallbackHelp);
void DrawOtherModSettings(const char *pszTab, const char *const *ppszDrawn, int32 lDrawn);
void ResetDisplay();
int32 SettingsTabCount();
void UpdateSettingsSidebarInput();
void DrawSettingsSidebar(const ImVec2 &Origin, float fWidth);
void DrawSettingsTab(float fListBottom);

// launchercontrols.cpp
void BindingHeader();
void DrawControlsTab();
void DrawButtonsTab();

// launchermods.cpp
int32 FindActiveGamemodeModIndex();
bool HasCardSettings(const SModInfo *pMod);
void OpenModPage(int32 lMod);
void DrawModsPage(float fListBottom);
float DrawModCard(const ImVec2 &Min, float fWidth);
void DrawContractsPage(float fListBottom);
float DrawContractCard(const ImVec2 &Min, float fWidth);
bool StartRandomiser(bool bSave);
bool RandomiserCanStart();
void DrawRandomiserPage(float fListBottom);
float DrawRandomiserCard(const ImVec2 &Min, float fWidth);
void DrawLuaPage(float fListBottom);

// launcherdefaults.cpp
void OpenButtonsDefaultsChoice();
void OpenDefaultsChoice(bool bCancellable);
void DrawDefaultsChoice(const ImVec2 &Origin, const ImVec2 &Area);

} // namespace LauncherUI
