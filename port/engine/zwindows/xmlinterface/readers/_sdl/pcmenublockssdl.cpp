// The PC version's menu entries in the port. The PS2 disc's menu XML still
// carries the PC blocks; ZGUIXMLReader2 skips them because it reads only
// <Platform PS2="True">. These helpers take the PC blocks that hold the
// keyboard configuration (an Options > Controls entry and its two windows, with
// the list's scroll graphics) and the profile menu's Exit Game, plus the one
// PC template they use, and add Exit Game to the main menu.
//
// Blocks are numbered in document order before parsing; the reader asks at
// each <Platform> start, which comes in the same order (comments excluded).

#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/drawing/old/_sdl/gpusdl.h"
#include <SDL3/SDL.h>

enum {
    PC_BLOCKS_MAX = 256,
    PC_BLOCK_NESTING_MAX = 32
};

// A PC block is taken when its text contains one of these.
static const char *const s_apszKeyboardBlockMarkers[] = {
    "Window=\"ButtonConfiguration\"",
    "Name=\"ButtonConfiguration\"",
    "Name=\"KbdButtonGraphicUp\"",
};

// Extra PC blocks taken when playing PC data (version=pc): Exit Game opening
// QuitGameMenu, Mouse Sensitivity slider, ControlsMenu's Accept/Cancel row
// (matched by SaveOptions="True" Cancel="True" so it does not match the
// 1024x768 / 640x480 top-level template block), and the premiss/postmiss/
// saveandc PC dialog/navigation blocks that share PS2 coordinates. The
// inventory bar's PC block places its left arrow for the PC and Xbox 360
// arrow art (X=-25); the PS2 block's X=-121 suits only the disc's. The
// tutorial hints' NEXT arrow sits 4 further right (27) for the PC font, which
// is wider than the disc's and ran into the arrow.
static const char *const s_apszPcDataBlockMarkers[] = {
    "Window=\"QuitGameMenu\"",
    "SaveOptions=\"True\" Cancel=\"True\"",
    "Type=\"CloseWindow\" Text=\"Buttons/Back\" Y=\"147\" X=\"15\"",
    "Type=\"StartMission\" Text=\"Buttons/Start\" Y=\"247\" X=\"335\"",
    "<Template Name=\"UDD_Options\">",
    "Window=\"LevelPerformance2\" Alignment=\"Right\"",
    "Window=\"MissionBreakdown\" Alignment=\"Right\"",
    "Type=\"ZBribesNavigator\" Alignment=\"Right\"",
    "Window=\"SC_SaveProfileMenu\" Template=\"SaveLoadButtonTop\"",
    "Window=\"SaveGameCheckMenu\" LimitSaveDialog=\"LimitSaveDialog\"",
    "Name=\"InventoryRightArrow*\" MirrorY=\"True\" X=\"-25\"",
    "Name=\"NextButton\" Name=\"RightArrow\" Priority=\"10\" X=\"27\"",
    "<Template Name=\"BreakDownR\"",
};

// PS2-only blocks skipped when playing PC data (version=pc): Extras (Urban Chaos
// demo), Adjust Screen, Vibration / AutoAim / Controller Layout, Turn Speed,
// ControlsMenu's PS2 Legend4, the inventory bar's and the NEXT arrow's PS2
// blocks, and the PS2 text-only / non-clickable blocks replaced above in
// premiss/postmiss/saveandc.
static const char *const s_apszPcDataSkipPs2Markers[] = {
    "Window=\"ExtrasMenu\"",
    "Window=\"AdjustScreenMenu\"",
    "Option=\"Vibration\"",
    "Text=\"Options/TurnSpeed\"",
    "Template=\"Legend4\"",
    "Type=\"TextBlock\" Text=\"Buttons/Back2\" Y=\"147\" X=\"15\"",
    "Type=\"StartMission\" Text=\"Buttons/Start\" Y=\"247\" X=\"335\"",
    "<Template Name=\"UDD_Options\">",
    "Window=\"LevelPerformance2\" Link=\"False\"",
    "Window=\"MissionBreakdown\" Link=\"False\"",
    "Type=\"ZBribesNavigator\" Link=\"False\"",
    "Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"243\" X=\"10\"",
    "Window=\"SaveConfirmationMenu\" Template=\"SaveLoadButtonTop\"",
    "Window=\"SaveConfirmationMenu\" LimitSaveDialog=\"LimitSaveDialog\"",
    "Name=\"InventoryRightArrow*\" MirrorY=\"True\" X=\"-121\"",
    "Name=\"NextButton\" Name=\"RightArrow\" Priority=\"10\" X=\"23\"",
    "<Template Name=\"BreakDownR\"",
};

// With the menus at the PC version's pixel size (GpuOriginalUiScale), the blocks
// that lay out its windows: a PC block with one of these is taken and a PS2
// block skipped. The front end's windows are 1024 x 768 there, the pause menu's
// 640 x 480 and the end of a mission's 800 x 600. Its texts in the pause menu's
// dialogs wrap at those.
static const char *const s_apszPcLayoutMarkers[] = {
    "<Template Name=\"Window\"",
    "<Template Name=\"SaveLoadWindow\"",
    "<Template Name=\"SoundSlider\"",
    "<Template Name=\"DifficultySelectWindow\"",
    "<Template Name=\"LevelList\"",
    "Text=\"Dialog/RestartConfirmationSaveGameLoss\"",
    "Text=\"Dialog/QuitGameConfirmation\"",
    "Text=\"Dialog/QuitGameConfirmationDie\"",
    "Text=\"Dialog/AreYouSureSaveGameLoss\"",
};

// PC templates the taken blocks use, defined in the PC block of templates
// (most of which would replace the PS2 window layouts).
static const char *const s_apszTemplates[] = {
    "ButtonConfigurationLegend",
    // The press-new-button dialog's frame and background (ButtonConfigurationDialog);
    // without it the dialog drew nothing.
    "ButtonDialog",
};

// PC button graphics the port's PC mouse (pc_mouse) uses, defined in PC blocks:
// the weapon selector's detail buttons (the eye beside each weapon,
// pcmouseoverridesdl.cpp), from premiss.xml.
static const char *const s_apszButtonGraphics[] = {
    "ButtonGraphicUpgrade",
};

// The main menu's last entry, and the entry the PC main menu has after it.
static const char s_szMainMenuAnchor[] = "Text=\"ExitProfile\"";
static const char s_szExitGame[] = "\n\t\t<GuiElement Type=\"QuitGame\" Text=\"ExitGame\" Template=\"LeftPosX\" />";

// The Xbox 360's main menu has its lines 44 of 720 apart, 22 of the units here
// (PortPcMenuCameraScale). The font is 17 to 18 high, so the window needs a gap
// of 5 for that; the template's is 3. Touch keeps the entries further apart.
static const char s_szMainMenuWindow[] = "<Window Name=\"MainMenu\"";
static const char s_szSpacedMainMenuWindow[] = "<Window Name=\"MainMenu\" LineSpace=\"5\"";
static const char s_szTouchMainMenuWindow[] = "<Window Name=\"MainMenu\" LineSpace=\"10\"";

// The Xbox 360's places for the front end, in the PS2 windows. Its page is
// 1280 x 720 and its fonts twice the size, so a menu unit here is two of its
// pixels about the centre of the 512 x 448 page: x / 2 - 64 and y / 2 + 44.
// The PS2's profile manager sits 32 higher, which put its title at the top edge
// of a wide screen with the menus at the Xbox 360's size.
struct SMenuEdit {
    const char *pszFind; // up to the end of its tag
    const char *pszReplace;
};

static const SMenuEdit s_aXenonMainMenuEdits[] = {
    { "<Template Name=\"LeftPosX\" X=\"198\"", "<Template Name=\"LeftPosX\" X=\"191\" Alignment=\"Right\" />" },
    { "<Template Name=\"RightPosX\" X=\"207\"", "<Template Name=\"RightPosX\" X=\"201\" />" },
    { "<Template Name=\"BottomLeftPos\" Y=\"362\"", "<Template Name=\"BottomLeftPos\" Y=\"368\" Template=\"LeftPosX\" />" },
    { "<Template Name=\"BottomRightPos\" Y=\"362\"", "<Template Name=\"BottomRightPos\" Y=\"368\" Template=\"RightPosX\" />" },
    { "<Template Name=\"TopPos\" Type=\"TextBlock\" Text=\"\" Y=\"110\"", "<Template Name=\"TopPos\" Type=\"TextBlock\" Text=\"\" Y=\"92\" />" },
    { "<Template Name=\"HeaderElement\" Type=\"Header\" Font=\"Header\" Template=\"LeftPosX\" Y=\"100\"",
        "<Template Name=\"HeaderElement\" Type=\"Header\" Font=\"Header\" Template=\"LeftPosX\" Y=\"92\" />" },
};

// The profile manager's panel, in the front end and after a mission.
static const SMenuEdit s_aXenonSaveLoadEdits[] = {
    { "<Template Name=\"SaveLoadBackground\" Type=\"Frame\"",
        "<Template Name=\"SaveLoadBackground\" Type=\"Frame\" Frame=\"SaveLoadBackground\" W=\"360\" H=\"240\" X=\"76\" Y=\"92\" />" },
    { "<Template Name=\"SaveLoadLeftPos\" X=\"90\"", "<Template Name=\"SaveLoadLeftPos\" X=\"91\" />" },
    { "<GuiElement Type=\"ProfileName\" Font=\"Menu\" X=\"430\" Y=\"50\"",
        "<GuiElement Type=\"ProfileName\" Font=\"Menu\" X=\"431\" Y=\"84\" Alignment=\"Right\" />" },
    { "<GuiElement Type=\"TextBlock\" Text=\"\" Y=\"80\"", "<GuiElement Type=\"TextBlock\" Text=\"\" Y=\"112\" />" },
    { "<Template Name=\"SaveLoadTopLeftPos\" Template=\"SaveLoadLeftPos\" Y=\"110\"",
        "<Template Name=\"SaveLoadTopLeftPos\" Template=\"SaveLoadLeftPos\" Y=\"134\" />" },
    { "<Template Name=\"SaveLoadButtonTop\" Template=\"SaveLoadTopLeftPos\" Y=\"110\"",
        "<Template Name=\"SaveLoadButtonTop\" Template=\"SaveLoadTopLeftPos\" Y=\"134\" ColorSet=\"Profile\" />" },
    { "<Template Name=\"SaveLoadHeader\" Type=\"Header\" X=\"80\" Y=\"50\"",
        "<Template Name=\"SaveLoadHeader\" Type=\"Header\" X=\"79\" Y=\"84\" Font=\"Header\" />" },
    { "<Template Name=\"SaveLoadSubHeader\" X=\"98\" Y=\"77\"", "<Template Name=\"SaveLoadSubHeader\" X=\"99\" Y=\"109\" />" },
    // The dialogs over it, between the panel's title bar and its lower edge,
    // where the PS2's 250 would stand out at both.
    { "<Template Name=\"SaveLoadDialog\" X=\"0\" Y=\"0\" W=\"350\" H=\"250\"",
        "<Template Name=\"SaveLoadDialog\" X=\"0\" Y=\"0\" W=\"350\" H=\"208\" AlignV=\"Center\" AlignH=\"Center\" AlignMode=\"Border\" LineSpace=\"3\" Dialog=\"True\" Background=\"SaveLoadDialog\" Frame=\"True\"/>" },
    { "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"243\" X=\"10\"",
        "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"201\" X=\"10\" />" },
};

// The rows closer together in it, 36 of the Xbox 360's 720 apart; the PC's are 40.
static const SMenuEdit s_aXenonSaveLoadRows[] = {
    { "<Template Name=\"SaveLoadWindow\" Background=\"HitmanBackgroundFaded\"",
        "<Template Name=\"SaveLoadWindow\" Background=\"HitmanBackgroundFaded\" X=\"0\" Y=\"0\" W=\"512\" H=\"448\" AlignV=\"Center\" AlignH=\"Center\" AlignMode=\"Border\" LineSpace=\"1\" />" },
};

