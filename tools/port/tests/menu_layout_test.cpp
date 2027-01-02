// Exercise the menu reader and weapon page transforms without game data or a GPU.
#include "engine/drawing/old/_sdl/gpusdl.h"
#include "engine/drawing/old/_sdl/zoldviewsdl.h"
#include "engine/globals/globals.h"
#include "engine/system/_sdl/clisdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/sysinputsdl.h"
#include "engine/system/_sdl/touchcontrolssdl.h"
#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "engine/zwindows/xmlinterface/system/xmlguisystem.h"
#include "hitman3/gui/_sdl/menuportsdl.h"
#include "hitman3/gui/_sdl/pchudsdl.h"

static bool s_bPcData = true;
static bool s_bXbox;
static bool s_bOriginal;
static SSettingsSDL s_Settings;
static SCliOptions s_Cli;
static SGpuViewSDL s_View;
static float s_fHeight;
static int s_iFailures;

bool PcDataActive() { return s_bPcData; }
bool DiscIsXbox360() { return s_bXbox; }
bool GpuOriginalUiScale() { return s_bOriginal; }
bool TouchControlsActive() { return false; }
bool TouchControlsTablet() { return false; }
bool InputHasMouse() { return true; }
bool InputHasKeyboard() { return true; }
SSettingsSDL &Settings() { return s_Settings; }
const SCliOptions &CliOptions() { return s_Cli; }

ZGameData *g_pGameData = nullptr;
ZSysInterface *g_pSysInterface = nullptr;
IWindowInterface *ZXMLGUISystem::GetTopWindow() { return nullptr; }
void ZGEOM::GetPos(float *) const {}
float PortHudEdgeShift() { return 0; }
const SGpuViewSDL &GpuView() { return s_View; }
SDL_FPoint GpuSafeUiScale() { return { 1, 1 }; }
float GpuDesktopUiScale() { return 1; }
bool GpuHudArea(float *left, float *width, float *pixelsW, float *pixelsH) {
    *left = 0;
    *width = GPU_TARGET_WIDTH;
    *pixelsW = s_fHeight * 4 / 3;
    *pixelsH = s_fHeight;
    return true;
}

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            SDL_Log("line %d: %s", __LINE__, #expr); \
            ++s_iFailures; \
        } \
    } while (0)

// The reader returns counted bytes, possibly pointing into the original buffer.
static void Read(char *xml, char *out = nullptr, size_t capacity = 0) {
    int32 size = static_cast<int32>(SDL_strlen(xml));
    char *parsed = PortPcMenuPrepare(xml, &size);
    if (out && capacity) {
        CHECK(static_cast<size_t>(size) < capacity);
        out[0] = 0;
        if (static_cast<size_t>(size) < capacity) {
            SDL_memcpy(out, parsed, size);
            out[size] = 0;
        }
    }
    PortPcMenuFinish(parsed, xml);
}

static char s_Frontend[] =
    R"(<Platform PS2="True"><Template Name="Window" W="512" H="448"/></Platform>)"
    R"(<Platform PC="True"><Template Name="Window" W="1024" H="768"/></Platform>)"
    R"(<Window Name="MainMenu" Template="Window"/>)";

static void ProfileLayout() {
    s_bXbox = false;
    s_bOriginal = true;
    Settings().bPcHudSize = true;
    Read(s_Frontend);
    CHECK(PortPcMenuOriginalLayout());
    CHECK(PortPcMenuBlock() == -1);
    CHECK(PortPcMenuBlock() == 1);

    Settings().bPcHudSize = false;
    Read(s_Frontend);
    CHECK(!PortPcMenuOriginalLayout());
    CHECK(PortPcMenuBlock() == 0);
    CHECK(PortPcMenuBlock() == 0);
    // Neither do the prompts, which ask this.
    CHECK(!PortPcPixelSize());

    // The PC weapon art still needs its own page, and its text now goes
    // through the PS2 formatter's 0.8 width multiplier.
    char weapons[] = R"(<Window Name="WeaponSelectMenu"><GuiElement Width="80"/></Window>)";
    char out[128];
    Read(weapons, out, sizeof(out));
    CHECK(PortPcMenuPremissLayout());
    CHECK(SDL_strstr(out, R"(Width="100")"));
}

