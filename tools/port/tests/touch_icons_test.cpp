// Headless checks of icon selection and the actual ImGui texture used by the
// touch overlay. No GPU, game install or reference artwork is needed.
#include "engine/system/_sdl/touchicons.h"

using namespace TouchIcons;

static int failures;
#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            SDL_Log("FAIL %s:%d: %s", __FILE__, __LINE__, #expr); \
            ++failures; \
        } \
    } while (0)

static void TestSelection() {
    STouchContextSDL c = {};
    c.bReprisalLayout = true;
    // The Original layout alone has a separate Inventory button. Holding
    // Holster opens the inventory on the Reprisal layout.
    for (int id = 0; id <= TOUCH_BTN_LAYOUT_LAST; ++id) {
        CHECK((Button(ETouchButtonIdSDL(id), c, false) == Count) == (id == TOUCH_BTN_INVENTORY));
    }
    CHECK(Button(TOUCH_BTN_PICKUP, c, false) == Pickup);
    CHECK(Button(TOUCH_BTN_DROP, c, false) == Drop);
    CHECK(Button(TOUCH_BTN_SNEAK, c, false) == Crouch);
    CHECK(Button(TOUCH_BTN_INSTINCT, c, false) == Instinct);
    CHECK(Button(TOUCH_BTN_DISGUISE, c, false) == Disguise);
    CHECK(Button(TOUCH_BTN_THROW, c, false) == ThrowStart);
    CHECK(Button(TOUCH_BTN_RELOAD, c, false) == Reload);
    CHECK(Button(TOUCH_BTN_MAP, c, false) == Map);
    CHECK(Button(TOUCH_BTN_PAUSE, c, false) == Pause);
    CHECK(Button(TOUCH_BTN_ACTION, c, false) == Action);
    c.bMultiAction = true;
    CHECK(Button(TOUCH_BTN_ACTION, c, false) == ActionList);
    CHECK(Button(TOUCH_BTN_BRIEFING, c, false) == Journal);
    c.bJournalAlert = true;
    CHECK(Button(TOUCH_BTN_BRIEFING, c, false) == JournalAlert);
    c.bHasItem = c.bCanThrow = true;
    CHECK(Button(TOUCH_BTN_HOLSTER, c, false) == Ready);
    c.bRightHandOccupied = true;
    CHECK(Button(TOUCH_BTN_HOLSTER, c, false) == Holster);
    CHECK(Button(TOUCH_BTN_PLACE, c, false) == Place);
    c.bCanRetrieve = true;
    CHECK(Button(TOUCH_BTN_PLACE, c, false) == Retrieve);
    auto checkBoth = [&](Icon icon) {
        CHECK(Button(TOUCH_BTN_FIRE, c, false) == icon);
        CHECK(Button(TOUCH_BTN_FIRE_LEFT, c, false) == icon);
    };
    checkBoth(Punch);
    c.bHasFibreWire = true;
    checkBoth(Strangle);
    c.bHasFirearm = true;
    checkBoth(Fire);
    c.bHasRemote = true;
    checkBoth(Detonate);
    c.bHasSyringe = true;
    checkBoth(Inject);
    CHECK(Button(TOUCH_BTN_THROW, c, false) == ThrowStart);
    c.bIsThrowing = true;
    checkBoth(ThrowAttack);
    c.bHasCoin = true;
    checkBoth(Coin);
    CHECK(Button(TOUCH_BTN_THROW, c, false) == Coin);

    c = {};
    c.bScoped = true;
    CHECK(Button(TOUCH_BTN_ZOOM_IN, c, false) == FiveX);
    CHECK(Button(TOUCH_BTN_ZOOM_IN, c, true) == TwoX);
    // These controls never switch to a magnification number.
    CHECK(Button(TOUCH_BTN_MAP_ZOOM_IN, c, true) == ZoomIn);
    CHECK(Button(TOUCH_BTN_MAP_ZOOM_OUT, c, true) == ZoomOut);
    CHECK(Button(TOUCH_BTN_NEWS_ZOOM_IN, c, false) == ZoomIn);
    CHECK(Button(TOUCH_BTN_NEWS_ZOOM_OUT, c, false) == ZoomOut);
    CHECK(Button(TOUCH_BTN_CAMERA, c, false) == Scope);
    c.bBinoculars = true;
    CHECK(Button(TOUCH_BTN_CAMERA, c, false) == CloseBinoculars);
    CHECK(Button(TOUCH_BTN_ZOOM_IN, c, false) == ZoomIn);
    CHECK(Button(TOUCH_BTN_ZOOM_IN, c, true) == ZoomIn);
    c.bScoped = false;
    CHECK(Button(TOUCH_BTN_ZOOM_IN, c, true) == ZoomIn);
    CHECK(Button(TOUCH_BTN_ZOOM_OUT, c, false) == ZoomOut);
    c = {};
    c.bLastStand = true;
    checkBoth(Fire);
    CHECK(Button(TOUCH_BTN_PAUSE, c, false) == Count); // Skip

    CHECK(Navigation(TOUCH_BTN_LIST_UP) == MenuIcon::Up);
    CHECK(Navigation(TOUCH_BTN_LIST_DOWN) == MenuIcon::Down);
    CHECK(Navigation(TOUCH_BTN_MENU_UP) == MenuIcon::Up);
    CHECK(Navigation(TOUCH_BTN_MENU_DOWN) == MenuIcon::Down);
    CHECK(Navigation(TOUCH_BTN_MENU_LEFT) == MenuIcon::Left);
    CHECK(Navigation(TOUCH_BTN_MENU_RIGHT) == MenuIcon::Right);
    CHECK(Navigation(TOUCH_BTN_INV_PREV) == MenuIcon::Left);
    CHECK(Navigation(TOUCH_BTN_INV_NEXT) == MenuIcon::Right);
    CHECK(Navigation(TOUCH_BTN_LIST_CONFIRM) == MenuIcon::Label);
    CHECK(Navigation(TOUCH_BTN_LIST_CANCEL) == MenuIcon::Label);
}