// The Xbox 360's pause menu and its windows: 720 x 480 of its pixels, where the
// PS2's are 400 x 300 of these units. Only with its disc.
static const SMenuEdit s_aXenonIngameEdits[] = {
    { "<Template Name=\"LeftPosX\" X=\"15\"", "<Template Name=\"LeftPosX\" X=\"12\" />" },
    { "<Template Name=\"RightPosX\" X=\"385\"", "<Template Name=\"RightPosX\" X=\"350\" />" },
    { "<Template Name=\"BottomLeftPos\" Y=\"293\"", "<Template Name=\"BottomLeftPos\" Y=\"232\" Template=\"LeftPosX\" />" },
    { "<Template Name=\"BottomRightPos\" Y=\"293\"", "<Template Name=\"BottomRightPos\" Y=\"232\" Template=\"RightPosX\" Alignment=\"Right\" />" },
    { "<Template Name=\"Window\" Background=\"IngameBackground\"",
        "<Template Name=\"Window\" Background=\"IngameBackground\" Frame=\"True\" X=\"0\" Y=\"0\" W=\"360\" H=\"240\" AlignV=\"Center\" AlignH=\"Center\" AlignMode=\"Border\" LineSpace=\"2\" />" },
    { "<Template Name=\"HeaderElement\" Type=\"Header\" Font=\"Header\" X=\"25\" Y=\"18\"",
        "<Template Name=\"HeaderElement\" Type=\"Header\" Font=\"Header\" X=\"22\" Y=\"19\" ColorSet=\"IngameColorSet\" />" },
    { "<Template Name=\"MoveCursor\" Type=\"TextBlock\" Text=\"\" Y=\"23\"", "<Template Name=\"MoveCursor\" Type=\"TextBlock\" Text=\"\" Y=\"25\" />" },
    { "<Template Name=\"SaveLoadDialog\" X=\"0\" Y=\"0\" W=\"350\" H=\"250\"",
        "<Template Name=\"SaveLoadDialog\" X=\"0\" Y=\"0\" W=\"350\" H=\"190\" AlignV=\"Center\" AlignH=\"Center\" AlignMode=\"Border\" LineSpace=\"3\" Dialog=\"True\" Background=\"SaveLoadDialog\" Frame=\"True\"/>" },
    { "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"243\" X=\"10\"",
        "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"183\" X=\"10\" />" },
};

// The saves used, near the bottom of the Xbox 360's 480-line window: its place is
// in no platform's block. The PC's and the PS2's are beside the title.
static const char s_szXenonSaveCount[] = "Template=\"RightPosX\" Alignment=\"Right\" Y=\"415\"";
static const char s_szXenonSaveCountRows[] = "Template=\"RightPosX\" Alignment=\"Right\" Y=\"207\"";
static const char s_szXenonSaveCountTouch[] = "Template=\"RightPosX\" Alignment=\"Right\" Y=\"259\"";

// The keyboard configuration in them, a PC window of 13 rows, keeps the PS2's
// size and places.
static const char s_szKeyWindow[] = "<Window Name=\"ButtonConfiguration\" Template=\"Window\">";
static const char s_szKeyWindowTall[] = "<Window Name=\"ButtonConfiguration\" Template=\"Window\" W=\"400\" H=\"300\">";
static const char s_szKeyWindowLegend[] = "<GuiElement Template=\"ButtonConfigurationLegend\" />";
static const char s_szKeyWindowTallLegend[] =
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"15\" Y=\"293\" />"
    "<GuiElement Type=\"Cancel\" Text=\"Buttons/DiscardChanges\" Font=\"Menu\" X=\"385\" Y=\"293\" Alignment=\"Right\" />"
    "<GuiElement Type=\"DefaultButton\" Text=\"Buttons/Default\" Font=\"Menu\" />"
    "</Navigation>";

// The profile manager's legends: the Xbox 360's Select alone (shown with a
// controller, ZPadLegend), and Select with Back.
static const char s_szXenonFrontendSaveLoadLegends[] =
    "<Template Name=\"SaveLoadLegend\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"378\" X=\"91\" />"
    "</Template>"
    "<Template Name=\"SaveLoadLegend2\">"
    "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"378\" X=\"91\" />"
    "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Back\" Font=\"Menu\" Y=\"378\" Alignment=\"Right\" X=\"421\" />"
    "</Template>";

// In frontend.xml the PC's CheckBoxOffset (X="23" Y="-16") is sized for the
// 1024x768 template (ToggleOption OptionOffset="25"). In the 512x448 template
// (OptionOffset="9", LeftPosX=198, RightPosX=207), X="12" Y="-14" aligns the
// checkbox right beside the label.
static const char s_szPcCheckBoxOffset[] = "<Template Name=\"CheckBoxOffset\" X=\"23\" Y=\"-16\" />";
static const char s_szPortCheckBoxOffset[] = "<Template Name=\"CheckBoxOffset\" X=\"12\" Y=\"-14\" />";

// PC clickable Legend..Legend6 templates spliced into the <Platform PS2="True">
// block (after BottomLeftPos/BottomRightPos are defined for 512x448 / 400x300).
// The PC's Legend3 (the main menu's and the failed mission's) is empty; the
// Xbox 360's Select stands there while the prompts are a controller's.
static const char s_szPcFrontendLegends[] =
    "<Template Name=\"Legend\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "</Template>"
    "<Template Name=\"Legend2\">"
    "<GuiElement Template=\"Legend\" />"
    "</Template>"
    "<Template Name=\"Legend3\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "</Template>"
    "<Template Name=\"Legend4\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindowOptions\" SaveOptions=\"True\" Text=\"Buttons/Accept\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "<GuiElement Type=\"CloseWindow\" Cancel=\"True\" Text=\"Buttons/Cancel2\" Template=\"BottomRightPos\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"Legend5\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindowOptions\" SaveOptions=\"True\" Text=\"Buttons/Accept\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "<GuiElement Type=\"CloseWindow\" Cancel=\"True\" Text=\"Buttons/Cancel2\" Template=\"BottomRightPos\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"Legend6\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindowOptions\" SaveOptions=\"True\" Text=\"Buttons/Accept\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "<GuiElement Type=\"CloseWindow\" Cancel=\"True\" Text=\"Buttons/Cancel2\" Template=\"BottomRightPos\" />"
    "</Navigation>"
    "</Template>";

static const char s_szPcIngameLegends[] =
    "<Template Name=\"Legend\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" Template=\"BottomLeftPos\" ColorSet=\"IngameColorSet\" />"
    "</Template>"
    "<Template Name=\"Legend2\">"
    "<GuiElement Template=\"Legend\" />"
    "</Template>"
    "<Template Name=\"Legend3\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "</Template>"
    "<Template Name=\"Legend4\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindowOptions\" SaveOptions=\"True\" Text=\"Buttons/Accept\" Font=\"Menu\" Template=\"BottomLeftPos\" ColorSet=\"IngameColorSet\" />"
    "<GuiElement Type=\"CloseWindow\" Cancel=\"True\" Text=\"Buttons/Cancel2\" Template=\"BottomRightPos\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"Legend5\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindowOptions\" SaveOptions=\"True\" Text=\"Buttons/Accept\" Font=\"Menu\" Template=\"BottomLeftPos\" ColorSet=\"IngameColorSet\" />"
    "<GuiElement Type=\"CloseWindow\" Cancel=\"True\" Text=\"Buttons/Cancel2\" Template=\"BottomRightPos\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"Legend6\">"
    "<GuiElement Template=\"Legend\" />"
    "</Template>";

// PC clickable legends for briefing.xml (512x448 PS2 coordinates: Y="401").
static const char s_szPcBriefingLegends[] =
    "<Template Name=\"Legend1\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"98\" Y=\"401\" />"
    "<GuiElement Text=\"BriefingMoney\" X=\"216\" Y=\"401\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />"
    "</Template>"
    "<Template Name=\"Legend2\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"98\" Y=\"401\" />"
    "<GuiElement Text=\"BriefingMoney\" X=\"216\" Y=\"401\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />"
    "</Template>"
    "<Template Name=\"Legend3\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Text=\"BriefingMoney\" X=\"216\" Y=\"401\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />"
    "<GuiElement Type=\"OpenWindow\" Text=\"Buttons/WeaponSelection\" Window=\"WeaponSelectMenu\" Alignment=\"Right\" X=\"460\" Y=\"401\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"Legend4\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"98\" Y=\"401\" />"
    "<GuiElement Text=\"BriefingMoney\" X=\"216\" Y=\"401\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />"
    "<GuiElement Type=\"OpenWindow\" Text=\"Buttons/WeaponSelection\" Window=\"WeaponSelectMenu\" Alignment=\"Right\" X=\"460\" Y=\"401\" />"
    "</Template>";

// PC-style TrainingLegend for briefing.xml (512x448 PS2 coordinates: Y="233").
// PS2 gives both TrainingPrev and TrainingNext ReceiveAllInput="True", which on
// keyboard/mouse causes both to receive eZW_SELECT on every click/Enter and
// cancel each other out (--idx then ++idx). Linking only Prev and Next in a
// horizontal navigation row lets mouse clicks and Enter activate the focused
// button while controller Left/Right still steps in both directions.
static const char s_szPcTrainingLegend[] =
    "<Template Name=\"TrainingLegend\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"25\" Y=\"233\" TakeFocus=\"False\" Link=\"False\" />"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"TrainingPrev\" Text=\"Buttons/Prev\" ButtonGraphic=\"PrevButton\" Alignment=\"Right\" X=\"320\" Y=\"233\" TakeFocus=\"False\" />"
    "<GuiElement Type=\"TrainingNext\" Text=\"Buttons/NextRight\" ButtonGraphic=\"NextButton\" Alignment=\"Left\" X=\"400\" Y=\"233\" />"
    "</Navigation>"
    "</Template>";

// PC clickable WeaponSelectMenu right-hand legend (512x448 PS2 coordinates).
static const char s_szPcPremissWsLegend[] =
    "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Y=\"360\" Template=\"WSLegend\" />"
    "<GuiElement Text=\"Buttons/Upgrade\" Type=\"OpenWindow\" Name=\"Upgrade\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Window=\"CustomWeaponMenu\" Y=\"380\" Template=\"WSLegend\" />"
    "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Name=\"StartMission\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Template=\"WSLegend\" Scene=\"NextScene\" />";

// The PC block's weapon list, and the same with the pad's details button.
static const char s_szPcWeaponSelector[] = "X=\"41\" Y=\"90\" ColorSet=\"Green\" ButtonGraphic=\"WeaponIcon\"";
static const char s_szPortWeaponSelector[] = "X=\"41\" Y=\"90\" ActivateDetails=\"Circle\" ColorSet=\"Green\" ButtonGraphic=\"WeaponIcon\"";

// The training hints' panel, centred as the Xbox 360 has it (XENON Y="120" of
// 720, its text at X="30" with Width="800").
static const char s_szXenonTrainingWindow[] =
    "<Window Name=\"TrainingBriefing\" Background=\"StandardDialog\" Frame=\"True\" X=\"0\" Y=\"104\" W=\"460\" H=\"240\" LineSpace=\"3\" AlignV=\"Top\" AlignH=\"Center\" AlignMode=\"Border\" >";
static const SMenuEdit s_aXenonTrainingEdits[] = {
    { "<GuiElement Type=\"TrainingInfo\"", "<GuiElement Type=\"TrainingInfo\" X=\"15\" Y=\"39\" Width=\"400\" Alignment=\"Left\" Font=\"Text\" Link=\"False\" />" },
};

static const char s_szPcPremissDetailsLegend[] =
    "<Template Name=\"WeaponDetailsLegend\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" X=\"65\" Template=\"LegendPosY\" />"
    "<GuiElement Text=\"Buttons/Reset\" Type=\"ResetWeaponDetails\" X=\"457\" Template=\"LegendPosY\" Alignment=\"Right\" />"
    "</Navigation>"
    "</Template>";

static const char s_szPcPremissCustomWeaponLegend[] =
    "<Template Name=\"CustomWeaponLegend\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" X=\"65\" Template=\"LegendPosY\" />"
    "<GuiElement Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Text=\"Buttons/StartMissionPC\" Scene=\"NextScene\" X=\"457\" Template=\"LegendPosY\" Alignment=\"Right\" />"
    "</Navigation>"
    "</Template>";

