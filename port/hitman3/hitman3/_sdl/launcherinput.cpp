#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "hitman3/gui/_sdl/saveimportsdl.h"
#include "hitman3/gui/_sdl/savesdl.h"
#include "engine/mods/_sdl/modcontracts.h"
#include "engine/system/_sdl/webfilesdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pcdata/pchdfonts.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "mobile/filepicker.h"
#include "hitman3/levelcontrol/levellinking.h"
#include "backends/imgui_impl_sdl3.h"

using namespace LauncherUI;

namespace LauncherUI {

static const float TRIGGER_CAPTURE = 0.6f;
static const float AXIS_SCALE = 1.0f / 32768.0f;

// True for a supported installation folder, PC ZIP or Xbox 360 ISO.
static bool CheckPcInstall(const char *pszPath)
{
    if (!pszPath || !pszPath[0] || !DiscOpen(pszPath))
        return false;
    const bool bPc = DiscIsPcInstall();
    DiscClose();
    return bPc;
}

// Checks whether the configured PC installation is valid; re-checked whenever
// its path changes.
bool PcGameAvailable()
{
    const SSettingsSDL &S = Settings();
    if (SDL_strcmp(S.szPcInstallPath, s_Launcher.szCheckedPcPath) != 0) {
        SDL_strlcpy(s_Launcher.szCheckedPcPath, S.szPcInstallPath, sizeof(s_Launcher.szCheckedPcPath));
        s_Launcher.bPcGame = CheckPcInstall(S.szPcInstallPath);
    }
    return s_Launcher.bPcGame;
}

bool CanPlay()
{
    return PcGameAvailable();
}

} // namespace LauncherUI

const char *LauncherGameSource()
{
    return Settings().szPcInstallPath;
}

namespace LauncherUI {

static void SDLCALL DialogDone(void *, const char *const *ppFiles, int)
{
    if (ppFiles && ppFiles[0] && SDL_strlen(ppFiles[0]) < sizeof(s_Launcher.szDialogPath))
        SDL_strlcpy(s_Launcher.szDialogPath, ppFiles[0], sizeof(s_Launcher.szDialogPath));
    else
        s_Launcher.szDialogPath[0] = 0;
    SDL_SetAtomicInt(&s_Launcher.lDialogDone, 1);
}

#if defined(SDL_PLATFORM_IOS)
void SelectSharedSaveFolder()
{
    if (s_Launcher.dialogOpen)
        return;
    s_Launcher.dialogOpen = true;
    s_Launcher.lDialogTarget = DIALOG_SAVE_FOLDER;
    ShowIosSaveFolder(s_Launcher.pWindow, DialogDone);
}
#endif

#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_EMSCRIPTEN)
// Validate the selected stream before replacing the previous import. A new
// pick can reuse a document ID or browser filename with different contents.
static void ImportGameFile(const char *picked)
{
    SSettingsSDL &paths = Settings();
    char previous[SETTINGS_PATH_MAX];
    SDL_strlcpy(previous, paths.szPcInstallPath, sizeof(previous));
    SDL_strlcpy(paths.szPcInstallPath, picked, sizeof(paths.szPcInstallPath));
    PcZipClose();
    s_Launcher.szCheckedPcPath[0] = 0;
    const bool valid = PcGameAvailable();
    const bool saved = valid && SettingsSave();
#if defined(SDL_PLATFORM_EMSCRIPTEN)
    WebFinishGamePick(saved);
#endif
    if (saved) {
        UserRemoveContainerImport(previous, picked);
        return;
    }
    PcZipClose();
    s_Launcher.szCheckedPcPath[0] = 0;
    SDL_strlcpy(paths.szPcInstallPath, previous, sizeof(paths.szPcInstallPath));
    UserRemoveContainerImport(picked, previous);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Game data",
        valid ? "Unable to save the new game data location." : "Choose a Blood Money PC installation ZIP or an English Xbox 360 retail ISO.",
        s_Launcher.pWindow);
}
#endif

