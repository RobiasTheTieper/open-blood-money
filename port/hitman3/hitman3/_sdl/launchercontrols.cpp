#include "hitman3/hitman3/_sdl/launcherinternal.h"
#include "engine/system/_sdl/portstring.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/system/_sdl/sysinterfacesdl.h"
#include "engine/zwindows/xmlinterface/system/_sdl/defaultoptionssdl.h"

namespace LauncherUI {

static const char *const s_apszButtonIcons[BUTTON_ICONS_COUNT] = { "AUTOMATIC", "PLAYSTATION", "XBOX" };
static const char *const s_apszPrompts[PROMPTS_COUNT] = { "AUTOMATIC", "KEYBOARD", "CONTROLLER" };
static const char *const s_apszTouchControls[TOUCH_CONTROLS_COUNT] = { "AUTOMATIC", "ON", "OFF" };

// A key's name, in the footer's short forms where SDL's is long.
static const char *KeyText(SDL_Scancode Key)
{
    switch (Key) {
    case SDL_SCANCODE_UNKNOWN:
        return 0;
    case SDL_SCANCODE_ESCAPE:
        return "ESC";
    case SDL_SCANCODE_RETURN:
        return "ENTER";
    case SDL_SCANCODE_BACKSPACE:
        return "BKSP";
    default:
        return SDL_GetScancodeName(Key);
    }
}

// The pad family the controller column names: the Button Icons setting, or
// with Automatic the pad in use (Xbox names when there is none).
static bool PlayStationNames()
{
    const int32 lIcons = Settings().lButtonIcons;
    if (lIcons != BUTTON_ICONS_AUTO)
        return lIcons == BUTTON_ICONS_PLAYSTATION;
    SDL_Gamepad *pad = SDL_GetGamepadFromID(s_Launcher.activePad);
    return pad && SDL_GetGamepadButtonLabel(pad, SDL_GAMEPAD_BUTTON_SOUTH) == SDL_GAMEPAD_BUTTON_LABEL_CROSS;
}

static const char *GamepadText(int32 lBind)
{
    if (const char *pszExtra = InputGamepadExtraButtonLabel(SDL_GetGamepadFromID(s_Launcher.activePad), lBind))
        return pszExtra;
    static const char *s_Xbox[GAMEPAD_BIND_COUNT] = {
        "A", "B", "X", "Y", "VIEW", "GUIDE", "MENU", "LS",
        "RS", "LB", "RB", "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT", "D-PAD RIGHT",
        "MISC 1", "PADDLE R1", "PADDLE L1", "PADDLE R2", "PADDLE L2", "TOUCHPAD", "MISC 2", "MISC 3",
        "MISC 4", "MISC 5", "MISC 6", "LT", "RT"
    };
    static const char *s_PlayStation[GAMEPAD_BIND_COUNT] = {
        "CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "SELECT", "PS", "START", "L3",
        "R3", "L1", "R1", "D-PAD UP", "D-PAD DOWN", "D-PAD LEFT", "D-PAD RIGHT",
        "MISC 1", "PADDLE R1", "PADDLE L1", "PADDLE R2", "PADDLE L2", "TOUCHPAD", "MISC 2", "MISC 3",
        "MISC 4", "MISC 5", "MISC 6", "L2", "R2"
    };
    if (lBind < 0 || lBind >= GAMEPAD_BIND_COUNT)
        return 0;
    return PlayStationNames() ? s_PlayStation[lBind] : s_Xbox[lBind];
}

// Action labels indexed by EInputActionSDL (gameplay controls + port utility hotkeys).
static const char *const s_apszActionNames[INPUT_ACTION_COUNT] = {
    "Map", "Reload", "Sneak", "Fire", "Drop / cancel", "Pick up", "Action", "Holster / inventory", "Objectives",
    "Throw", "Camera", "Pause", "Zoom in", "Menu right", "Zoom out", "Menu left",
    "Move left", "Move right", "Move forward", "Move back", "Look left", "Look right", "Look up", "Look down",
    "Quick save", "Quick load", "Debug menu", "Mod inspector", "Reload mods", "Toggle fullscreen"
};

// What the PC version uses for the actions it gives no key, shown in their
// empty key cell: the game reads the mouse and the G hold itself.
static const char *const s_apszPcMouse[INPUT_ACTION_COUNT] = {
    0, 0, 0, "LEFT MOUSE", 0, 0, 0, "RIGHT MOUSE", 0, "HOLD G", 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, "MOUSE", "MOUSE", "MOUSE", "MOUSE",
    0, 0, 0, 0, 0, 0
};

// The cell of the focused binding row Left and Right have chosen: the key,
// the alternate key or the controller button (ECaptureSlot's numbers).

static float BindingCellWidth()
{
    return Scaled(138.0f);
}

static float BindingCellRight(float fValueRight, int32 lCell)
{
    return fValueRight - static_cast<float>(CAPTURE_GAMEPAD - lCell) * BindingCellWidth();
}

// The column heads, pinned above the scrolling bindings.
void BindingHeader()
{
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const ImVec2 Position = ImGui::GetCursorScreenPos();
    const float fValueRight = Position.x + s_Page.fRowWidth - Scaled(22.0f);
    const float fHeadSize = MenuSize(13.0f, 20.0f);
    const float fTrack = MenuSize(2.0f, 0.6f);
    static const char *const s_apszHeads[3] = { "KEY", "ALTERNATE", "CONTROLLER" };
    const int32 lFirst = InputHasKeyboard() ? CAPTURE_KEY_PRIMARY : CAPTURE_GAMEPAD;
    for (int32 i = lFirst; i <= CAPTURE_GAMEPAD; i++) {
        const float fW = TrackedTextWidth(fHeadSize, s_apszHeads[i], fTrack);
        TrackedTextAt(pDraw, fHeadSize, ImVec2(BindingCellRight(fValueRight, i) - Scaled(64.0f) - fW * 0.5f, Position.y), COLOR_MUTED,
            s_apszHeads[i], fTrack, WEIGHT_BOLD);
    }
    TrackedTextAt(pDraw, fHeadSize, ImVec2(Position.x + Scaled(18.0f), Position.y), COLOR_MUTED, "ACTION", fTrack, WEIGHT_BOLD);
    pDraw->AddLine(ImVec2(Position.x, Position.y + fHeadSize + Scaled(10.0f)),
        ImVec2(Position.x + s_Page.fRowWidth, Position.y + fHeadSize + Scaled(10.0f)), COLOR_RULE, 1.0f);
    ImGui::Dummy(ImVec2(0.0f, fHeadSize + Scaled(12.0f)));
}

// A key cap centred on fCentreX: an outlined box with the key's name, or a
// dashed one with a dash in it for an empty slot.
static void BindingCap(ImDrawList *pDraw, float fCentreX, float fCentreY, const char *pszText, ImU32 lColor, ImU32 lOutline, bool bEmpty, bool bBox, bool bChosen)
{
    const float fSize = pszText[0] && !pszText[1] ? MenuSize(16.0f, 24.0f) : MenuSize(14.0f, 20.0f);
    const float fHeight = MenuSize(26.0f, 34.0f);
    const ImVec2 Size = TextSize(BoldFont(), fSize, pszText);
    const float fWidth = SDL_max(Scaled(42.0f), Size.x + Scaled(16.0f));
    const ImVec2 Min(fCentreX - fWidth * 0.5f, fCentreY - fHeight * 0.5f);
    const ImVec2 Max(fCentreX + fWidth * 0.5f, fCentreY + fHeight * 0.5f);
    if (bEmpty) {
        pDraw->AddLine(ImVec2(fCentreX - Scaled(5.0f), fCentreY), ImVec2(fCentreX + Scaled(5.0f), fCentreY), lColor, Scaled(1.5f));
        if (!bBox)
            return;
        const float fDash = Scaled(4.0f);
        for (float x = Min.x; x < Max.x; x += fDash * 2.0f) {
            pDraw->AddLine(ImVec2(x, Min.y), ImVec2(SDL_min(x + fDash, Max.x), Min.y), lOutline, 1.2f);
            pDraw->AddLine(ImVec2(x, Max.y), ImVec2(SDL_min(x + fDash, Max.x), Max.y), lOutline, 1.2f);
        }
        for (float y = Min.y; y < Max.y; y += fDash * 2.0f) {
            pDraw->AddLine(ImVec2(Min.x, y), ImVec2(Min.x, SDL_min(y + fDash, Max.y)), lOutline, 1.2f);
            pDraw->AddLine(ImVec2(Max.x, y), ImVec2(Max.x, SDL_min(y + fDash, Max.y)), lOutline, 1.2f);
        }
        return;
    }
    if (bChosen) {
        pDraw->AddRectFilled(Min, Max, COLOR_ON_RED, Scaled(3.0f));
        StyledTextAt(pDraw, fSize, ImVec2(Min.x + (fWidth - Size.x) * 0.5f, fCentreY - Size.y * 0.5f), COLOR_RED, pszText, WEIGHT_BOLD);
    } else {
        pDraw->AddRect(Min, Max, lOutline, Scaled(3.0f), 0, Scaled(1.4f));
        StyledTextAt(pDraw, fSize, ImVec2(Min.x + (fWidth - Size.x) * 0.5f, fCentreY - Size.y * 0.5f), lColor, pszText, WEIGHT_BOLD);
    }
}

// One control: what it does, its two keys (their names, or null for none) and
// its controller button in three cells (no controller cell for a stick
// direction or a modern keyboard and mouse action, bStick). lId names the row
// for capture (BindKey). Returns the cell the player cleared, or -1.
static int32 BindingRowCells(int32 lId, const char *pszLabel, const char *pszHelpTail, const char *const *ppszKeys, int32 lPad, bool bStick,
    const char *pszPcMouse)
{
    const bool bKeyboard = InputHasKeyboard();
    if (bStick && !bKeyboard)
        return -1;
    static char s_aszHelp[BINDING_ROW_COUNT][320];
    if (!bKeyboard) {
        const char *pszPad = GamepadText(lPad);
        SDL_snprintf(s_aszHelp[lId], sizeof(s_aszHelp[lId]), "%s%sController: %s. Confirm to rebind or press Triangle / Y to clear.",
            pszHelpTail ? pszHelpTail : "", pszHelpTail && pszHelpTail[0] ? " " : "", pszPad ? pszPad : "none");
    } else {
        const char *pszKey = ppszKeys[CAPTURE_KEY_PRIMARY];
        const char *pszAlternate = ppszKeys[CAPTURE_KEY_ALTERNATE];
        const char *pszPad = bStick ? 0 : GamepadText(lPad);
        char szBound[96];
        const char *pszFirst = pszKey ? pszKey : (pszPcMouse ? pszPcMouse : "none");
        SDL_snprintf(szBound, sizeof(szBound), "%s %s%s%s%s%s.", pszKey || !pszPcMouse ? "Key" : "PC:", pszFirst, pszAlternate ? " or " : "",
            pszAlternate ? pszAlternate : "",
            bStick ? "" : ", controller ", bStick ? "" : (pszPad ? pszPad : "none"));
        SDL_snprintf(s_aszHelp[lId], sizeof(s_aszHelp[lId]), "%s%s%s %s", pszHelpTail ? pszHelpTail : "", pszHelpTail && pszHelpTail[0] ? " " : "",
            szBound,
            bStick ? "Choose a slot with Left or Right. Enter binds a key or Mouse 3, 4 or 5. Delete clears it."
                   : "Left and Right choose the column. Enter binds a key, Mouse 3, 4 or 5, or a pad button. Delete or Triangle / Y clears it.");
    }
    SRow Row = BeginRow(SentenceCase(pszLabel), s_aszHelp[lId], SettingRowHeight(), SettingFontSize(), true);
    const int32 lFirst = bKeyboard ? CAPTURE_KEY_PRIMARY : CAPTURE_GAMEPAD;
    const int32 lLast = bStick ? CAPTURE_KEY_ALTERNATE : CAPTURE_GAMEPAD;
    if (Row.bFocused) {
        if (s_Input.bLeft && nav.lBindingCell > lFirst)
            nav.lBindingCell--;
        if (s_Input.bRight && nav.lBindingCell < lLast)
            nav.lBindingCell++;
        nav.lBindingCell = SDL_clamp(nav.lBindingCell, lFirst, lLast);
    }
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    const float fValueRight = ValueRight(Row);
    const float fCentreY = (Row.Min.y + Row.Max.y) * 0.5f;
    const float fMouseX = ImGui::GetIO().MousePos.x;
    int32 lClickedCell = -1;
    for (int32 i = lFirst; i <= lLast; i++) {
        const float fCellRight = BindingCellRight(fValueRight, i);
        const float fCellLeft = fCellRight - BindingCellWidth() + Scaled(10.0f);
        if (Row.bClicked && fMouseX >= fCellLeft && fMouseX <= fCellRight + Scaled(8.0f))
            lClickedCell = i;
        const bool bWaiting = s_Launcher.lCaptureAction == lId && s_Launcher.lCaptureSlot == i;
        const char *pszText = bWaiting ? "PRESS..." : (i == CAPTURE_GAMEPAD ? GamepadText(lPad) : ppszKeys[i]);
        const bool bEmpty = !pszText && !bWaiting;
        if (!pszText)
            pszText = "";
        else if (!bWaiting && i != CAPTURE_GAMEPAD)
            pszText = Upper(pszText);
        const bool bChosen = Row.bFocused && nav.lBindingCell == i;
        ImU32 lColor = Row.bFocused ? COLOR_ON_RED : COLOR_TEXT;
        ImU32 lOutline = Row.bFocused ? IM_COL32(255, 255, 255, 210) : COLOR_MUTED;
        if (bEmpty && !bChosen) {
            lColor = Row.bFocused ? IM_COL32(255, 255, 255, 130) : COLOR_DISABLED;
            lOutline = lColor;
        }
        if (bEmpty && i == CAPTURE_KEY_PRIMARY && pszPcMouse && !bChosen) {
            const ImVec2 HintSize = TextSize(BodyFont(), MenuSize(13.5f, 20.0f), pszPcMouse);
            TextAt(pDraw, BodyFont(), MenuSize(13.5f, 20.0f), ImVec2(fCellRight - Scaled(64.0f) - HintSize.x * 0.5f, fCentreY - HintSize.y * 0.5f),
                Row.bFocused ? IM_COL32(255, 255, 255, 190) : COLOR_MUTED, pszPcMouse);
            continue;
        }
        BindingCap(pDraw, fCellRight - Scaled(64.0f), fCentreY, pszText, lColor, lOutline, bEmpty, Row.bFocused, bWaiting || bChosen);
    }
    if (lClickedCell >= 0)
        nav.lBindingCell = lClickedCell;
    if (lClickedCell >= 0 || (Row.bFocused && s_Input.bAccept)) {
        s_Launcher.captureDeadline = SDL_GetTicks() + 5000;
        s_Launcher.lCaptureAction = lId;
        s_Launcher.lCaptureSlot = nav.lBindingCell;
    }
    if (Row.bFocused) {
        s_Page.bFocusChanges = true;
        s_Page.bFocusClears = true;
    }
    return Row.bFocused && s_Input.bClear ? nav.lBindingCell : -1;
}

// One of the game's controls.
static void BindingRow(int32 lAction)
{
    SSettingsSDL &S = Settings();
    const bool bStick = SettingsActionIsStick(lAction);
    int32 &padBinding = S.aGamepad[InputPadBindingSlot(lAction)];
    const char *apszKeys[SETTINGS_KEYS_PER_ACTION] = { KeyText(S.aKeys[lAction][0]), KeyText(S.aKeys[lAction][1]) };
    const int32 lCleared = BindingRowCells(lAction, s_apszActionNames[lAction], 0, apszKeys, padBinding, bStick,
        InputHasMouse() ? s_apszPcMouse[lAction] : nullptr);
    if (lCleared == CAPTURE_GAMEPAD)
        padBinding = GAMEPAD_BIND_NONE;
    else if (lCleared >= 0)
        S.aKeys[lAction][lCleared] = SDL_SCANCODE_UNKNOWN;
}

// One of a mod's actions ("bindings" in mod.json, obm.input.binding_down).
static void ModBindingRow(int32 lMod, int32 lBinding)
{
    const SModBindingDef *pDef = ModManagerBindingGet(lMod, lBinding);
    if (!pDef)
        return;
    const char *apszKeys[SETTINGS_KEYS_PER_ACTION] = { KeyText(pDef->aKeys[0]), KeyText(pDef->aKeys[1]) };
    const int32 lCleared = BindingRowCells(ModBindingId(lMod, lBinding), pDef->szLabel, pDef->szHelp, apszKeys, pDef->lPad, false, 0);
    if (lCleared == CAPTURE_GAMEPAD)
        ModManagerBindingSetPad(lMod, lBinding, GAMEPAD_BIND_NONE);
    else if (lCleared >= 0)
        ModManagerBindingSetKey(lMod, lBinding, lCleared, SDL_SCANCODE_UNKNOWN);
}

// The modern keyboard and mouse layout's actions (EModernKbmAction): their
// labels and what each does, tapped and held.
static const struct {
    const char *pszLabel;
    const char *pszHelp;
} s_aKbmActionText[KBM_ACTION_COUNT] = {
    { "Fire", "Fires; in the inventory, takes the chosen item." },
    { "Aim / throw", "Held: aim over the shoulder, or ready a throw. Backs out of the inventory and lists." },
    { "Holster", "Holsters the weapon. With Aim held, throws a gun." },
    { "Interact", "Tap: interact or pick up. Hold: choose from the list. Takes the chosen item." },
    { "Melee / place", "Tap: melee. Hold: place or retrieve." },
    { "Back / drag", "Tap: pick up, back out or let go. Hold: drag a body, or choose what to pick up." },
    { "Reload / disguise", "Tap: reload. Hold: take a disguise." },
    { "Drop", "Drops the item in hand." },
    { "Crouch", "Toggles the crouch. Held on a ladder or drainpipe, jumps down." },
    { "Instinct", "Hold for Instinct." },
    { "Inventory", "Opens the inventory." },
};

// What a modern keyboard and mouse binding is, as its cell names it; null for none.
static const char *KbmBindText(int32 lBind)
{
    static const char *const s_apszMouse[] = { 0, "Left click", "Middle click", "Right click", "Mouse 4", "Mouse 5" };
    if (KbmBindIsKey(lBind))
        return KeyText(static_cast<SDL_Scancode>(lBind));
    if (KbmBindMouseButton(lBind))
        return s_apszMouse[KbmBindMouseButton(lBind)];
    if (lBind == KBM_BIND_WHEEL_UP)
        return "Wheel up";
    if (lBind == KBM_BIND_WHEEL_DOWN)
        return "Wheel down";
    return 0;
}

// One of the modern keyboard and mouse layout's actions: two cells, each a key,
// a mouse button or a wheel direction.
static void KbmBindingRow(int32 lAction)
{
    SSettingsSDL &S = Settings();
    static char s_aszHelp[KBM_ACTION_COUNT][200];
    SDL_snprintf(s_aszHelp[lAction], sizeof(s_aszHelp[lAction]), "%s Takes a key, a mouse button or the wheel.", s_aKbmActionText[lAction].pszHelp);
    const char *apszBinds[SETTINGS_KEYS_PER_ACTION] = { KbmBindText(S.aKbmBinds[lAction][0]), KbmBindText(S.aKbmBinds[lAction][1]) };
    const int32 lCleared =
        BindingRowCells(BINDING_KBM_FIRST + lAction, s_aKbmActionText[lAction].pszLabel, s_aszHelp[lAction], apszBinds, GAMEPAD_BIND_NONE, true, 0);
    if (lCleared >= 0)
        S.aKbmBinds[lAction][lCleared] = KBM_BIND_NONE;
}

// The layouts (openblood.reprisal_aim's "modern" and "modern_kbm") are set by
// the Buttons tab's Reset to defaults.
void DrawControlsTab()
{
    SSettingsSDL &S = Settings();
    const char *pszPad = s_Launcher.activePad ? SDL_GetGamepadNameForID(s_Launcher.activePad) : 0;
    InfoRow("Controller", pszPad ? Upper(pszPad) : "NOT CONNECTED");
    if (InputHasMouse()) {
        FloatRow("Mouse sensitivity", "How far the camera turns for the mouse's movement. The tick marks the default. Also the game's Controls menu sensitivity while using the mouse.", &S.fMouseSensitivity, 0.1f, 5.0f, 0.1f,
            "%.1f", 1.0f);
        ToggleRow("Invert mouse horizontal", "Moving the mouse left looks right.", &S.bInvertMouseX);
        ToggleRow("Invert mouse vertical", "Moving the mouse up looks down. Also the game's Controls menu invert option while using the mouse.", &S.bInvertMouseY);
    }
    FloatRow("Stick look sensitivity", "How fast the right stick turns the camera. The tick marks the default. Also the game's Controls menu sensitivity while using a controller.",
        &S.fStickLookSensitivity, 0.25f, 4.0f, 0.25f, "%.2f", 2.0f);
    FloatRow("Stick dead zone", "How far a stick moves before it counts. The tick marks the default.", &S.fDeadZone, 0.0f, 0.6f, 0.05f, "%.2f", 0.3f);
    ToggleRow("Invert stick horizontal", "Pushing the right stick left looks right.", &S.bInvertLookX);
    ToggleRow("Invert stick vertical", "Pushing the right stick up looks down. Also the game's Controls menu invert option while using a controller.", &S.bInvertLookY);
    ChoiceRow("Button prompts", "Show keys or controller buttons in prompts. Automatic follows the device used last.", &S.lPrompts, PROMPTS_COUNT,
        s_apszPrompts);
    ChoiceRow("Button icons", "The prompts shown with a controller. Automatic follows the pad.", &S.lButtonIcons, BUTTON_ICONS_COUNT,
        s_apszButtonIcons);
    if (TouchControlsSupported()) {
        ChoiceRow("Touch controls", "On-screen touch controls. Automatic shows them when no controller is connected.",
            &S.lTouchControls, TOUCH_CONTROLS_COUNT, s_apszTouchControls);
        FloatRow("Touch opacity", "Transparency of the on-screen touch controls. The tick marks the default.", &S.fTouchOpacity, 0.2f, 1.0f, 0.05f,
            "%.2f", 0.72f);
        FloatRow("Touch button size", "Scale of the on-screen buttons and movement stick. The tick marks the default.", &S.fTouchScale, 0.7f, 1.4f, 0.05f,
            "%.2f", 1.0f);
        FloatRow("Touch look sensitivity", "Adjust the speed of touch aiming. Also the game's Controls menu sensitivity while using touch.", &S.fTouchLookSensitivity,
            0.25f, 3.0f, 0.05f, "%.2f", 1.0f);
        ToggleRow("Left-handed layout", "Move with the right thumb and aim with the left.", &S.bTouchLeftHanded);
        ToggleRow("Virtual look stick",
            "Hold your thumb away from its starting point to keep turning. With the Reprisal HUD, Reprisal's fixed camera stick (Joystick-Style) replaces the trackpad.",
            &S.bTouchStickLook);
        if (ActionRow("Edit touch layout", "Drag a button to move it, then select Done.", "EDIT"))
            nav.editingTouchLayout = true;
        // Switching presets stores the active layout and loads the chosen one.
        const char *presets[TOUCH_PRESET_MAX];
        const int32 presetCount = SDL_clamp(S.lTouchPresetCount, 1, static_cast<int32>(TOUCH_PRESET_MAX));
        for (int32 i = 0; i < presetCount; ++i)
            presets[i] = i ? S.touchPresets[i].szName : "Default";
        int32 preset = S.lTouchPreset;
        if (ChoiceRow("Touch layout preset", "The saved layout in use. Add or delete presets in the layout editor.", &preset, presetCount,
                presets))
            SettingsSelectTouchPreset(&S, preset);
        static int32 layoutButton;
        static const char *const buttons[TOUCH_BTN_LAYOUT_LAST + 1] = {
            "Fire", "Extra fire", "Action", "Pick up", "Holster", "Inventory", "Reload", "Drop", "Throw", "Sneak",
            "Instinct", "Camera", "Zoom in", "Zoom out", "Map", "Briefing", "Pause", "Disguise", "Place / retrieve"
        };
        ChoiceRow("Position button", "Select the gameplay control to reposition.", &layoutButton, SDL_arraysize(buttons), buttons);
        FloatRow("Horizontal offset", "Move this button across the safe screen area.", &S.touchOffset[layoutButton][0], -1, 1, 0.02f, "%.2f", 0);
        FloatRow("Vertical offset", "Move this button up or down.", &S.touchOffset[layoutButton][1], -1, 1, 0.02f, "%.2f", 0);
        FloatRow("Button scale", "Size of this button in the Reprisal HUD's layout.", &S.touchButtonScale[layoutButton],
            TOUCH_BUTTON_SCALE_MIN, TOUCH_BUTTON_SCALE_MAX, 0.1f, "%.1f", 1);
        FloatRow("Button opacity", "Opacity of this button in the Reprisal HUD's layout.", &S.touchButtonOpacity[layoutButton],
            TOUCH_BUTTON_OPACITY_MIN, TOUCH_BUTTON_OPACITY_MAX, 0.05f, "%.2f", 1);
        static const char *const vcpLayouts[TOUCH_VCP_LAYOUT_COUNT] = { "DEFAULT", "HIGHER" };
        ChoiceRow("Reprisal touch layout", "Reprisal's control scheme for touch: Higher raises the controls on tablets.",
            &S.lTouchVcpLayout, TOUCH_VCP_LAYOUT_COUNT, vcpLayouts);
        IntRow("Trackpad sensitivity", "How far the Reprisal layout's camera turns for a drag. The tick marks the default.",
            &S.lTouchTrackpadSensitivity, 0, TOUCH_TRACKPAD_LEVEL_MAX, 1, "%d", 0, TOUCH_TRACKPAD_LEVEL_DEFAULT);
        IntRow("Trackpad acceleration", "How much faster a quick drag turns the Reprisal layout's camera. The tick marks the default.",
            &S.lTouchTrackpadAcceleration, 0, TOUCH_TRACKPAD_LEVEL_MAX, 1, "%d", 0, TOUCH_TRACKPAD_LEVEL_DEFAULT);
        ToggleRow("Invert touch horizontal", "Dragging left on the touch screen looks right.", &S.bInvertTouchLookX);
        ToggleRow("Invert touch vertical", "Dragging up on the touch screen looks down. Also the game's Controls menu invert option while using touch.", &S.bInvertTouchLookY);
        ToggleRow("Floating move stick", "Center the movement stick wherever your movement thumb touches down.", &S.bTouchFloatingStick);
        ToggleRow("Left-side fire button", "Adds a second fire button above the movement stick for simultaneous aim and fire.",
            &S.bTouchLeftFire);
#if defined(SDL_PLATFORM_IOS) || defined(SDL_PLATFORM_ANDROID)
        ToggleRow("Touch haptics", "Tactile feedback when tapping buttons or scrolling the inventory wheel.", &S.bTouchHaptics);
#endif
    }
    // The bindings have their own reset, in Buttons.
    if (s_Page.bPageActive && s_Input.bReset)
        SettingsDefaultControlOptions(&S);
    DrawOtherModSettings("controls", 0, 0);
}

// The game's controls, then each mod's actions under the mod's name (the
// built-in mods' as well as the active installed ones').
void DrawButtonsTab()
{
    if (ActionRow("Reset to defaults", "Choose the modern or vanilla PC layouts, and put every key and button back to its default.", "CHOOSE"))
        OpenButtonsDefaultsChoice();
    if (s_Page.bPageActive && s_Input.bReset)
        OpenButtonsDefaultsChoice();
    // The modern keyboard and mouse layout's actions come before the game's keys.
    if (BuiltinModOption("openblood.reprisal_aim", "modern_kbm") && InputHasKeyboard()) {
        GroupLabel("MODERN KEYBOARD AND MOUSE");
        for (int32 i = 0; i != KBM_ACTION_COUNT; i++)
            KbmBindingRow(i);
        GroupLabel("GAME CONTROLS");
    }
    for (int32 i = 0; i != INPUT_ACTION_COUNT; i++) {
        if (!DISPLAY_FULLSCREEN_ONLY || i != INPUT_ACTION_FULLSCREEN)
            BindingRow(i);
    }
    const int32 lCount = SDL_min(ModManagerCount(), static_cast<int32>(MOD_MAX_COUNT));
    for (int32 i = 0; i < lCount; i++) {
        const SModInfo *pMod = ModManagerGet(i);
        if (!pMod || pMod->bError || pMod->lBindingCount == 0 || !(pMod->bBuiltin || pMod->bActive))
            continue;
        for (int32 b = 0; b < pMod->lBindingCount; b++)
            ModBindingRow(i, b);
    }
}

} // namespace LauncherUI