static void ResultsLayout() {
    // The results are read without the files that have the PC's windows, after
    // a mission in which the UI scale may have changed.
    char results[] =
        R"(<Platform PS2="True"><Window Name="MissionBreakdown" W="640"/></Platform>)"
        R"(<Platform PC="True"><Window Name="MissionBreakdown" W="1024"/></Platform>)";
    s_bXbox = false;
    s_bOriginal = false;
    Settings().bPcHudSize = true;
    Read(s_Frontend);
    CHECK(!PortPcMenuOriginalLayout());
    Read(results);
    CHECK(!PortPcMenuOriginalLayout());
    const int32 blocks[] = { PortPcMenuBlock(), PortPcMenuBlock() };
    s_bOriginal = true;
    Read(results);
    CHECK(PortPcMenuOriginalLayout());
    // The blocks taken do not depend on it.
    CHECK(PortPcMenuBlock() == blocks[0]);
    CHECK(PortPcMenuBlock() == blocks[1]);
    s_bOriginal = false;
    Read(results);
    CHECK(!PortPcMenuOriginalLayout());
    // Another file leaves the windows that are open alone.
    s_bOriginal = true;
    char other[] = R"(<Window Name="InventoryMenu"/>)";
    Read(other);
    CHECK(!PortPcMenuOriginalLayout());
}

static void WeaponSelector() {
    char xml[] =
        R"(<Window Name="WeaponSelectMenu">)"
        R"(<Platform PS2="True"><GuiElement Type="WeaponSelector" X="21" ActivateDetails="Circle"/></Platform>)"
        R"(<Platform PC="True" XBOX="True"><GuiElement Type="WeaponSelector" X="41"/></Platform>)"
        R"(<Platform XENON="True"><GuiElement Type="WeaponSelector" X="88" Y="136"/></Platform></Window>)";
    s_bXbox = true;
    s_bOriginal = false;
    Settings().bPcHudSize = true;
    char out[1024];
    Read(xml, out, sizeof(out));
    CHECK(PortPcMenuXenonPremiss());
    CHECK(PortPcMenuBlock() == -1);
    CHECK(PortPcMenuBlock() == -1);
    CHECK(PortPcMenuBlock() == 1);
    CHECK(SDL_strstr(out, R"(<GuiElement Type="WeaponSelector" X="21" ActivateDetails="Circle"/>)"));
    CHECK(SDL_strstr(out, R"(<GuiElement Type="WeaponSelector" X="20.5"/>)"));
    const char *xenon = SDL_strstr(out, R"(<Platform XENON="True">)");
    CHECK(xenon && SDL_strstr(xenon, R"(ActivateDetails="Circle")"));
    CHECK(PortMenuIsXenonPage("WeaponDetailsMenu"));

    s_bPcData = s_bXbox = false;
    Read(xml);
    CHECK(!PortMenuIsXenonPage("WeaponDetailsMenu"));
    CHECK(!PortPcMenuPremissLayout());
    s_bPcData = true;
}

static void SwitchBriefing() {
    char xml[] =
        R"(<Platform PC="True"><Template Name="HM3Briefing" W="640" H="480"/></Platform>)"
        R"(<Platform XENON="True"><Template Name="HM3Briefing" W="1280" H="720"/></Platform>)";
    s_bXbox = true;
    s_bOriginal = false;
    Settings().bPcHudSize = true;
    Read(xml);
    CHECK(PortPcMenuXenonBriefing());
    CHECK(PortMenuIsXenonPage("MissionBriefing"));
    CHECK(!PortPcMenuOriginalLayout());
    // Loading an unrelated menu must not forget the current briefing.
    Read(s_Frontend);
    CHECK(PortPcMenuXenonBriefing());
    s_bXbox = false;
    s_bOriginal = true;
    Read(s_Frontend);
    Read(xml);
    CHECK(PortPcMenuOriginalLayout());
    CHECK(!PortPcMenuXenonBriefing());
    CHECK(!PortMenuIsXenonPage("MissionBriefing"));
    CHECK(PortPcMenuBlock() == 1);
    CHECK(PortPcMenuBlock() == -1);
}