void SelectGameFile(EDialogTarget eTarget)
{
    if (s_Launcher.dialogOpen)
        return;
    s_Launcher.dialogOpen = true;
    s_Launcher.lDialogTarget = eTarget;
    if (eTarget == DIALOG_HD_FONTS) {
        const char *pszPath = Settings().szHdFontsPath;
        SDL_ShowOpenFileDialog(DialogDone, 0, s_Launcher.pWindow, nullptr, 0, pszPath[0] ? pszPath : nullptr, false);
        return;
    }
#if defined(SDL_PLATFORM_IOS)
    ShowIosGameFile(s_Launcher.pWindow, DialogDone);
#elif defined(SDL_PLATFORM_EMSCRIPTEN)
    WebShowOpenGameDialog(DialogDone);
#elif defined(SDL_PLATFORM_ANDROID)
    // Providers often report ISOs as generic binary data. SDL converts
    // extension filters to MIME types, which would hide those documents.
    SDL_ShowOpenFileDialog(DialogDone, 0, s_Launcher.pWindow, nullptr, 0, nullptr, false);
#else
    // A system picker chooses files or folders, not both: an installation
    // folder is chosen by its HitmanBloodMoney.exe (or any file in it).
    static const SDL_DialogFileFilter s_aFilters[] = { { "PC ZIP, HitmanBloodMoney.exe or Xbox 360 ISO", "zip;exe;iso" }, { "All files", "*" } };
    const char *pszStart = Settings().szPcInstallPath;
    SDL_ShowOpenFileDialog(DialogDone, 0, s_Launcher.pWindow, s_aFilters, SDL_arraysize(s_aFilters), pszStart[0] ? pszStart : 0, false);
#endif
}

#if !defined(SDL_PLATFORM_IOS) && !defined(SDL_PLATFORM_ANDROID) && !defined(SDL_PLATFORM_EMSCRIPTEN)
// Cuts the path's last component off, in place; false when there is none.
static bool StripLastComponent(char *pszPath)
{
    char *pszName = const_cast<char *>(PortHostBaseName(pszPath));
    if (pszName == pszPath)
        return false;
    pszName[-1] = 0;
    if (pszPath[0] == 0 || (pszPath[1] == ':' && pszPath[2] == 0)) {
        // Keep the root: "/" or "C:/".
        pszName[-1] = '/';
        pszName[0] = 0;
    }
    return true;
}

// Keep a folder, game ZIP or disc image as selected. A file inside a PC
// installation (including Scenes/HitmanBloodMoney.zip) identifies its folder.
static void ResolvePcDataPick(char *pszPath)
{
    SDL_PathInfo Info;
    if (SDL_GetPathInfo(pszPath, &Info) && Info.type == SDL_PATHTYPE_DIRECTORY)
        return;
    if (PortEndsWithNoCase(pszPath, ".iso"))
        return;
    if (PortEndsWithNoCase(pszPath, ".zip")) {
        if (!PortEndsWithNoCase(pszPath, "Scenes/HitmanBloodMoney.zip") && !PortEndsWithNoCase(pszPath, "Scenes\\HitmanBloodMoney.zip"))
            return;
        StripLastComponent(pszPath);
    } else if (!(SDL_GetPathInfo(pszPath, &Info) && Info.type == SDL_PATHTYPE_FILE))
        return;
    StripLastComponent(pszPath);
}
#endif

// A save of the original game: a PCSX2 memory card, a .psu, a PS2 save's
// files or the PC version's Profile.pro (the PS2 profile file has no
// extension, so all files are offered too).
void SelectImportSave()
{
    if (s_Launcher.dialogOpen)
        return;
    s_Launcher.dialogOpen = true;
    s_Launcher.lDialogTarget = DIALOG_IMPORT_SAVE;
#if defined(SDL_PLATFORM_EMSCRIPTEN)
    // Any file: the PS2 profile file has no extension. A browser picks one file,
    // so a PS2 save's folder is not searched for the other profile files.
    WebShowOpenFileDialog(DialogDone, "");
#else
    static const SDL_DialogFileFilter s_aFilters[] = { { "Blood Money saves (memory card, .psu, Profile.pro)", "ps2;psu;pro;mcd;bin" },
        { "All files", "*" } };
    SDL_ShowOpenFileDialog(DialogDone, 0, s_Launcher.pWindow, s_aFilters, SDL_arraysize(s_aFilters), 0, false);
#endif
}