static const char s_szPcPremissUpgradeLegends[] =
    "<Template Name=\"UpgradeLegend\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" X=\"65\" Y=\"414\" />"
    "<GuiElement Text=\"Buttons/Discard2\" Cancel=\"True\" Type=\"CloseWindow\" X=\"256\" Y=\"414\" Alignment=\"Center\" />"
    "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Scene=\"NextScene\" X=\"457\" Y=\"414\" Alignment=\"Right\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"CustomUpgradeLegend\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" X=\"65\" Template=\"LegendPosY\" />"
    "<GuiElement Text=\"Buttons/Discard2\" Cancel=\"True\" Type=\"CloseWindow\" X=\"182\" Template=\"LegendPosY\" Alignment=\"Center\" />"
    "<GuiElement Text=\"Buttons/Details\" Type=\"OpenWindow\" Window=\"WeaponDetailsMenu\" X=\"290\" Template=\"LegendPosY\" Alignment=\"Center\" />"
    "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Scene=\"NextScene\" X=\"457\" Template=\"LegendPosY\" Alignment=\"Right\" />"
    "</Navigation>"
    "</Template>"
    "<Template Name=\"ItemUpgradeLegend\">"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" X=\"65\" Template=\"LegendPosY\" />"
    "<GuiElement Text=\"Buttons/Discard2\" Cancel=\"True\" Type=\"CloseWindow\" X=\"256\" Template=\"LegendPosY\" Alignment=\"Center\" />"
    "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Scene=\"NextScene\" X=\"457\" Template=\"LegendPosY\" Alignment=\"Right\" />"
    "</Navigation>"
    "</Template>";

// PC clickable MissionBreakdown footer (without dead GameSpy UploadScores).
static const char s_szPcPostmissBreakdownFooter[] =
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"LevelStats/LS_BACK\" X=\"140\" Y=\"420\" TakeFocus=\"False\" />"
    "<GuiElement Type=\"LevelCompletedBeforeLoadNextScene\" Text=\"LevelStats/LS_CONTINUE\" Window=\"Bribes\" X=\"500\" Y=\"420\" Alignment=\"Right\" />"
    "</Navigation>";

// PC clickable legends for saveandc.xml (512x448 PS2 coordinates).
static const char s_szPcSaveAndCLegends[] =
    "<Template Name=\"SaveLoadDialogLegend\" />"
    "<Template Name=\"SaveLoadLegend\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"378\" X=\"91\" />"
    "</Template>"
    "<Template Name=\"SaveLoadLegend2\">"
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" Y=\"378\" X=\"91\" />"
    "</Template>";

// PC-style EnterProfileNameMenu using ZEnterProfileName (ZGUIEdit inline text
// input with blinking cursor) and ZCreateProfile in 512x448 SaveLoadWindow
// coordinates, paired with EnterProfileNamePadMenu (on-screen virtual keyboard)
// so MenuTextInputFrame() can switch dynamically between keyboard/mouse and
// controller/touch input. Back and Create Profile sit in the frame's bottom bar
// as on the PC: its block puts them at (240, 623) and (782, 623) right-aligned,
// 8 in from the left and 10 in from the right of its frame (232 to 792, bottom
// 630); the frame here (s_aXenonSaveLoadEdits) is 76 to 436 with its bottom at 332.
static const char s_szPcEnterProfileNameMenu[] =
    "<Window Name=\"EnterProfileNameMenu\" Background=\"HitmanBackgroundFaded\" Template=\"SaveLoadWindow\" Navigation=\"Vertical\">"
    "<GuiElement Template=\"SaveLoadBackground\" />"
    "<GuiElement Template=\"SaveLoadHeader\" Text=\"Headers/ProfileManager\" />"
    "<GuiElement Type=\"TextBlock\" Text=\"Headers/CreateNewProfileMenu\" Template=\"SaveLoadSubHeader\" />"
    "<GuiElement Template=\"SaveLoadTop\" />"
    "<GuiElement Type=\"EnterProfileName\" InfoText=\"SaveLoad/EnterProfileName\" Cursor=\"OnlineKeyboardCursor00\" ColorSet=\"Profile\" Template=\"SaveLoadButtonTop\" CreateProfileMenu=\"CreateNewProfileCheckMenu\" EmptyProfileNameMenu=\"EmptyProfileNameMenu\" UseCharList=\"True\" TextLimit=\"20\" Name=\"EnterProfileName\" />"
    "<Navigation Navigation=\"Horizontal\">"
    "<GuiElement X=\"84\" Y=\"325\" Type=\"CloseWindow\" Text=\"Buttons/Back\" ColorSet=\"Profile\" />"
    "<GuiElement X=\"426\" Y=\"325\" Type=\"CreateProfile\" Text=\"CreateProfile\" Window=\"CreateNewProfileCheckMenu\" EmptyProfileNameMenu=\"EmptyProfileNameMenu\" Alignment=\"Right\" ColorSet=\"Profile\" />"
    "</Navigation>"
    "</Window>"
    "<Window Name=\"EnterProfileNamePadMenu\" Background=\"HitmanBackgroundFaded\" Template=\"Window\">"
    "<GuiElement Template=\"Top\" />"
    "<GuiElement X=\"96\" Template=\"SaveLoadHeader\" Text=\"Headers/EnterProfileName\" />"
    "<GuiElement Type=\"EnterProfileNameConsole\" EmptyProfileNameMenu=\"EmptyProfileNameMenu\" NextMenu=\"CreateNewProfileCheckMenu\" X=\"76\" Y=\"74\" />"
    "<GuiElement Template=\"SaveLoadLegend2\" />"
    "</Window>";

// The difficulty select's list with the PC block's spacing, in the PS2 window:
// the PC puts the list 75 below the header (HeaderElement Y 151, BrowserY 226)
// with 11 between rows (its Window template's LineSpace), where the PS2 has 30
// (Y 100, BrowserY 130) and 3. The PC fonts are as many units high as the PC's
// pixels, so the PC's numbers carry over, from the header's 92 here
// (s_aXenonMainMenuEdits). The text beside the list moves with it.
static const SMenuEdit s_aPcDifficultyEdits[] = {
    { "<Template Name=\"DifficultySelectWindow\"", "<Template Name=\"DifficultySelectWindow\" Template=\"Window\" BrowserY=\"167\" LineSpace=\"11\" />" },
    { "<Template Name=\"DifficultyInfo\"", "<Template Name=\"DifficultyInfo\" X=\"205\" Y=\"192\" Type=\"TextBlock\" Width=\"285\" LineSpace=\"-7\" />" },
};

// The same with the Xbox 360 disc, from its own block (BrowserY 141, text at
// 580, 280).
static const SMenuEdit s_aXenonDifficultyEdits[] = {
    { "<Template Name=\"DifficultySelectWindow\"", "<Template Name=\"DifficultySelectWindow\" Template=\"Window\" BrowserY=\"114\" LineSpace=\"5\" />" },
    { "<Template Name=\"DifficultyInfo\"", "<Template Name=\"DifficultyInfo\" X=\"226\" Y=\"184\" Type=\"TextBlock\" Width=\"285\" LineSpace=\"-7\" />" },
};

// With the PC's own windows (s_apszPcLayoutMarkers), the PS2 blocks' parts still
// shown in them: the PC's places for the copyright text, the difficulty's text
// (its own ends with the closed statistics upload) and the new profile's buttons.
// The on-screen keyboard, which the PC does not have, stays in the middle.
static const SMenuEdit s_aPcLayoutEdits[] = {
    { "<GuiElement Type=\"TextBlock\" Text=\"Frontend/Copyright\" X=\"81\"",
        "<GuiElement Type=\"TextBlock\" Text=\"Frontend/Copyright\" X=\"312\" Y=\"340\" Width=\"400\" LineSpace=\"-4\"/>" },
    { "<Template Name=\"DifficultyInfo\"", "<Template Name=\"DifficultyInfo\" X=\"480\" Y=\"280\" Type=\"TextBlock\" Width=\"330\" />" },
    { "<GuiElement X=\"84\" Y=\"325\"", "<GuiElement X=\"240\" Y=\"623\" Type=\"CloseWindow\" Text=\"Buttons/Back\" ColorSet=\"Profile\" />" },
    { "<GuiElement X=\"426\" Y=\"325\"",
        "<GuiElement X=\"782\" Y=\"623\" Type=\"CreateProfile\" Text=\"CreateProfile\" Window=\"CreateNewProfileCheckMenu\" EmptyProfileNameMenu=\"EmptyProfileNameMenu\" Alignment=\"Right\" ColorSet=\"Profile\" />" },
    { "<GuiElement X=\"96\" Template=\"SaveLoadHeader\" Text=\"Headers/EnterProfileName\"",
        "<GuiElement X=\"352\" Y=\"244\" Template=\"SaveLoadHeader\" Text=\"Headers/EnterProfileName\" />" },
    { "<GuiElement Type=\"EnterProfileNameConsole\"",
        "<GuiElement Type=\"EnterProfileNameConsole\" EmptyProfileNameMenu=\"EmptyProfileNameMenu\" NextMenu=\"CreateNewProfileCheckMenu\" X=\"332\" Y=\"234\" />" },
    { "<GuiElement Template=\"SaveLoadLegend2\"", "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"347\" Y=\"538\" />" },
};

// The PC blocks show no controller's Select; the port's legend (ZPadLegend) goes
// in the same bars.
static const char s_szPcLayoutLegend3[] =
    "<Template Name=\"Legend3\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Template=\"BottomLeftPos\" />"
    "</Template>";
static const char s_szPcLayoutFrontendSaveLoadLegend[] =
    "<Template Name=\"SaveLoadLegend\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" X=\"240\" Y=\"623\" />"
    "</Template>"
    "<Template Name=\"SaveLoadDialogLegend\">";
static const char s_szPcLayoutSaveAndCLegend[] =
    "<Template Name=\"SaveLoadLegend\">"
    "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" X=\"128\" Y=\"573\" />"
    "</Template>"
    "<Template Name=\"SaveLoadDialogLegend\">";

// The PC's briefing turns its pages with a click on the arrows. A controller's
// button does it from the target, and on the briefing's text when the arrows listen
// for it, as on the PS2. The legends name the button while there is more text.
static const SMenuEdit s_aPcLayoutBriefingEdits[] = {
    { "<GuiElement Type=\"DetailDown\" TargetName=\"BriefingDetail\"",
        "<GuiElement Type=\"PadLegend\" TargetName=\"BriefingDetail\" Text=\"Buttons/FlipPage\" Font=\"Menu\" X=\"-88\" Y=\"240\" />"
        "<GuiElement Type=\"DetailDown\" TargetName=\"BriefingDetail\" ButtonGraphic=\"DownButton\" Alignment=\"Right\" X=\"285\" Y=\"265\" ReceiveAllInput=\"False\" Link=\"False\" />" },
    { "<GuiElement Type=\"DetailDown\" TargetName=\"DianaSpeech\"",
        "<GuiElement Type=\"PadLegend\" TargetName=\"DianaSpeech\" Text=\"Buttons/FlipPage2\" Font=\"Menu\" Alignment=\"Right\" X=\"480\" Y=\"426\" />"
        "<GuiElement Type=\"DetailDown\" TargetName=\"DianaSpeech\" ButtonGraphic=\"DownButtonDiana\" Alignment=\"Right\" X=\"465\" Y=\"410\" ReceiveAllInput=\"True\" Link=\"False\" />" },
    { "<GuiElement Type=\"DetailUp\" TargetName=\"DianaSpeech\"",
        "<GuiElement Type=\"DetailUp\" TargetName=\"DianaSpeech\" ButtonGraphic=\"UpButtonDiana\" Alignment=\"Left\" X=\"465\" Y=\"390\" ReceiveAllInput=\"True\" Link=\"False\" />" },
};

// The briefing's text has nothing but a Back that can be clicked. It took the focus,
// and the button named for the next page closed the window instead.
#define BRIEFING_TEXT_FRAME "Frame=\"BriefingCenter\" Priority=\"9\" X=\"92\" Y=\"118\" W=\"325\" H=\"260\" />"
#define PC_BRIEFING_TEXT_FRAME "Frame=\"BriefingCenter\" Priority=\"9\" X=\"158\" Y=\"116\" W=\"323\" H=\"287\" />"
static const char s_szBriefingTextLegend[] = BRIEFING_TEXT_FRAME
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"98\" Y=\"401\" TakeFocus=\"False\" />"
    "<GuiElement Text=\"BriefingMoney\" X=\"216\" Y=\"401\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />";
static const char s_szPcLayoutBriefingTextLegend[] = PC_BRIEFING_TEXT_FRAME
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"155\" Y=\"426\" TakeFocus=\"False\" />"
    "<GuiElement Text=\"BriefingMoney\" X=\"272\" Y=\"426\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />";