static void TestPanels(ImDrawList *draw) {
    for (int i = 0; i <= int(MenuIcon::DeletePreset); ++i) {
        for (int press = 0; press <= 1; ++press) {
            const int start = draw->VtxBuffer.Size;
            DrawPanel(draw, ImVec2(10, 10), ImVec2(110, 50), MenuIcon(i), press != 0, .5f);
            CHECK(draw->VtxBuffer.Size > start);
            bool hasInk = false;
            for (int j = start; j < draw->VtxBuffer.Size; ++j) {
                const ImDrawVert &v = draw->VtxBuffer[j];
                CHECK(v.pos.x >= 9 && v.pos.x <= 111 && v.pos.y >= 9 && v.pos.y <= 51);
                CHECK((v.col >> IM_COL32_A_SHIFT) <= 128);
                if (v.pos.x > 45 && v.pos.x < 75)
                    hasInk = true;
            }
            CHECK(hasInk == (MenuIcon(i) != MenuIcon::Label));
        }
    }
}

static void TestAtlas() {
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1920, 1080);
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ImGui::NewFrame();
    // Force atlas growth after some controls have already been submitted.
    for (int i = 0; i < Count; ++i)
        CHECK(Draw(ImGui::GetForegroundDrawList(), Icon(i), ImVec2(80, 80), 70, White));
    ImGui::Render();

    ImGui::NewFrame();
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImTextureData *texture = io.Fonts->TexData;
    for (int i = 0; i < Count; ++i) {
        const Icon icon = Icon(i);
        const int start = draw->VtxBuffer.Size;
        const ImU32 tint = IM_COL32(255, 255, 255, 96);
        CHECK(Draw(draw, icon, ImVec2(100, 100), 56, tint));
        CHECK(draw->VtxBuffer.Size == start + 4);
        if (draw->VtxBuffer.Size != start + 4)
            continue;
        const ImDrawVert &v = draw->VtxBuffer[start];
        CHECK(v.col == tint && v.pos.x == 44 && v.pos.y == 44);
        const int left = SDL_roundf(v.uv.x * texture->Width);
        const int top = SDL_roundf(v.uv.y * texture->Height);
        auto pixel = [&](int x, int y) {
            return *static_cast<const ImU32 *>(texture->GetPixelsAt(left + x, top + y));
        };
        CHECK((pixel(0, 0) & IM_COL32_A_MASK) == 0);
        if (icon < Pause) {
            CHECK(pixel(70, 2) == White);
            CHECK(pixel(70, 9) == Panel);
        }
        if (icon == Scope)
            CHECK(pixel(70, 70) == Red);
        if (icon == Action || icon == ActionList) {
            CHECK(pixel(55, 39) == White);
            CHECK(pixel(101, 45) == (icon == ActionList ? White : Panel));
        }
        if (icon == JournalAlert)
            CHECK(pixel(150, 170) == Red && pixel(170, 170) == White && pixel(170, 205) == White);
        if (icon == Journal)
            CHECK(pixel(150, 170) != Red);
        if (icon == Pickup || icon == Drop)
            CHECK(pixel(121, 71) == Red);
        if (icon == ZoomIn || icon == ZoomOut)
            CHECK(pixel(70, 40) == (icon == ZoomIn ? White : Panel));
        if (icon == Map)
            CHECK(pixel(128, 72) == Panel);
        if (icon == Pause)
            CHECK(pixel(82, 120) == White && pixel(128, 120) == Panel);
        if (icon == StickThumb)
            CHECK(pixel(128, 128) == White);
        if (icon == CameraThumb || icon == MoveThumb)
            CHECK(pixel(128, 128) == IM_COL32(0, 0, 0, 255));
        if (icon == MoveThumb)
            CHECK(pixel(135, 62) == Grey);
    }
    TestPanels(draw);
    STouchButtonRectSDL edit = {};
    edit.eId = TOUCH_BTN_SNEAK;
    edit.fX = edit.fY = 100;
    edit.fW = edit.fH = 56;
    edit.fAlpha = 1;
    edit.bCircle = true;
    const int start = draw->VtxBuffer.Size;
    CHECK(DrawEditor(draw, edit, {}));
    CHECK(draw->VtxBuffer.Size > start + 4);
    CHECK(texture == io.Fonts->TexData);
    ImGui::Render();
    ImGui::DestroyContext();
}

int main() {
    TestSelection();
    TestAtlas();
    TestAtlas(); // The launcher and the game have independent lifetimes.
    return failures ? 1 : 0;
}