// The last import's outcome, for the Files tab.
void SelectFolder(int32 lTarget, const char *pszCurrent)
{
    if (s_Launcher.dialogOpen)
        return;
    s_Launcher.dialogOpen = true;
    s_Launcher.lDialogTarget = lTarget;
    SDL_ShowOpenFolderDialog(DialogDone, 0, s_Launcher.pWindow, pszCurrent[0] ? pszCurrent : 0, false);
}

void PollDialog()
{
    if (!SDL_GetAtomicInt(&s_Launcher.lDialogDone))
        return;
    SDL_SetAtomicInt(&s_Launcher.lDialogDone, 0);
    s_Launcher.dialogOpen = false;
    if (!s_Launcher.szDialogPath[0])
        return;
    SSettingsSDL &Paths = Settings();
    if (s_Launcher.lDialogTarget == DIALOG_IMPORT_SAVE) {
        SSaveImportReport Report;
        SaveImportVanilla(s_Launcher.szDialogPath, &Report);
        SDL_strlcpy(s_szImportMessage, Report.szMessage, sizeof(s_szImportMessage));
        return;
    }
    if (s_Launcher.lDialogTarget == DIALOG_SETTINGS_FOLDER) {
        // Moving the settings saves them in the new place.
        s_pszPathError = SettingsMoveConfig(s_Launcher.szDialogPath) ? 0 : "Unable to change the settings directory.";
        return;
    }
    if (s_Launcher.lDialogTarget == DIALOG_PC_DATA) {
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_EMSCRIPTEN)
        ImportGameFile(s_Launcher.szDialogPath);
        return;
#else
        ResolvePcDataPick(s_Launcher.szDialogPath);
        SDL_strlcpy(Paths.szPcInstallPath, s_Launcher.szDialogPath, sizeof(Paths.szPcInstallPath));
        s_Launcher.szCheckedPcPath[0] = 0;
#endif
    } else if (s_Launcher.lDialogTarget == DIALOG_HD_FONTS) {
        if (!PcHdFontsLoad(s_Launcher.szDialogPath)) {
            s_pszPathError = "Choose the Blood Money Xbox 360 demo package.";
            return;
        }
        SDL_strlcpy(Paths.szHdFontsPath, s_Launcher.szDialogPath, sizeof(Paths.szHdFontsPath));
        s_pszPathError = 0;
    } else if (s_Launcher.lDialogTarget == DIALOG_SAVE_FOLDER) {
        SDL_strlcpy(Paths.szSaveDirectory, s_Launcher.szDialogPath, sizeof(Paths.szSaveDirectory));
        s_pszPathError = 0;
    } else if (s_Launcher.lDialogTarget == DIALOG_TEXTURE_PACK) {
        SDL_strlcpy(Paths.szTexturePackPath, s_Launcher.szDialogPath, sizeof(Paths.szTexturePackPath));
    }
    SettingsSave();
}

void LoadDisplayModes()
{
    s_Launcher.lNrModes = 0;
    int iCount = 0;
    SDL_DisplayMode **ppModes = SDL_GetFullscreenDisplayModes(SDL_GetDisplayForWindow(s_Launcher.pWindow), &iCount);
    for (int i = 0; i < iCount && s_Launcher.lNrModes < LAUNCHER_MAX_MODES; i++)
        s_Launcher.aModes[s_Launcher.lNrModes++] = *ppModes[i];
    SDL_free(ppModes);
}

static ImVector<SDL_Gamepad *> s_Gamepads;

// Whether a key, mouse button or pad button is still held.
bool AnyInputHeld()
{
    int iCount = 0;
    const bool *pbKeys = SDL_GetKeyboardState(&iCount);
    for (int i = 0; pbKeys && i != iCount; i++) {
        if (pbKeys[i])
            return true;
    }
    if (SDL_GetMouseState(0, 0) != 0)
        return true;
    for (SDL_Gamepad *pPad : s_Gamepads) {
        for (int i = 0; i != SDL_GAMEPAD_BUTTON_COUNT; i++) {
            if (SDL_GetGamepadButton(pPad, static_cast<SDL_GamepadButton>(i)))
                return true;
        }
    }
    return false;
}