// The Xbox 360's briefing (its XENON blocks, 1280 x 720 pixels) in menu units, two
// of its pixels each: a page of 640 x 360. Its Back and money are at X="240" and
// "550", Y="642", and its weapon selection ends at X="1040". The header's second
// line (GamePausedTextblock) is the console's own element.
#define XENON_BRIEFING_BACK "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"120\" Y=\"321\" />"
#define XENON_BRIEFING_MONEY "<GuiElement Text=\"BriefingMoney\" X=\"275\" Y=\"321\" ColorSet=\"Yellow\" Type=\"ShowVar\" Alignment=\"Left\" />"
#define XENON_BRIEFING_WEAPONS \
    "<GuiElement Type=\"OpenWindow\" Text=\"Buttons/WeaponSelection\" Window=\"WeaponSelectMenu\" Alignment=\"Right\" X=\"520\" Y=\"321\" />"
#define XENON_BRIEFING_TEXT_FRAME "X=\"177\" Y=\"87\" W=\"290\" H=\"215\" />"
static const char s_szXenonPlatform[] = "<Platform XENON=\"True\"";
static const char s_szXenonBriefingLegends[] =
    "<Template Name=\"Legend1\">" XENON_BRIEFING_BACK XENON_BRIEFING_MONEY "</Template>"
    "<Template Name=\"Legend2\">" XENON_BRIEFING_BACK XENON_BRIEFING_MONEY "</Template>"
    "<Template Name=\"Legend3\"><Navigation Navigation=\"Horizontal\">" XENON_BRIEFING_MONEY XENON_BRIEFING_WEAPONS "</Navigation></Template>"
    "<Template Name=\"Legend4\">" XENON_BRIEFING_BACK XENON_BRIEFING_MONEY XENON_BRIEFING_WEAPONS "</Template>";
static const char s_szXenonBriefingTextLegend[] = XENON_BRIEFING_TEXT_FRAME
    "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Font=\"Menu\" X=\"120\" Y=\"321\" TakeFocus=\"False\" />" XENON_BRIEFING_MONEY;

// The Xbox 360's weapon screens and results (premiss.xml and postmiss.xml), on the
// same page. The parts below are its button legends, which were text beside a
// controller's buttons, as entries the mouse can use. Their places are the
// console's, but the two between the first and the last of an upgrade page's four.
#define XENON_PAGE_BACK(Y) "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" X=\"120\" " Y " />"
#define XENON_PAGE_START \
    "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Scene=\"NextScene\" X=\"520\" Template=\"LegendPosY\" Alignment=\"Right\" />"
#define XENON_PAGE_DISCARD(X) \
    "<GuiElement Text=\"Buttons/Discard2\" Cancel=\"True\" Type=\"CloseWindow\" X=\"" X "\" Template=\"LegendPosY\" Alignment=\"Center\" />"
#define XENON_PAGE_LEGEND(NAME, ENTRIES) \
    "<Template Name=\"" NAME "\"><Navigation Navigation=\"Horizontal\">" XENON_PAGE_BACK("Template=\"LegendPosY\"") ENTRIES "</Navigation></Template>"

struct SMenuSpan {
    const char *pszFirst; // the span starts here
    const char *pszLast;  // and ends with the next pszEnd after this
    const char *pszEnd;
    const char *pszReplace;
};

static const SMenuSpan s_aXenonPremissSpans[] = {
    // The console's legend had the details button. Bind it on the Xbox 360
    // selector itself. The PS2 selector earlier in the file already has it.
    { "<GuiElement Type=\"WeaponSelector\"", "Type=\"WeaponSelector\"", "\"WeaponSelector\"",
        "<GuiElement Type=\"WeaponSelector\" ActivateDetails=\"Circle\"" },
    // Lines of text and of weapons are three pixels apart, which a window's default of
    // three units is not.
    { "<Template Name=\"PreMission_WT\"", "<Template Name=\"PreMission_WT\"", " ", "<Template LineSpace=\"2\" " },
    // The game's code adds its own numbers to these two places. From here the five
    // upgrades are behind the openings of the artwork, and the chosen one's name is on
    // its line.
    { "<Template Name=\"UpgradeSelectorPos\" X=\"176\"", "<Template Name=\"UpgradeSelectorPos\" X=\"176\"", "\"176\"",
        "<Template Name=\"UpgradeSelectorPos\" X=\"45\"" },
    { "<Template Name=\"UpgradeInfoPos\" X=\"90\" Y=\"195\"", "<Template Name=\"UpgradeInfoPos\" X=\"90\" Y=\"195\"", "\"195\"",
        "<Template Name=\"UpgradeInfoPos\" X=\"90\" Y=\"178\" ViewPortPosY=\"36\"" },
    { "<Template Name=\"WeaponSelectLegend\">", "<Template Name=\"WeaponSelectLegend\">", "</Template>",
        "<Template Name=\"WeaponSelectLegend\">"
        "<GuiElement Text=\"Buttons/Back\" Type=\"CloseWindow\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Y=\"252\" Template=\"WSL\" />"
        "<GuiElement Text=\"Buttons/Upgrade\" Type=\"OpenWindow\" Name=\"Upgrade\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Window=\"CustomWeaponMenu\" Template=\"WSL\" />"
        "<GuiElement Text=\"Buttons/StartMissionPC\" Type=\"CheckForNonConcealableWeapons\" Window=\"NonConcealableDialog\" Name=\"StartMission\" MoveButton=\"Left\" MoveFocus=\"WeaponSelector\" Template=\"WSL\" Scene=\"NextScene\" />"
        "</Template>" },
    { "<Template Name=\"WeaponDetailsLegend\">", "<Template Name=\"WeaponDetailsLegend\">", "</Template>",
        XENON_PAGE_LEGEND("WeaponDetailsLegend",
            "<GuiElement Text=\"Buttons/Reset\" Type=\"ResetWeaponDetails\" X=\"520\" Template=\"LegendPosY\" Alignment=\"Right\" />") },
    { "<Template Name=\"CustomWeaponLegend\">", "<Template Name=\"CustomWeaponLegend\">", "</Template>",
        XENON_PAGE_LEGEND("CustomWeaponLegend", XENON_PAGE_START) },
    { "<Template Name=\"UpgradeLegend\">", "<Template Name=\"ItemUpgradeLegend\">", "</Template>",
        XENON_PAGE_LEGEND("UpgradeLegend", XENON_PAGE_DISCARD("310") XENON_PAGE_START)
            XENON_PAGE_LEGEND("CustomUpgradeLegend",
                XENON_PAGE_DISCARD("235") "<GuiElement Text=\"Buttons/Details\" Type=\"OpenWindow\" Window=\"WeaponDetailsMenu\" X=\"345\" Template=\"LegendPosY\" Alignment=\"Center\" />" XENON_PAGE_START)
                XENON_PAGE_LEGEND("ItemUpgradeLegend", XENON_PAGE_DISCARD("310") XENON_PAGE_START) },
    { "<GuiElement X=\"7.5\" Y=\"194\" Type=\"TextBlock\" Text=\"Buttons/Back2\"", "Type=\"StartMission\"", "/>",
        "<Navigation Navigation=\"Horizontal\">"
        "<GuiElement X=\"8\" Y=\"194\" Type=\"CloseWindow\" Text=\"Buttons/Back\" />"
        "<GuiElement X=\"288\" Y=\"194\" Type=\"StartMission\" Text=\"Buttons/Start\" Alignment=\"Right\" Scene=\"NextScene\" />"
        "</Navigation>" },
    { "<Template Name=\"UDD_Options\">", "<Template Name=\"UDD_Options\">", "</Template>",
        "<Template Name=\"UDD_Options\"><Navigation Navigation=\"Horizontal\">"
        "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Cancel2\" X=\"15\" Y=\"169\" />"
        "<GuiElement Type=\"BuyUpgrade\" Text=\"Buttons/BuyAll\" Alignment=\"Right\" X=\"335\" Y=\"169\" />"
        "</Navigation></Template>" },
};
// Its Back is in a block of three consoles.
static const char s_szXenonSharedPlatform[] = "<Platform XBOX=\"True\" XENON=\"True\" PS2=\"True\">";
static const SMenuEdit s_aXenonPremissSharedEdits[] = {
    { "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Back2\" Y=\"194\" X=\"7.5\"", "<GuiElement Type=\"CloseWindow\" Text=\"Buttons/Back\" Y=\"194\" X=\"8\" />" },
};

#define XENON_RESULTS_LEGEND(FIRST, LAST) \
    "<Navigation Navigation=\"Horizontal\"><GuiElement X=\"75\" Y=\"319.5\" " FIRST " TakeFocus=\"False\" />" \
    "<GuiElement X=\"555\" Y=\"319.5\" Text=\"LevelStats/LS_CONTINUE\" " LAST " Alignment=\"Right\" /></Navigation>"
#define XENON_RESULTS_BACK "Type=\"CloseWindow\" Text=\"LevelStats/LS_BACK\""
static const SMenuSpan s_aXenonPostmissSpans[] = {
    { "<GuiElement X=\"75\" Y=\"319.5\" Type=\"OpenWindow\" Text=\"Buttons/RestartMission\"", "Window=\"LevelPerformance2\"", "/>",
        XENON_RESULTS_LEGEND("Type=\"OpenWindow\" Text=\"Buttons/RestartMission\" Window=\"RestartConfirmation\" Template=\"Left\"",
            "Type=\"OpenWindow\" Window=\"LevelPerformance2\"") },
    { "<GuiElement X=\"75\" Y=\"319.5\" Type=\"CloseWindow\" Text=\"LevelStats/LS_BACK\"", "Window=\"MissionBreakdown\"", "/>",
        XENON_RESULTS_LEGEND(XENON_RESULTS_BACK, "Type=\"OpenWindow\" Window=\"MissionBreakdown\"") },
    { "<GuiElement X=\"75\" Y=\"319.5\" Type=\"TextBlock\" Text=\"LevelStats/LS_BACK\"", "Type=\"LevelCompletedBeforeLoadNextScene\"", "/>",
        XENON_RESULTS_LEGEND(XENON_RESULTS_BACK, "Type=\"LevelCompletedBeforeLoadNextScene\" Window=\"Bribes\"") },
    { "<GuiElement X=\"75\" Y=\"319.5\" Type=\"TextBlock\" Text=\"LevelStats/LS_BACK\"", "Type=\"ZBribesNavigator\"", "/>",
        XENON_RESULTS_LEGEND(XENON_RESULTS_BACK, "Type=\"ZBribesNavigator\"") },
    { "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\"", "<GuiElement Type=\"TextBlock\" Text=\"Buttons/Select2\"", "/>",
        "<GuiElement Type=\"PadLegend\" Text=\"Buttons/Select2\" Font=\"Menu\" Y=\"119\" X=\"5\" />" },
};

// The credits have their own size (textcreditsoverridesdl.cpp) and keep the PS2's
// page.
static const char s_szCreditsWindow[] = "<Window Name=\"CreditsMenu\" Template=\"Window\">";
static const char s_szPcLayoutCreditsWindow[] = "<Window Name=\"CreditsMenu\" Template=\"Window\" W=\"512\" H=\"448\" LineSpace=\"3\">";
static const SMenuEdit s_aPcLayoutIngameEdits[] = {
    { "<Template Name=\"CreditsWindow\"",
        "<Template Name=\"CreditsWindow\" X=\"0\" Y=\"0\" W=\"512\" H=\"448\" AlignV=\"Center\" AlignH=\"Center\" AlignMode=\"Border\" LineSpace=\"3\" />" },
};

// When skipping intros, LegalScreenMenu advances immediately to ProfileMenu
// (skipping the copyright delay and PressStartMenu's Continue screen).
static const char s_szSkipToProfileMenuTimer[] =
    "<GuiElement Type=\"OpenWindowTimer\" Window=\"ProfileMenu\" Time=\"-1\" PushOnStack=\"False\" Template=\"BottomLeftPos\" Link=\"False\" ActivateButton=\"ZW_SELECT\" ReceiveAllInput=\"True\" />";

static int8 s_alBlockAction[PC_BLOCKS_MAX];
static char *PortPcMenuPrepareBlocks(char *pBuffer, int32 *piSize);
static int32 s_lBlock;
static int32 s_lForcedDepth;
static bool s_bPcDataMenus;
// premiss.xml's screens in the PC version's 640x480 layout, and whether the
// file being read is premiss.xml, whose PC blocks are then all taken.
static bool s_bPcPremissLayout;
static bool s_bTakePcBlocks;
// The PC version's own windows, in the menu file being read and in the last one
// read that has any.
static bool s_bReadPcLayout;
static bool s_bPcLayout;
// The Xbox 360's own page, in the menu file being read, in the last briefing read,
// and in the last weapon screens and results read.
static bool s_bTakeXenonBlocks;
static bool s_bXenonBriefing;
static bool s_bXenonPremiss;
static bool s_bXenonPostmiss;