static void ResizePreview() {
    char xml[] = R"(<Platform PC="True"><Window Name="WeaponSelectMenu" W="640" H="480"/></Platform>)";
    s_bXbox = false;
    s_bOriginal = true;
    Settings().bPcHudSize = true;
    Read(xml);
    CHECK(PortPcMenuPremissLayout());
    CHECK(!PortPcMenuXenonPremiss());
    s_View.fWidth = GPU_TARGET_WIDTH;
    s_fHeight = 480;
    // The preview is left of centre on a 640x480 page. Resize the same
    // view twice, without reopening the menu or rounding its coordinates.
    const SMenuViewportSDL weapon = { 16, 104, 256, 344 };
    const SMenuViewportSDL ordinary = {};
    uint32 rect[4] = {};
    CHECK(!ordinary.Scaled(rect));
    CHECK(weapon.Scaled(rect));
    CHECK(rect[0] == 64 && rect[1] == 112 && rect[2] == 256 && rect[3] == 336);
    s_fHeight = 960;
    CHECK(weapon.Scaled(rect));
    CHECK(rect[0] == 160 && rect[1] == 168 && rect[2] == 256 && rect[3] == 280);
    s_fHeight = 480;
    CHECK(weapon.Scaled(rect));
    CHECK(rect[0] == 64 && rect[1] == 112 && rect[2] == 256 && rect[3] == 336);
    s_fHeight = 1080;
    s_bOriginal = false;
    CHECK(weapon.Scaled(rect) && rect[0] == 64 && rect[1] == 112);
    // With pc_hud_size off the Original scale does not shrink the page.
    s_bOriginal = true;
    Settings().bPcHudSize = false;
    CHECK(!PortPcPixelSize());
    CHECK(weapon.Scaled(rect) && rect[0] == 64 && rect[1] == 112);
    Settings().bPcHudSize = true;
    CHECK(PortPcPixelSize());
    CHECK(weapon.Scaled(rect) && rect[0] != 64);
}

static void WeaponClip() {
    // On a 1080p display the panel occupies only the centre 640x480.
    // The template label above it must fall outside the clip, but the
    // whole panel, including the part beyond the PS2 page, must fit.
    s_bOriginal = true;
    s_View.fWidth = GPU_TARGET_WIDTH * 4.0f / 3.0f;
    s_fHeight = 1080;
    const uint32 view[] = { 0, 0, GPU_TARGET_WIDTH, GPU_TARGET_HEIGHT };
    int32 clip[] = { 0, 511, 0, 447 };
    PortPcWeaponPageScissor(view, clip);
    CHECK(clip[0] == 142 && clip[1] == 369 && clip[2] == 124 && clip[3] == 323);
    s_bOriginal = false;
    int32 full[] = { 0, 511, 0, 447 };
    PortPcWeaponPageScissor(view, full);
    CHECK(full[0] == 0 && full[1] == 511 && full[2] == 0 && full[3] == 447);
    s_bOriginal = true;
    Settings().bPcHudSize = false;
    PortPcWeaponPageScissor(view, full);
    CHECK(full[0] == 0 && full[1] == 511 && full[2] == 0 && full[3] == 447);
    Settings().bPcHudSize = true;
}

int main() {
    Settings().lVersion = GAME_VERSION_PC;
    ProfileLayout();
    ResultsLayout();
    WeaponSelector();
    SwitchBriefing();
    ResizePreview();
    WeaponClip();
    return s_iFailures ? 1 : 0;
}