void CloseGamepads()
{
    for (SDL_Gamepad *pad : s_Gamepads)
        SDL_CloseGamepad(pad);
    s_Gamepads.clear();
}

void RefreshGamepads()
{
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    // Keep open handles for input events from every attached controller.
    for (int i = s_Gamepads.Size - 1; i >= 0; --i) {
        if (!SDL_GamepadConnected(s_Gamepads[i])) {
            SDL_CloseGamepad(s_Gamepads[i]);
            s_Gamepads.erase(s_Gamepads.Data + i);
        }
    }
    for (int i = 0; i < count; ++i) {
        SDL_Gamepad *open = SDL_GetGamepadFromID(ids[i]);
        if (!open || !s_Gamepads.contains(open)) {
            if (SDL_Gamepad *pad = InputOpenGamepad(ids[i]))
                s_Gamepads.push_back(pad);
        }
    }
    if (!s_Gamepads.contains(SDL_GetGamepadFromID(s_Launcher.activePad))) {
        s_Launcher.activePad = s_Gamepads.empty() ? 0 : SDL_GetGamepadID(s_Gamepads[0]);
        if (s_Launcher.activePad)
            ImGui::SetNavCursorVisible(true);
    }
    SDL_free(ids);
}

// ImGui normally uses the left stick for scrolling. Give it the same menu
// directions as the D-pad so both inputs move focus and adjust sliders.
void UpdateMenuGamepad()
{
    ImGuiIO &io = ImGui::GetIO();
    SDL_Gamepad *pad = SDL_GetGamepadFromID(s_Launcher.activePad);
    if (pad)
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    const bool active = pad && !s_Launcher.dialogOpen;
    static const struct {
        ImGuiKey key;
        SDL_GamepadButton button;
    } buttons[] = {
        { ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH },
        { ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST },
        { ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST },
        { ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH },
        { ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER },
        { ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER },
        { ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START }
    };
    for (const auto &binding : buttons)
        io.AddKeyEvent(binding.key, active && SDL_GetGamepadButton(pad, binding.button));

    const int x = active ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) : 0;
    const int y = active ? SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY) : 0;
    bool horizontal = SDL_abs(x) > SDL_abs(y);
    const bool stick[] = { horizontal && x < -MENU_STICK_THRESHOLD, horizontal && x > MENU_STICK_THRESHOLD,
        !horizontal && y < -MENU_STICK_THRESHOLD, !horizontal && y > MENU_STICK_THRESHOLD };
    static const SDL_GamepadButton dpad[] = { SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
        SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN };
    static const ImGuiKey directions[] = { ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
        ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown };
    for (int i = 0; i < IM_ARRAYSIZE(directions); ++i)
        io.AddKeyEvent(directions[i], stick[i] || (active && SDL_GetGamepadButton(pad, dpad[i])));
}

const char *PadLabel(SDL_GamepadButton button)
{
    SDL_Gamepad *pad = SDL_GetGamepadFromID(s_Launcher.activePad);
    switch (SDL_GetGamepadButtonLabel(pad, button)) {
    case SDL_GAMEPAD_BUTTON_LABEL_CROSS:
        return "Cross";
    case SDL_GAMEPAD_BUTTON_LABEL_CIRCLE:
        return "Circle";
    case SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE:
        return "Triangle";
    case SDL_GAMEPAD_BUTTON_LABEL_A:
        return "A";
    case SDL_GAMEPAD_BUTTON_LABEL_B:
        return "B";
    case SDL_GAMEPAD_BUTTON_LABEL_X:
        return "X";
    case SDL_GAMEPAD_BUTTON_LABEL_Y:
        return "Y";
    default:
        return button == SDL_GAMEPAD_BUTTON_SOUTH ? "Bottom button" : button == SDL_GAMEPAD_BUTTON_EAST ? "Right button"
                                                                                                        : "Top button";
    }
}

int32 ModBindingId(int32 lMod, int32 lBinding)
{
    return BINDING_MOD_FIRST + lMod * MOD_MAX_BINDINGS + lBinding;
}