static bool StartsWith(const char *p, const char *pEnd, const char *pszText)
{
    size_t lLength = SDL_strlen(pszText);
    return static_cast<size_t>(pEnd - p) >= lLength && SDL_memcmp(p, pszText, lLength) == 0;
}

static bool Contains(const char *p, const char *pEnd, const char *pszText)
{
    for (; p != pEnd; p++) {
        if (StartsWith(p, pEnd, pszText))
            return true;
    }
    return false;
}

static const char *FindText(const char *p, const char *pEnd, const char *pszText)
{
    for (; p < pEnd; p++) {
        if (StartsWith(p, pEnd, pszText))
            return p;
    }
    return 0;
}

// A copy of the text with [pStart, pEndSpan) replaced by pszRepl (*piSize
// updated), or pBuffer when there is no memory for it. bFreeOld frees pBuffer
// once copied.
static char *ReplaceSpan(char *pBuffer, int32 *piSize, const char *pStart, const char *pEndSpan, const char *pszRepl, bool bFreeOld)
{
    const char *pEnd = pBuffer + *piSize;
    const size_t lOld = static_cast<size_t>(pEndSpan - pStart);
    const size_t lNew = SDL_strlen(pszRepl);
    char *pCopy = static_cast<char *>(SDL_malloc(static_cast<size_t>(*piSize) - lOld + lNew));
    if (!pCopy)
        return pBuffer;
    const size_t lHead = static_cast<size_t>(pStart - pBuffer);
    SDL_memcpy(pCopy, pBuffer, lHead);
    SDL_memcpy(pCopy + lHead, pszRepl, lNew);
    SDL_memcpy(pCopy + lHead + lNew, pEndSpan, static_cast<size_t>(pEnd - pEndSpan));
    *piSize = static_cast<int32>(static_cast<size_t>(*piSize) - lOld + lNew);
    if (bFreeOld)
        SDL_free(pBuffer);
    return pCopy;
}

static void FindBlocks(const char *pText, int32 lSize)
{
    SDL_zeroa(s_alBlockAction);
    s_lBlock = 0;
    s_lForcedDepth = 0;
    s_bPcDataMenus = PcDataActive() && Settings().lVersion == GAME_VERSION_PC;
    const bool bKeyboard = InputHasKeyboard();
    const bool bMouse = InputHasMouse();
    int32 alOpen[PC_BLOCK_NESTING_MAX];
    const char *apOpen[PC_BLOCK_NESTING_MAX];
    int32 lDepth = 0;
    int32 lCount = 0;
    const char *pEnd = pText + lSize;
    for (const char *p = pText; p < pEnd; p++) {
        if (StartsWith(p, pEnd, "<!--")) {
            const char *pClose = p + 4;
            while (pClose < pEnd && !StartsWith(pClose, pEnd, "-->"))
                pClose++;
            p = pClose + 2;
            continue;
        }
        if (StartsWith(p, pEnd, "<Platform") && p + 9 < pEnd && (p[9] == ' ' || p[9] == '\t' || p[9] == '>')) {
            if (lDepth < PC_BLOCK_NESTING_MAX) {
                alOpen[lDepth] = lCount;
                apOpen[lDepth] = p;
            }
            lDepth++;
            lCount++;
            continue;
        }
        if (StartsWith(p, pEnd, "</Platform") && lDepth > 0) {
            lDepth--;
            if (lDepth >= PC_BLOCK_NESTING_MAX || alOpen[lDepth] >= PC_BLOCKS_MAX)
                continue;
            const char *pStart = apOpen[lDepth];
            const char *pOpenerEnd = pStart;
            while (pOpenerEnd < p && *pOpenerEnd != '>')
                pOpenerEnd++;
            const bool bHasPc = Contains(pStart, pOpenerEnd, "PC=\"True\"");
            const bool bHasPs2 = Contains(pStart, pOpenerEnd, "PS2=\"True\"");
            // saveandc.xml's QuitConfirmation marks its text's block
            // PSX="True" PC="True" XBOX="True", PSX for PS2: the PS2 reader
            // skipped it, and the dialog (Quit at the end of a mission) had
            // Yes and No over its title bar and no question. The block is taken
            // as the PS2's.
            if (Contains(pStart, pOpenerEnd, "PSX=\"True\"") && !bHasPs2) {
                s_alBlockAction[alOpen[lDepth]] = 1;
                continue;
            }
            if (s_bTakePcBlocks) {
                s_alBlockAction[alOpen[lDepth]] = bHasPc ? 1 : -1;
                continue;
            }
            // The training hints keep the port's window (s_szXenonTrainingWindow) and
            // the PC's arrow that goes with its legend.
            if (s_bTakeXenonBlocks) {
                bool bTake = Contains(pStart, pOpenerEnd, "XENON=\"True\"");
                if (Contains(pStart, p, "<Window Name=\"TrainingBriefing\""))
                    bTake = bHasPs2;
                else if (Contains(pStart, p, "<Template Name=\"NextButton\""))
                    bTake = bHasPc;
                s_alBlockAction[alOpen[lDepth]] = bTake ? 1 : -1;
                continue;
            }
            if (s_bReadPcLayout && (bHasPc || bHasPs2)) {
                bool bLayout = false;
                for (const char *pszMarker : s_apszPcLayoutMarkers)
                    bLayout = bLayout || Contains(pStart, p, pszMarker);
                if (bLayout) {
                    s_alBlockAction[alOpen[lDepth]] = bHasPc ? 1 : -1;
                    continue;
                }
            }
            if (bHasPc) {
                if (Contains(pStart, p, "Type=\"QuitGame\"") ||
                    (s_bPcDataMenus && bMouse && Contains(pStart, p, "Option=\"MouseSensitivity\"")))
                    s_alBlockAction[alOpen[lDepth]] = 1;
                if (bKeyboard && !s_alBlockAction[alOpen[lDepth]]) {
                    for (const char *pszMarker : s_apszKeyboardBlockMarkers) {
                        if (Contains(pStart, p, pszMarker)) {
                            s_alBlockAction[alOpen[lDepth]] = 1;
                            break;
                        }
                    }
                }
                if (s_bPcDataMenus && !s_alBlockAction[alOpen[lDepth]]) {
                    for (uint32 i = 0; i != SDL_arraysize(s_apszPcDataBlockMarkers); i++) {
                        if (Contains(pStart, p, s_apszPcDataBlockMarkers[i])) {
                            s_alBlockAction[alOpen[lDepth]] = 1;
                            break;
                        }
                    }
                }
            } else if (s_bPcDataMenus && bHasPs2 &&
                !Contains(pStart, p, "<Template Name=\"Window\"") &&
                !Contains(pStart, p, "<Template Name=\"SaveLoadWindow\"")) {
                for (uint32 i = 0; i != SDL_arraysize(s_apszPcDataSkipPs2Markers); i++) {
                    if (Contains(pStart, p, s_apszPcDataSkipPs2Markers[i])) {
                        s_alBlockAction[alOpen[lDepth]] = -1;
                        break;
                    }
                }
            }
        }
    }
}

// The PC's briefing.xml gives its "mega" buttons (the briefing's big panels,
// ButtonGraphic BriefingMega*) MouseColiOnHiddenObjects="True", so the mouse
// hits the whole panel and not only its title; the PS2 blocks the port reads
// have the same buttons without it. With pc_mouse the port adds it to them.
static const char s_szMegaButton[] = "ButtonGraphic=\"BriefingMega";
static const char s_szHiddenColi[] = " MouseColiOnHiddenObjects=\"True\"";

static char *AddHiddenColi(char *pBuffer, int32 *piSize)
{
    const char *pEnd = pBuffer + *piSize;
    int32 lCount = 0;
    for (const char *p = pBuffer; p != pEnd; p++) {
        if (StartsWith(p, pEnd, s_szMegaButton))
            lCount++;
    }
    if (!lCount)
        return pBuffer;
    const size_t lInsert = SDL_strlen(s_szHiddenColi);
    char *pCopy = static_cast<char *>(SDL_malloc(static_cast<size_t>(*piSize) + lInsert * static_cast<size_t>(lCount)));
    if (!pCopy)
        return pBuffer;
    char *pOut = pCopy;
    const char *pTag = 0;
    for (const char *p = pBuffer; p != pEnd; p++) {
        if (*p == '<')
            pTag = p;
        // Insert after the tag's name (after "<GuiElement"), once per tag.
        if (StartsWith(p, pEnd, s_szMegaButton) && pTag) {
            const char *pName = pTag + 1;
            while (pName < p && *pName != ' ' && *pName != '\t')
                pName++;
            if (!Contains(pTag, p, "MouseColiOnHiddenObjects")) {
                const size_t lBefore = static_cast<size_t>(pName - pTag);
                char *pTagOut = pOut - (p - pTag);
                SDL_memmove(pTagOut + lBefore + lInsert, pTagOut + lBefore, static_cast<size_t>(p - pName));
                SDL_memcpy(pTagOut + lBefore, s_szHiddenColi, lInsert);
                pOut += lInsert;
            }
            pTag = 0;
        }
        *pOut++ = *p;
    }
    *piSize = static_cast<int32>(pOut - pCopy);
    return pCopy;
}

// The in-game keyboard configuration's key column: the PC block puts it at
// x 350 of its 600-wide window; in the PS2 in-game window, 400 wide, a mouse
// button's name ("Mouse wheel down") ran 40 past the frame. The port ends the
// column at the PS2 block's right edge (RightPosX, 385), as the front end's PC
// block does with its own RightPosX.
static const char s_szKeyColumn[] = "<GuiElement Type=\"TextBlock\" Y=\"0\" X=\"350\" />";
static const char s_szKeyColumnPort[] = "<GuiElement Type=\"TextBlock\" Y=\"0\" X=\"385\" Alignment=\"Right\" />";

static char *MoveKeyColumn(char *pBuffer, int32 *piSize)
{
    const char *pFound = FindText(pBuffer, pBuffer + *piSize, s_szKeyColumn);
    if (!pFound || !Contains(pBuffer, pFound, "Interface=\"ButtonConfigurationList\""))
        return pBuffer;
    return ReplaceSpan(pBuffer, piSize, pFound, pFound + SDL_strlen(s_szKeyColumn), s_szKeyColumnPort, false);
}

// The menu files with windows the PC version sizes its own way.
static bool FileHasPcLayout(const char *pBuffer, int32 lSize)
{
    const char *pEnd = pBuffer + lSize;
    return FindText(pBuffer, pEnd, "Name=\"MainMenu\"") || FindText(pBuffer, pEnd, "Name=\"IngameMenu\"") ||
        FindText(pBuffer, pEnd, "Name=\"HM3Briefing\"") || FindText(pBuffer, pEnd, "Name=\"SaveLoadDialogLegend\"");
}

static char *PortPcMenuPrepareEdits(char *pBuffer, int32 *piSize);

// Only the PC HUD camera fits the original PC windows to the logical screen.
static bool UsePcWindows()
{
    return PcDataActive() && !DiscIsXbox360() && Settings().lVersion == GAME_VERSION_PC && Settings().bPcHudSize && GpuOriginalUiScale();
}

char *PortPcMenuPrepare(char *pBuffer, int32 *piSize)
{
    s_bReadPcLayout = false;
    if (FileHasPcLayout(pBuffer, *piSize)) {
        s_bReadPcLayout = UsePcWindows();
        s_bPcLayout = s_bReadPcLayout;
    } else if (FindText(pBuffer, pBuffer + *piSize, "Name=\"MissionBreakdown\"")) {
        // The results are read without any of those files. Their blocks are the
        // same at every UI scale, but FormatText breaks their lines by it, and it
        // may have changed since the mission's menus were read.
        s_bPcLayout = UsePcWindows();
    }
    char *pColumn = s_bReadPcLayout ? pBuffer : MoveKeyColumn(pBuffer, piSize);
    if (pColumn == pBuffer)
        return PortPcMenuPrepareEdits(pBuffer, piSize);
    char *pParsed = PortPcMenuPrepareEdits(pColumn, piSize);
    if (pParsed != pColumn)
        SDL_free(pColumn);
    return pParsed;
}

static char *PortPcMenuPrepareEdits(char *pBuffer, int32 *piSize)
{
    if (Settings().bPcMouse) {
        char *pHiddenColi = AddHiddenColi(pBuffer, piSize);
        if (pHiddenColi != pBuffer) {
            char *pParsed = PortPcMenuPrepareBlocks(pHiddenColi, piSize);
            if (pParsed != pHiddenColi)
                SDL_free(pHiddenColi);
            return pParsed;
        }
    }
    return PortPcMenuPrepareBlocks(pBuffer, piSize);
}

static char *AdjustCheckBoxOffset(char *pBuffer, int32 *piSize)
{
    const char *pFound = s_bReadPcLayout ? 0 : FindText(pBuffer, pBuffer + *piSize, s_szPcCheckBoxOffset);
    if (!pFound)
        return pBuffer;
    return ReplaceSpan(pBuffer, piSize, pFound, pFound + SDL_strlen(s_szPcCheckBoxOffset), s_szPortCheckBoxOffset, false);
}

static char *AddQuitToLauncher(char *pBuffer, int32 *piSize, const char *pOriginal)
{
    static const char szFrontendDialog[] = R"xml(<Window Name="QuitGameMenu" Template="SaveLoadDialog">
        <GuiElement Type="TextBlock" Text="Options/PC/AreYouSureExit" X="16" Y="50" Width="318" />
        <GuiElement Type="QuitGame" Text="Yes" X="16" Y="98" TakeFocus="False" />
        <GuiElement Type="CloseWindow" Text="No" X="16" Y="122" />
        <GuiElement Type="QuitToLauncher" Text="%QUIT TO LAUNCHER" X="16" Y="146" TakeFocus="False" />
    </Window>)xml";
    // The pause and mission-failed menus' Quit Game dialogs: their horizontal
    // Yes / No row becomes one choice per line. Quit to main menu is the
    // game's Yes (QuitLevel to the front end), Close game is the Exit Game
    // element (ZQuitGame), and Cancel takes the focus, as No did.
    static const char szIngameQuitChoices[] = R"xml(<GuiElement Type="QuitLevel" Text="%QUIT TO MAIN MENU" Scene="HitmanBloodMoney" ColorSet="IngameColorSet" TakeFocus="False" Template="LeftPosX" />
        <GuiElement Type="QuitToLauncher" Text="%QUIT TO LAUNCHER" ColorSet="IngameColorSet" TakeFocus="False" Template="LeftPosX" />
        <GuiElement Type="QuitGame" Text="%CLOSE GAME" ColorSet="IngameColorSet" TakeFocus="False" Template="LeftPosX" />
        <GuiElement Type="CloseWindow" Text="%CANCEL" ColorSet="IngameColorSet" Template="LeftPosX" />)xml";
    static const char szNavigationStart[] = "<Navigation Navigation=\"Horizontal\">";
    static const char szNavigationEnd[] = "</Navigation>";
    const char *pEnd = pBuffer + *piSize;
    const bool bIngame = FindText(pBuffer, pEnd, "<Window Name=\"IngameMenu\"") != 0;
    if (!bIngame && !FindText(pBuffer, pEnd, "<Window Name=\"MainMenu\""))
        return pBuffer;
    const char *pElement = pBuffer;
    while ((pElement = FindText(pElement, pEnd, "<GuiElement Type=\"")) != 0) {
        const char *pClose = FindText(pElement, pEnd, "/>");
        if (!pClose)
            break;
        const char *pNext = pClose + 2;
        const char *pszInsert = 0;
        if (Contains(pElement, pClose, "Text=\"ExitGame\"")) {
            // An Exit Game that opens QuitGameMenu reaches Quit to launcher
            // there. One that quits at once (the PS2 disc's form) gets its
            // own Quit to launcher entry beside it.
            if (!Contains(pElement, pClose, "Window=\"QuitGameMenu\"")) {
                pszInsert = Contains(pElement, pClose, "Template=\"SaveLoadButton\"")
                    ? "\n\t\t<GuiElement Type=\"QuitToLauncher\" Text=\"%QUIT TO LAUNCHER\" Template=\"SaveLoadButton\" />"
                    : "\n\t\t<GuiElement Type=\"QuitToLauncher\" Text=\"%QUIT TO LAUNCHER\" Template=\"LeftPosX\" />";
            }
        } else if (bIngame && Contains(pElement, pClose, "Type=\"QuitLevel\"") &&
            Contains(pElement, pClose, "Scene=\"HitmanBloodMoney\"")) {
            // The row this Yes sits in: the nearest horizontal Navigation
            // before it, within the same window, and its end after it.
            const char *pRow = 0;
            for (const char *p = pElement; p > pBuffer && !pRow; p--) {
                if (StartsWith(p, pElement, "</Window>"))
                    break;
                if (StartsWith(p, pElement, szNavigationStart))
                    pRow = p;
            }
            const char *pRowEnd = FindText(pNext, pEnd, szNavigationEnd);
            if (pRow && pRowEnd) {
                const size_t lRow = static_cast<size_t>(pRow - pBuffer);
                pBuffer = ReplaceSpan(pBuffer, piSize, pRow, pRowEnd + sizeof(szNavigationEnd) - 1, szIngameQuitChoices,
                    pBuffer != pOriginal);
                pEnd = pBuffer + *piSize;
                pElement = pBuffer + lRow + sizeof(szIngameQuitChoices) - 1;
                continue;
            }
            pszInsert = "\n\t\t\t<GuiElement Type=\"QuitToLauncher\" Text=\"%QUIT TO LAUNCHER\" ColorSet=\"IngameColorSet\" TakeFocus=\"False\" />";
        }
        size_t lNext = static_cast<size_t>(pNext - pBuffer);
        if (pszInsert) {
            int32 lPreviousSize = *piSize;
            pBuffer = ReplaceSpan(pBuffer, piSize, pNext, pNext, pszInsert, pBuffer != pOriginal);
            lNext += static_cast<size_t>(*piSize - lPreviousSize);
            pEnd = pBuffer + *piSize;
        }
        pElement = pBuffer + lNext;
    }
    if (bIngame)
        return pBuffer;
    if (const char *pDialog = FindText(pBuffer, pEnd, "<Window Name=\"QuitGameMenu\"")) {
        const char *pClose = FindText(pDialog, pEnd, "</Window>");
        if (pClose)
            pBuffer = ReplaceSpan(pBuffer, piSize, pDialog, pClose + sizeof("</Window>") - 1, szFrontendDialog, pBuffer != pOriginal);
    }
    return pBuffer;
}

static const char s_szPs2Platform[] = "<Platform PS2=\"True\">";
static const char s_szPcPlatform[] = "<Platform PC=\"True\">";
static const char s_szPs2Block[] = "<Platform PS2=\"True\"";

// Replaces a span [pszFirst .. pszLast + pszLastEnd] inside any block that starts with pszPlatform.
static char *ReplaceInPlatform(char *pBuffer, int32 *piSize, const char *pszPlatform, const char *pszFirst, const char *pszLast,
    const char *pszLastEnd, const char *pszRepl, bool bOwned)
{
    const char *pEnd = pBuffer + *piSize;
    const char *pBlock = pBuffer;
    while ((pBlock = FindText(pBlock, pEnd, pszPlatform)) != 0) {
        const char *pClose = FindText(pBlock, pEnd, "</Platform>");
        if (!pClose)
            break;
        const char *pStart = FindText(pBlock, pClose, pszFirst);
        const char *pTail = pStart ? FindText(pStart, pClose, pszLast) : 0;
        const char *pSpanEnd = pTail ? FindText(pTail, pClose, pszLastEnd) : 0;
        if (pStart && pSpanEnd)
            return ReplaceSpan(pBuffer, piSize, pStart, pSpanEnd + SDL_strlen(pszLastEnd), pszRepl, bOwned);
        pBlock = pClose + 1;
    }
    return pBuffer;
}

static char *ReplaceInPs2Platform(char *pBuffer, int32 *piSize, const char *pszFirst, const char *pszLast, const char *pszLastEnd,
    const char *pszRepl, bool bOwned)
{
    return ReplaceInPlatform(pBuffer, piSize, s_szPs2Platform, pszFirst, pszLast, pszLastEnd, pszRepl, bOwned);
}

static char *ApplyMenuEdits(char *pBuffer, int32 *piSize, const SMenuEdit *pEdits, size_t lCount, const char *pOriginal,
    const char *pszPlatform = s_szPs2Platform)
{
    for (size_t i = 0; i != lCount; i++)
        pBuffer = ReplaceInPlatform(pBuffer, piSize, pszPlatform, pEdits[i].pszFind, pEdits[i].pszFind, "/>", pEdits[i].pszReplace,
            pBuffer != pOriginal);
    return pBuffer;
}

// A copy of a menu file with its places and sizes halved, from the Xbox 360's pixels
// to menu units, or pBuffer when there is no memory for it. The PS2's blocks are
// in those units, and so are the arrows of the port's training hints (the left one
// every platform shares and the PC's right one) and the PC's eye beside a weapon.
static char *HalveXenonSizes(char *pBuffer, int32 *piSize, bool bOwned)
{
    static const char *const names[] = {
        "X", "Y", "W", "H", "Width", "LineSpace", "TextOffsetX", "TextOffsetY", "BrowserX", "BrowserY",
        "HeaderOffset", "ArrowX", "ArrowY", "UpgradeInfoOffset", "ViewPortSizeX", "ViewPortSizeY"
    };
    // Parts left as they are, with the end of each.
    static const SMenuEdit units[] = {
        { s_szPs2Block, "</Platform>" },
        { "<Template Name=\"PrevButton\"", "/>" },
        { "<Template Name=\"NextButton\"", "/>" },
        { "<ButtonGraphicDefinition Name=\"ButtonGraphicUpgrade\"", "</ButtonGraphicDefinition>" },
    };
    const char *pEnd = pBuffer + *piSize;
    // Half a number has at most two more characters (".5").
    char *pCopy = static_cast<char *>(SDL_malloc(static_cast<size_t>(*piSize) * 2));
    if (!pCopy)
        return pBuffer;
    char *pOut = pCopy;
    for (const char *p = pBuffer; p < pEnd;) {
        const char *pszUnitsEnd = 0;
        for (const SMenuEdit &part : units) {
            if (StartsWith(p, pEnd, part.pszFind))
                pszUnitsEnd = part.pszReplace;
        }
        if (pszUnitsEnd) {
            const char *pClose = FindText(p, pEnd, pszUnitsEnd);
            if (!pClose)
                pClose = pEnd;
            SDL_memcpy(pOut, p, static_cast<size_t>(pClose - p));
            pOut += pClose - p;
            p = pClose;
            continue;
        }
        const char c = *p++;
        *pOut++ = c;
        if (c != ' ' && c != '\t')
            continue;
        for (const char *pszName : names) {
            const size_t lName = SDL_strlen(pszName);
            if (!StartsWith(p, pEnd, pszName) || !StartsWith(p + lName, pEnd, "=\""))
                continue;
            const char *pNumber = p + lName + 2;
            const char *pQuote = pNumber;
            while (pQuote < pEnd && ((*pQuote >= '0' && *pQuote <= '9') || *pQuote == '-'))
                pQuote++;
            char szNumber[16];
            const size_t lNumber = static_cast<size_t>(pQuote - pNumber);
            if (pQuote == pEnd || *pQuote != '"' || lNumber == 0 || lNumber >= sizeof(szNumber))
                break;
            SDL_memcpy(szNumber, pNumber, lNumber);
            szNumber[lNumber] = 0;
            SDL_memcpy(pOut, p, lName + 2);
            pOut += lName + 2;
            const int lPixels = SDL_atoi(szNumber);
            // A text breaks into lines at Width, a whole number. On a screen 512 wide
            // the game takes 0.8 of it (ZWINDOWS::GetBgScale), on the console's all.
            if (!SDL_strcmp(pszName, "Width"))
                SDL_snprintf(szNumber, sizeof(szNumber), "%d", (lPixels * 5 + 7) / 8);
            else
                SDL_snprintf(szNumber, sizeof(szNumber), lPixels % 2 ? "%.1f" : "%.0f", lPixels * 0.5);
            const size_t lHalf = SDL_strlen(szNumber);
            SDL_memcpy(pOut, szNumber, lHalf);
            pOut += lHalf;
            p = pQuote;
            break;
        }
    }
    *piSize = static_cast<int32>(pOut - pCopy);
    if (bOwned)
        SDL_free(pBuffer);
    return pCopy;
}