// A key or gamepad input is bound to one action at a time, the game's or a
// mod's: taking it for one clears it from every other.
static void BindKey(int32 lAction, int32 lSlot, SDL_Scancode Key)
{
    SSettingsSDL &Bindings = Settings();
    for (int32 i = 0; i != INPUT_ACTION_COUNT; i++) {
        for (int32 k = 0; k != SETTINGS_KEYS_PER_ACTION; k++) {
            if (Bindings.aKeys[i][k] == Key)
                Bindings.aKeys[i][k] = SDL_SCANCODE_UNKNOWN;
        }
    }
    ModManagerBindingsClearKey(Key);
    if (lAction < BINDING_MOD_FIRST)
        Bindings.aKeys[lAction][lSlot] = Key;
    else
        ModManagerBindingSetKey((lAction - BINDING_MOD_FIRST) / MOD_MAX_BINDINGS, (lAction - BINDING_MOD_FIRST) % MOD_MAX_BINDINGS, lSlot, Key);
}

static void BindGamepad(int32 lAction, int32 lBind)
{
    SSettingsSDL &Bindings = Settings();
    for (int32 i = 0; i != INPUT_ACTION_COUNT; i++) {
        if (Bindings.aGamepad[i] == lBind)
            Bindings.aGamepad[i] = GAMEPAD_BIND_NONE;
    }
    ModManagerBindingsClearPad(lBind);
    if (lAction < BINDING_MOD_FIRST)
        Bindings.aGamepad[InputPadBindingSlot(lAction)] = lBind;
    else
        ModManagerBindingSetPad((lAction - BINDING_MOD_FIRST) / MOD_MAX_BINDINGS, (lAction - BINDING_MOD_FIRST) % MOD_MAX_BINDINGS, lBind);
}

// A modern keyboard and mouse binding (EKbmBindSDL) is one action's at a time;
// the game's keys (aKeys) keep theirs, as the layout comes before them.
static void BindKbm(int32 lAction, int32 lSlot, int32 lBind)
{
    SSettingsSDL &S = Settings();
    for (int32 i = 0; i != KBM_ACTION_COUNT; i++) {
        for (int32 k = 0; k != SETTINGS_KEYS_PER_ACTION; k++) {
            if (S.aKbmBinds[i][k] == lBind)
                S.aKbmBinds[i][k] = KBM_BIND_NONE;
        }
    }
    S.aKbmBinds[lAction][lSlot] = lBind;
}

void StopCapture()
{
    s_Launcher.lCaptureAction = -1;
    s_Launcher.lCaptureSlot = CAPTURE_NONE;
}