// The PC's weapon screens keep their layout at every UI scale. The texts in them break
// at their full width, as on the PC, also where the game takes 0.8 of it (FormatText,
// interfaceoverridesdl.cpp).
static char *WidenTexts(char *pBuffer, int32 *piSize, const char *pOriginal)
{
    static const char szWidth[] = " Width=\"";
    size_t lPos = 0;
    while (const char *pFound = FindText(pBuffer + lPos, pBuffer + *piSize, szWidth)) {
        const char *pNumber = pFound + sizeof(szWidth) - 1;
        lPos = static_cast<size_t>(pNumber - pBuffer);
        const char *pQuote = FindText(pNumber, pBuffer + *piSize, "\"");
        if (!pQuote || pQuote - pNumber > 6)
            continue;
        char szNumber[16];
        SDL_snprintf(szNumber, sizeof(szNumber), "%d", (SDL_atoi(pNumber) * 5 + 2) / 4);
        pBuffer = ReplaceSpan(pBuffer, piSize, pNumber, pQuote, szNumber, pBuffer != pOriginal);
    }
    return pBuffer;
}

// The Xbox 360's briefing with the port's own parts: legends that can be clicked and
// the training hints' legend, whose window is the port's.
static char *PrepareXenonBriefing(char *pBuffer, int32 *piSize, const char *pOriginal)
{
    char *pCur = HalveXenonSizes(pBuffer, piSize, pBuffer != pOriginal);
    if (pCur == pBuffer)
        return pBuffer;
    s_bTakeXenonBlocks = true;
    s_bXenonBriefing = true;
    pCur = ReplaceInPlatform(pCur, piSize, s_szXenonPlatform, "<Template Name=\"Legend1\">", "<Template Name=\"Legend4\">", "</Template>",
        s_szXenonBriefingLegends, true);
    pCur = ReplaceInPlatform(pCur, piSize, s_szXenonPlatform, "<Template Name=\"TrainingLegend\">", "<Template Name=\"TrainingLegend\">",
        "</Template>", s_szPcTrainingLegend, true);
    pCur = ReplaceInPlatform(pCur, piSize, s_szXenonPlatform, XENON_BRIEFING_TEXT_FRAME, "<GuiElement Template=\"Legend2\"", "/>",
        s_szXenonBriefingTextLegend, true);
    return ReplaceInPlatform(pCur, piSize, s_szXenonPlatform, "<GuiElement Type=\"GamePausedTextblock\"",
        "<GuiElement Type=\"GamePausedTextblock\"", "/>", "", true);
}

// The Xbox 360's weapon screens or results with the port's own parts. Sets *pbTaken
// when its blocks are to be read.
static char *PrepareXenonPage(char *pBuffer, int32 *piSize, const SMenuSpan *pSpans, size_t lCount, const char *pOriginal, bool *pbTaken)
{
    *pbTaken = false;
    char *pCur = HalveXenonSizes(pBuffer, piSize, pBuffer != pOriginal);
    if (pCur == pBuffer)
        return pBuffer;
    s_bTakeXenonBlocks = true;
    *pbTaken = true;
    for (size_t i = 0; i != lCount; i++)
        pCur = ReplaceInPlatform(pCur, piSize, s_szXenonPlatform, pSpans[i].pszFirst, pSpans[i].pszLast, pSpans[i].pszEnd,
            pSpans[i].pszReplace, true);
    return pCur;
}

// The port's own parts in the PC version's windows (s_bReadPcLayout).
static char *PreparePcLayout(char *pBuffer, int32 *piSize, bool bFrontEnd, bool bInGame, const char *pOriginal)
{
    if (bFrontEnd) {
        pBuffer = ApplyMenuEdits(pBuffer, piSize, s_aPcLayoutEdits, SDL_arraysize(s_aPcLayoutEdits), pOriginal);
        if (const char *pCredits = FindText(pBuffer, pBuffer + *piSize, s_szCreditsWindow))
            pBuffer = ReplaceSpan(pBuffer, piSize, pCredits, pCredits + sizeof(s_szCreditsWindow) - 1, s_szPcLayoutCreditsWindow,
                pBuffer != pOriginal);
    }
    if (bInGame)
        pBuffer = ApplyMenuEdits(pBuffer, piSize, s_aPcLayoutIngameEdits, SDL_arraysize(s_aPcLayoutIngameEdits), pOriginal, s_szPcPlatform);
    if (bFrontEnd || bInGame)
        pBuffer = ReplaceInPlatform(pBuffer, piSize, s_szPcPlatform, "<Template Name=\"Legend3\">", "<Template Name=\"Legend3\">",
            "</Template>", s_szPcLayoutLegend3, pBuffer != pOriginal);
    if (!bInGame)
        pBuffer = ReplaceInPlatform(pBuffer, piSize, s_szPcPlatform, "<Template Name=\"SaveLoadDialogLegend\">",
            "<Template Name=\"SaveLoadDialogLegend\">", ">", bFrontEnd ? s_szPcLayoutFrontendSaveLoadLegend : s_szPcLayoutSaveAndCLegend,
            pBuffer != pOriginal);
    return pBuffer;
}

// Replaces PlayStation 2 Memory Card locale keys in save/load dialogs with the
// PC SaveLoad equivalents (keeping all 512x448 dialog templates intact).
static char *ReplaceMemoryCardStrings(char *pBuffer, int32 *piSize, bool bOwned, bool bInGame)
{
    if (!FindText(pBuffer, pBuffer + *piSize, "MemoryCard/"))
        return pBuffer;
    struct SMcReplacement {
        const char *pszFrom;
        const char *pszTo;
    };
    const SMcReplacement aReplacements[] = {
        { "\"MemoryCard/SaveMessageIngame\"", "\"SaveLoad/SavingGame\"" },
        { "\"MemoryCard/Overwriting\"", "\"SaveLoad/SavingGame\"" },
        { "\"MemoryCard/12\"", "\"SaveLoad/SavingProfile\"" },
        { "\"MemoryCard/CreateProfileIngame\"", "\"SaveLoad/SavingProfile\"" },
        { "\"MemoryCard/Loading\"", bInGame ? "\"SaveLoad/LoadingGame\"" : "\"SaveLoad/LoadingProfile\"" },
        { "\"MemoryCard/21\"", bInGame ? "\"SaveLoad/EnumerateGames\"" : "\"SaveLoad/LookingForProfiles\"" },
        { "\"MemoryCard/32\"", "\"SaveLoad/DeletingProfile\"" },
        { "\"MemoryCard/10\"", "\"SaveLoad/SaveFailed\"" },
        { "\"MemoryCard/OverwriteFailed\"", "\"SaveLoad/SaveFailed\"" },
        { "\"MemoryCard/16\"", "\"SaveLoad/NoSaveData\"" },
        { "\"MemoryCard/17\"", "\"SaveLoad/LoadFailed\"" },
        { "\"MemoryCard/LoadFailed\"", "\"SaveLoad/LoadFailed\"" },
        { "\"MemoryCard/LoadGameFailed\"", "\"SaveLoad/LoadFailed\"" },
        { "\"MemoryCard/DeleteFailed\"", "\"SaveLoad/DeleteFailed\"" },
        { "\"MemoryCard/NoAvailableProfiles\"", "\"SaveLoad/NoAvailableProfiles\"" },
        { "\"MemoryCard/19\"", "\"SaveLoad/LoadSuccessful\"" },
        { "\"MemoryCard/SaveConfirmation\"", "\"MemoryCard/SaveProgress\"" },
        { "\"MemoryCard/MCChangedOverwriteSaveData\"", "\"MemoryCard/35\"" },
        { "\"MemoryCard/MCChangedWriteSaveData\"", "\"MemoryCard/SaveProgress\"" },
        { "\"MemoryCard/07\"", "\"SaveLoad/LoadFailed\"" },
        { "\"MemoryCard/NoMCFrontendSave\"", "\"SaveLoad/SaveFailed\"" },
        { "\"MemoryCard/LoadGameNoProfile\"", "\"SaveLoad/NoSaveData\"" },
        { "\"MemoryCard/LoadGameProfileCorrupt\"", "\"SaveLoad/LoadFailed\"" },
    };
    char *pCur = pBuffer;
    for (uint32 i = 0; i != SDL_arraysize(aReplacements); i++) {
        const size_t lFrom = SDL_strlen(aReplacements[i].pszFrom);
        size_t lPos = 0;
        for (;;) {
            const char *pEnd = pCur + *piSize;
            const char *pHit = FindText(pCur + lPos, pEnd, aReplacements[i].pszFrom);
            if (!pHit)
                break;
            lPos = static_cast<size_t>(pHit - pCur) + SDL_strlen(aReplacements[i].pszTo);
            pCur = ReplaceSpan(pCur, piSize, pHit, pHit + lFrom, aReplacements[i].pszTo, bOwned || pCur != pBuffer);
        }
    }
    return pCur;
}

// Replaces the PS2 text-only legends inside <Platform PS2="True"> with PC
// clickable buttons (keeping each menu's 512x448 PS2 coordinates).
static char *ReplacePs2Legends(char *pBuffer, int32 *piSize)
{
    s_bTakePcBlocks = false;
    s_bTakeXenonBlocks = false;
    char *pCur = pBuffer;
    const char *pEnd = pCur + *piSize;
    const bool bFrontEnd = FindText(pCur, pEnd, "Name=\"MainMenu\"") != 0;
    const bool bInGame = FindText(pCur, pEnd, "Name=\"IngameMenu\"") != 0;
    const bool bBriefing = FindText(pCur, pEnd, "Name=\"HM3Briefing\"") != 0;
    const bool bPremiss = FindText(pCur, pEnd, "Name=\"WeaponSelectMenu\"") != 0;
    const bool bPostmiss = FindText(pCur, pEnd, "Name=\"MissionBreakdown\"") != 0;
    // A return to the launcher can change the data source. Reset each page
    // when its file is read, before any platform-specific early return.
    if (bBriefing)
        s_bXenonBriefing = false;
    if (bPremiss)
        s_bXenonPremiss = s_bPcPremissLayout = false;
    if (bPostmiss)
        s_bXenonPostmiss = false;
    pCur = ReplaceMemoryCardStrings(pCur, piSize, false, bInGame);
    pEnd = pCur + *piSize;
    if (bFrontEnd) {
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Window Name=\"EnterProfileNameMenu\"",
            "<Window Name=\"EnterProfileNameMenu\"", "</Window>", s_szPcEnterProfileNameMenu, pCur != pBuffer);
        pEnd = pCur + *piSize;
        const char *pWindow = s_bReadPcLayout ? 0 : FindText(pCur, pEnd, s_szMainMenuWindow);
        if (pWindow) {
            // Only the PC and Xbox 360 fonts' menus are drawn at the size the
            // smaller gap is for.
            const bool bSpaced = TouchControlsActive() || !(PcDataActive() && Settings().lVersion == GAME_VERSION_PC);
            pCur = ReplaceSpan(pCur, piSize, pWindow, pWindow + sizeof(s_szMainMenuWindow) - 1,
                bSpaced ? s_szTouchMainMenuWindow : s_szSpacedMainMenuWindow, pCur != pBuffer);
            pEnd = pCur + *piSize;
        }
    }
    if (FindText(pCur, pEnd, "Name=\"TrainingBriefing\"") != 0) {
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"TrainingLegend\">",
            "<Template Name=\"TrainingLegend\">", "</Template>", s_szPcTrainingLegend, pCur != pBuffer);
        if (PcDataActive() && DiscIsXbox360() && Settings().lVersion == GAME_VERSION_PC) {
            pCur = ReplaceInPs2Platform(pCur, piSize, "<Window Name=\"TrainingBriefing\"", "<Window Name=\"TrainingBriefing\"", ">",
                s_szXenonTrainingWindow, pCur != pBuffer);
            pCur = ApplyMenuEdits(pCur, piSize, s_aXenonTrainingEdits, SDL_arraysize(s_aXenonTrainingEdits), pBuffer);
        }
        pEnd = pCur + *piSize;
    }
    if (bFrontEnd && Settings().bSkipIntros) {
        const char *pszCliMenu = CliOptions().szMenu;
        const bool bWantPressStart = pszCliMenu[0] &&
            (SDL_strcasecmp(pszCliMenu, "press_start") == 0 || SDL_strcasecmp(pszCliMenu, "PressStartMenu") == 0);
        if (!bWantPressStart) {
            pCur = ReplaceInPs2Platform(pCur, piSize, "<GuiElement Type=\"OpenWindowTimer\" Window=\"PressStartMenu\"",
                "<GuiElement Type=\"OpenWindowTimer\" Window=\"PressStartMenu\"", "/>", s_szSkipToProfileMenuTimer, pCur != pBuffer);
            pEnd = pCur + *piSize;
        }
    }
    if (!(PcDataActive() && Settings().lVersion == GAME_VERSION_PC))
        return pCur;
    if (s_bReadPcLayout) {
        // The briefing's blocks are all its windows' layout.
        s_bTakePcBlocks = bBriefing;
        if (s_bTakePcBlocks) {
            // Some of its blocks have a space before the bracket.
            static const char szPcBlock[] = "<Platform PC=\"True\"";
            pCur = ApplyMenuEdits(pCur, piSize, s_aPcLayoutBriefingEdits, SDL_arraysize(s_aPcLayoutBriefingEdits), pBuffer, szPcBlock);
            return ReplaceInPlatform(pCur, piSize, szPcBlock, PC_BRIEFING_TEXT_FRAME, "<GuiElement Template=\"Legend2\"", "/>",
                s_szPcLayoutBriefingTextLegend, pCur != pBuffer);
        }
        return PreparePcLayout(pCur, piSize, bFrontEnd, bInGame, pBuffer);
    }
    // Touch keeps the larger windows and the rows further apart.
    const bool bXenonRows = DiscIsXbox360() && !TouchControlsActive();
    if (bInGame) {
        if (const char *pCount = FindText(pCur, pCur + *piSize, s_szXenonSaveCount))
            pCur = ReplaceSpan(pCur, piSize, pCount, pCount + sizeof(s_szXenonSaveCount) - 1,
                bXenonRows ? s_szXenonSaveCountRows : s_szXenonSaveCountTouch, pCur != pBuffer);
    }
    if (bInGame && bXenonRows) {
        pCur = ApplyMenuEdits(pCur, piSize, s_aXenonIngameEdits, SDL_arraysize(s_aXenonIngameEdits), pBuffer);
        if (const char *pLegend = FindText(pCur, pCur + *piSize, s_szKeyWindowLegend))
            pCur = ReplaceSpan(pCur, piSize, pLegend, pLegend + sizeof(s_szKeyWindowLegend) - 1, s_szKeyWindowTallLegend, pCur != pBuffer);
        if (const char *pWindow = FindText(pCur, pCur + *piSize, s_szKeyWindow))
            pCur = ReplaceSpan(pCur, piSize, pWindow, pWindow + sizeof(s_szKeyWindow) - 1, s_szKeyWindowTall, pCur != pBuffer);
    }
    if (bFrontEnd) {
        pCur = bXenonRows ? ApplyMenuEdits(pCur, piSize, s_aXenonDifficultyEdits, SDL_arraysize(s_aXenonDifficultyEdits), pBuffer)
                          : ApplyMenuEdits(pCur, piSize, s_aPcDifficultyEdits, SDL_arraysize(s_aPcDifficultyEdits), pBuffer);
        pCur = ApplyMenuEdits(pCur, piSize, s_aXenonMainMenuEdits, SDL_arraysize(s_aXenonMainMenuEdits), pBuffer);
        pCur = ApplyMenuEdits(pCur, piSize, s_aXenonSaveLoadEdits, SDL_arraysize(s_aXenonSaveLoadEdits), pBuffer);
        if (bXenonRows)
            pCur = ApplyMenuEdits(pCur, piSize, s_aXenonSaveLoadRows, SDL_arraysize(s_aXenonSaveLoadRows), pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"SaveLoadLegend\">", "<Template Name=\"SaveLoadLegend2\">",
            "</Template>", s_szXenonFrontendSaveLoadLegends, pCur != pBuffer);
        pEnd = pCur + *piSize;
    }
    if (bFrontEnd || bInGame) {
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"Legend\">", "<Template Name=\"Legend6\">", "</Template>",
            bFrontEnd ? s_szPcFrontendLegends : s_szPcIngameLegends, pCur != pBuffer);
        return pCur;
    }
    if (bBriefing) {
        if (DiscIsXbox360() && Settings().bPcHudSize)
            return PrepareXenonBriefing(pCur, piSize, pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"Legend1\">", "<Template Name=\"Legend4\">", "</Template>",
            s_szPcBriefingLegends, pCur != pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, BRIEFING_TEXT_FRAME, "<GuiElement Template=\"Legend2\"", "/>",
            s_szBriefingTextLegend, pCur != pBuffer);
        // Buy Intel and Target Info share a 512-unit layout. The PC/360
        // panel is 140 wide, so leave a 3-unit gap to the centre (154..365)
        // on both sides. Shift its title too. Edit only the owned XML copy.
        if (pCur != pBuffer) {
            const auto move = [pCur, piSize](const char *from, const char *to) {
                const char *hit = pCur;
                while ((hit = FindText(hit, pCur + *piSize, from)) != 0) {
                    SDL_memcpy(pCur + (hit - pCur), to, SDL_strlen(to));
                    hit += SDL_strlen(from);
                }
            };
            move("X=\"32\" Y=\"121\"", "X=\"11\" Y=\"121\"");
            move("X=\"54\" Y=\"135\"", "X=\"33\" Y=\"135\"");
        }
        return pCur;
    }
    if (bPremiss) {
        s_bPcPremissLayout = !DiscIsXbox360();
        if (s_bPcPremissLayout) {
            // The PC installation's art (the Kruger Schmidt title is 543 wide)
            // fits only the PC's 640x480 windows, so all the PC's blocks are
            // taken; PortPcMenuCameraScale fits that page to the screen. The
            // PC's weapon list has no pad button for the details.
            s_bTakePcBlocks = true;
            if (const char *pSelector = FindText(pCur, pEnd, s_szPcWeaponSelector))
                pCur = ReplaceSpan(pCur, piSize, pSelector, pSelector + sizeof(s_szPcWeaponSelector) - 1, s_szPortWeaponSelector, pCur != pBuffer);
            return UsePcWindows() ? pCur : WidenTexts(pCur, piSize, pBuffer);
        }
        if (DiscIsXbox360()) {
            pCur = PrepareXenonPage(pCur, piSize, s_aXenonPremissSpans, SDL_arraysize(s_aXenonPremissSpans), pBuffer, &s_bXenonPremiss);
            if (s_bXenonPremiss)
                return ApplyMenuEdits(pCur, piSize, s_aXenonPremissSharedEdits, SDL_arraysize(s_aXenonPremissSharedEdits), pBuffer,
                    s_szXenonSharedPlatform);
        }
        pCur = ReplaceInPs2Platform(pCur, piSize, "<GuiElement Text=\"Buttons/Back\" Type=\"TextBlock\"",
            "Type=\"CheckForNonConcealableWeapons\"", "/>", s_szPcPremissWsLegend, pCur != pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"WeaponDetailsLegend\">",
            "<Template Name=\"WeaponDetailsLegend\">", "</Template>", s_szPcPremissDetailsLegend, pCur != pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"CustomWeaponLegend\">",
            "<Template Name=\"CustomWeaponLegend\">", "</Template>", s_szPcPremissCustomWeaponLegend, pCur != pBuffer);
        pCur = ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"UpgradeLegend\">",
            "<Template Name=\"ItemUpgradeLegend\">", "</Template>", s_szPcPremissUpgradeLegends, pCur != pBuffer);
        return pCur;
    }
    if (bPostmiss) {
        if (DiscIsXbox360()) {
            pCur = PrepareXenonPage(pCur, piSize, s_aXenonPostmissSpans, SDL_arraysize(s_aXenonPostmissSpans), pBuffer, &s_bXenonPostmiss);
            if (s_bXenonPostmiss)
                return pCur;
        }
        return ReplaceInPs2Platform(pCur, piSize, "<GuiElement X=\"140\" Y=\"420\" Type=\"TextBlock\" Text=\"LevelStats/LS_BACK\"",
            "Type=\"LevelCompletedBeforeLoadNextScene\"", "/>", s_szPcPostmissBreakdownFooter, pCur != pBuffer);
    }
    if (FindText(pCur, pEnd, "Name=\"SaveLoadDialogLegend\"") != 0) {
        pCur = ApplyMenuEdits(pCur, piSize, s_aXenonSaveLoadEdits, SDL_arraysize(s_aXenonSaveLoadEdits), pBuffer);
        if (bXenonRows)
            pCur = ApplyMenuEdits(pCur, piSize, s_aXenonSaveLoadRows, SDL_arraysize(s_aXenonSaveLoadRows), pBuffer);
        return ReplaceInPs2Platform(pCur, piSize, "<Template Name=\"SaveLoadDialogLegend\">",
            "<Template Name=\"SaveLoadLegend2\">", "</Template>", s_szPcSaveAndCLegends, pCur != pBuffer);
    }
    return pCur;
}

static char *PortPcMenuPrepareBlocks(char *pBuffer, int32 *piSize)
{
    char *pBox = AdjustCheckBoxOffset(pBuffer, piSize);
    char *pLeg = ReplacePs2Legends(pBox, piSize);
    if (pLeg != pBox && pBox != pBuffer)
        SDL_free(pBox);
    pBox = pLeg;
    FindBlocks(pBox, *piSize);
    // In PC-data mode, frontend.xml already has MainMenu's PC Exit Game entry
    // opening QuitGameMenu (taken by FindBlocks above). Only inject the direct
    // QuitGame entry when running from the PS2 disc.
    if (s_bPcDataMenus)
        return AddQuitToLauncher(pBox, piSize, pBuffer);
    // Exit Game goes after the main menu's Exit Profile entry; the main menu
    // is the window that has that entry (frontend.xml only).
    const char *pEnd = pBox + *piSize;
    const char *pAnchor = FindText(pBox, pEnd, s_szMainMenuAnchor);
    if (!pAnchor)
        return AddQuitToLauncher(pBox, piSize, pBuffer);
    const char *pInsert = pAnchor;
    while (pInsert < pEnd - 1 && !(pInsert[0] == '/' && pInsert[1] == '>'))
        pInsert++;
    if (pInsert >= pEnd - 1)
        return pBox;
    pInsert += 2;
    const size_t lInsert = SDL_strlen(s_szExitGame);
    char *pCopy = static_cast<char *>(SDL_malloc(static_cast<size_t>(*piSize) + lInsert));
    if (!pCopy)
        return pBox;
    const size_t lHead = static_cast<size_t>(pInsert - pBox);
    SDL_memcpy(pCopy, pBox, lHead);
    SDL_memcpy(pCopy + lHead, s_szExitGame, lInsert);
    SDL_memcpy(pCopy + lHead + lInsert, pInsert, static_cast<size_t>(pEnd - pInsert));
    *piSize += static_cast<int32>(lInsert);
    if (pBox != pBuffer)
        SDL_free(pBox);
    return AddQuitToLauncher(pCopy, piSize, pBuffer);
}

void PortPcMenuFinish(char *pParsed, char *pBuffer)
{
    if (pParsed != pBuffer)
        SDL_free(pParsed);
    s_lForcedDepth = 0;
}

int32 PortPcMenuBlock()
{
    const int32 lBlock = s_lBlock++;
    return lBlock < PC_BLOCKS_MAX ? static_cast<int32>(s_alBlockAction[lBlock]) : 0;
}

bool PortPcMenuElementStart(const char *pszName, const char *pszNameAttribute)
{
    if (s_lForcedDepth > 0) {
        s_lForcedDepth++;
        return true;
    }
    if (pszNameAttribute && Settings().bPcMouse && SDL_strcmp(pszName, "ButtonGraphicDefinition") == 0) {
        for (uint32 i = 0; i != SDL_arraysize(s_apszButtonGraphics); i++) {
            if (SDL_strcmp(pszNameAttribute, s_apszButtonGraphics[i]) == 0) {
                s_lForcedDepth = 1;
                return true;
            }
        }
        return false;
    }
    if (SDL_strcmp(pszName, "Template") != 0 || !pszNameAttribute)
        return false;
    for (uint32 i = 0; i != SDL_arraysize(s_apszTemplates); i++) {
        if (SDL_strcmp(pszNameAttribute, s_apszTemplates[i]) == 0) {
            s_lForcedDepth = 1;
            return true;
        }
    }
    return false;
}

bool PortPcMenuElementEnd()
{
    if (s_lForcedDepth <= 0)
        return false;
    s_lForcedDepth--;
    return true;
}

bool PortPcMenuXenonPremiss()
{
    return s_bXenonPremiss;
}

bool PortPcMenuXenonPostmiss()
{
    return s_bXenonPostmiss;
}

bool PortPcMenuPremissLayout()
{
    return s_bPcPremissLayout;
}

bool PortPcMenuOriginalLayout()
{
    return s_bPcLayout;
}

bool PortPcMenuXenonBriefing()
{
    return s_bXenonBriefing;
}