// While a binding waits for input, the input goes to the binding, not to
// ImGui's keyboard or gamepad navigation. Left and right clicks cancel standard key capture.
bool CaptureEvent(const SDL_Event &Event)
{
    if (s_Launcher.lCaptureSlot == CAPTURE_NONE)
        return false;
    const int32 lAction = s_Launcher.lCaptureAction;
    // A modern keyboard and mouse action also takes a mouse button or the wheel.
    if (lAction >= BINDING_KBM_FIRST) {
        int32 lBind = KBM_BIND_NONE;
        switch (Event.type) {
        case SDL_EVENT_KEY_DOWN:
            if (!Event.key.repeat)
                lBind = Event.key.scancode;
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (Event.button.button >= SDL_BUTTON_LEFT && Event.button.button <= SDL_BUTTON_X2)
                lBind = KBM_BIND_MOUSE + Event.button.button;
            break;
        case SDL_EVENT_MOUSE_WHEEL:
            if (Event.wheel.y != 0.0f)
                lBind = (Event.wheel.y > 0.0f) == (Event.wheel.direction != SDL_MOUSEWHEEL_FLIPPED) ? KBM_BIND_WHEEL_UP : KBM_BIND_WHEEL_DOWN;
            break;
        case SDL_EVENT_KEY_UP:
            return false;
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            return true;
        default:
            return false;
        }
        if (lBind != KBM_BIND_NONE) {
            BindKbm(lAction - BINDING_KBM_FIRST, s_Launcher.lCaptureSlot, lBind);
            StopCapture();
        }
        return true;
    }
    switch (Event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (s_Launcher.lCaptureSlot != CAPTURE_GAMEPAD && !Event.key.repeat) {
            BindKey(lAction, s_Launcher.lCaptureSlot, Event.key.scancode);
            StopCapture();
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (s_Launcher.lCaptureSlot == CAPTURE_GAMEPAD) {
            BindGamepad(lAction, Event.gbutton.button);
            StopCapture();
        }
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (s_Launcher.lCaptureSlot == CAPTURE_GAMEPAD && Event.gaxis.value * AXIS_SCALE > TRIGGER_CAPTURE) {
            if (Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || Event.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
                BindGamepad(lAction, Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? GAMEPAD_BIND_LEFT_TRIGGER : GAMEPAD_BIND_RIGHT_TRIGGER);
                StopCapture();
            }
        }
        return true;
    case SDL_EVENT_KEY_UP:
        // A release goes on to ImGui: the Enter that started the wait is released
        // during it, and ImGui, which saw it go down, would otherwise keep it held
        // and miss the next press of Enter. A release of a key ImGui never saw go
        // down does nothing there.
        return false;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (s_Launcher.lCaptureSlot != CAPTURE_GAMEPAD && SettingsBindingKey(Event) != SDL_SCANCODE_UNKNOWN)
            BindKey(lAction, s_Launcher.lCaptureSlot, SettingsBindingKey(Event));
        StopCapture();
        return true;
    default:
        return false;
    }
}

void ProcessMenuEvent(const SDL_Event &Event)
{
    if (!CaptureEvent(Event) && !s_Page.touch.Handle(Event))
        ImGui_ImplSDL3_ProcessEvent(&Event);
}

void BeginMenuInputFrame()
{
    // SDL can send the synthetic mouse-up before a finger cancellation.
    // Wait until the event queue is drained before committing a tap.
    if (s_Page.touch.Tapped()) {
        // Use the original point even if the finger drifted across a row
        // boundary. ImGui queues the press and release for successive frames.
        ImGuiIO &io = ImGui::GetIO();
        io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
        io.AddMousePosEvent(s_Page.touch.start.x, s_Page.touch.start.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    }
    ImGui_ImplSDL3_NewFrame();
}

void ProcessEvents()
{
    SDL_Event Event;
    while (SDL_PollEvent(&Event)) {
        if (Event.type == SDL_EVENT_QUIT || Event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            s_Launcher.bRunning = false;
            continue;
        }
        if (Event.type == SDL_EVENT_GAMEPAD_ADDED || Event.type == SDL_EVENT_GAMEPAD_REMOVED)
            RefreshGamepads();
        if (Event.type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
            (Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || Event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) &&
            SDL_abs(Event.gaxis.value) > MENU_STICK_THRESHOLD)
            s_Launcher.activePad = Event.gaxis.which;
        if (Event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
            s_Launcher.activePad = Event.gbutton.which;
        ProcessMenuEvent(Event);
    }
}

void ReadMenuInput()
{
    SDL_zero(s_Input);
    if (s_Launcher.blockBack)
        return;
    // While a text field takes typing, Q, E, R, Backspace and the arrows belong
    // to it, not to the menu.
    if (ImGui::GetIO().WantTextInput) {
        const ImVec2 Delta = ImGui::GetIO().MouseDelta;
        s_Input.bMouseMoved = Delta.x != 0.0f || Delta.y != 0.0f;
        return;
    }
    s_Input.bUp = ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp);
    s_Input.bDown = ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown);
    s_Input.bLeft = ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft);
    s_Input.bRight = ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight);
    s_Input.bAccept = ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_Space, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false);
    s_Input.bBack = ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false) ||
        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
    s_Input.bClear = ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false);
    s_Input.bReset = ImGui::IsKeyPressed(ImGuiKey_R, false);
    s_Input.bTabPrev = ImGui::IsKeyPressed(ImGuiKey_Q, false) || ImGui::IsKeyPressed(ImGuiKey_PageUp, false) ||
        ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false);
    s_Input.bTabNext = ImGui::IsKeyPressed(ImGuiKey_E, false) || ImGui::IsKeyPressed(ImGuiKey_PageDown, false) ||
        ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false);
    s_Input.bStart = ImGui::IsKeyPressed(ImGuiKey_P, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false);
    const ImVec2 Delta = ImGui::GetIO().MouseDelta;
    s_Input.bMouseMoved = Delta.x != 0.0f || Delta.y != 0.0f;
}

} // namespace LauncherUI
