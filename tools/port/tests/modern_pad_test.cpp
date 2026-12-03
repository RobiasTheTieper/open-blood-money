// Unit tests for the modern controller layout's translator (SModernPadSDL,
// sysinputsdl.h): Feral's "Modern (Enhanced Camera)" layout laid over the PS2 pad.
// Buttons are named by the PS2 slot they are bound to (default bindings: LT is
// left2's, RT right2's, LB left1's, RB right1's, A cross's, B circle's, X square's,
// Y triangle's, View select's, RS rightstick's).

#include "engine/system/_sdl/sysinputsdl.h"
#include <SDL3/SDL.h>

static int32 s_lChecks = 0;
static int32 s_lFailures = 0;

#define CHECK(expr) \
    do { \
        s_lChecks++; \
        if (!(expr)) { \
            s_lFailures++; \
            SDL_Log("FAIL %s:%d: %s", __FILE__, __LINE__, #expr); \
        } \
    } while (0)

// One game frame of about 33 ms.
static const uint64 FRAME_MS = 33;

struct SPad {
    SModernPadSDL Pad;
    SModernPadContextSDL Context;
    SModernPadOutputSDL Out;
    bool abPhysical[PAD_BUTTON_COUNT];
    uint64 lNowMs;
    uint32 lRequests;

    SPad() {
        Pad.Reset();
        SDL_zero(Context);
        SDL_zero(Out);
        SDL_zeroa(abPhysical);
        lNowMs = 1000;
        lRequests = 0;
        Context.bGameplay = true;
    }
    // Advances one frame; returns the frame's output. Requests collect.
    const SModernPadOutputSDL &Frame() {
        lNowMs += FRAME_MS;
        Pad.Step(abPhysical, Context, lNowMs, &Out);
        lRequests |= Out.lRequests;
        return Out;
    }
    void Frames(int32 lCount) {
        for (int32 i = 0; i < lCount; i++)
            Frame();
    }
    void Press(int32 lButton) { abPhysical[lButton] = true; }
    void Let(int32 lButton) { abPhysical[lButton] = false; }
    uint32 TakeRequests() {
        const uint32 l = lRequests;
        lRequests = 0;
        return l;
    }
    // Frames until the button's output falls, counting the frames it stayed down.
    int32 FramesDown(int32 lButton, int32 lLimit = 30) {
        int32 lDown = Out.abPad[lButton] ? 1 : 0;
        for (int32 i = 0; i < lLimit; i++) {
            if (!Frame().abPad[lButton])
                return lDown;
            lDown++;
        }
        return lDown;
    }
};

static bool Quiet(const SModernPadOutputSDL &Out) {
    for (int32 i = 0; i < PAD_BUTTON_COUNT; i++) {
        if (Out.abPad[i])
            return false;
    }
    return !Out.bFocus && !Out.bInstinct && !Out.bSprint;
}

// Menus: the plain mapping, right1 and right2 swapped (RT fires).
static void TestPlainInMenus() {
    SPad P;
    P.Context.bGameplay = false;
    P.Frame();
    P.Press(PAD_CROSS);
    P.Press(PAD_CIRCLE);
    P.Press(PAD_RIGHT2);
    P.Press(PAD_RIGHT1);
    P.Press(PAD_LEFT2);
    P.Press(PAD_TRIANGLE);
    P.Press(PAD_SELECT);
    P.Press(PAD_UP);
    const SModernPadOutputSDL &Out = P.Frame();
    CHECK(Out.abPad[PAD_CROSS]);
    CHECK(Out.abPad[PAD_CIRCLE]);
    CHECK(Out.abPad[PAD_RIGHT1]);
    CHECK(Out.abPad[PAD_RIGHT2]);
    CHECK(Out.abPad[PAD_LEFT2]);
    CHECK(Out.abPad[PAD_TRIANGLE]);
    CHECK(Out.abPad[PAD_SELECT]);
    CHECK(Out.abPad[PAD_UP]);
    CHECK(!Out.bFocus && !Out.bWalk);
    P.Let(PAD_RIGHT2);
    CHECK(!P.Frame().abPad[PAD_RIGHT1]);
    CHECK(P.Out.abPad[PAD_RIGHT2]);
    CHECK(P.TakeRequests() == 0);
}

// LT frames the weapon and never opens the map; RT fires.
static void TestAimAndFire() {
    SPad P;
    P.Press(PAD_LEFT2);
    for (int32 i = 0; i < 20; i++) {
        P.Frame();
        CHECK(!P.Out.abPad[PAD_LEFT2]);
        CHECK(P.Out.bFocus);
    }
    P.Let(PAD_LEFT2);
    for (int32 i = 0; i < 10; i++) {
        P.Frame();
        CHECK(!P.Out.abPad[PAD_LEFT2]);
        CHECK(!P.Out.bFocus);
    }
    // A quick tap does not open the map either.
    P.Press(PAD_LEFT2);
    P.Frame();
    P.Let(PAD_LEFT2);
    for (int32 i = 0; i < 10; i++)
        CHECK(!P.Frame().abPad[PAD_LEFT2]);
    P.Press(PAD_RIGHT2);
    CHECK(P.Frame().abPad[PAD_RIGHT1]);
    CHECK(!P.Out.abPad[PAD_RIGHT2]);
    P.Let(PAD_RIGHT2);
    CHECK(!P.Frame().abPad[PAD_RIGHT1]);
    CHECK(P.TakeRequests() == 0);
}

// The game's side of a throw, one frame: L3 held 0.7 s starts the wind-up
// (ZHM3InputControl::UpdateBaseActions with a controller); letting go throws,
// unless the layout called it off.
struct SThrowGame {
    uint64 lDownMs;
    bool bDown;
    bool bThrown;
    bool bCancelled;
    SThrowGame() : lDownMs(0), bDown(false), bThrown(false), bCancelled(false) {}
    void Frame(SPad &P) {
        P.Frame();
        const bool bThrowButton = P.Out.abPad[PAD_LEFTSTICK];
        if (bThrowButton && !bDown)
            lDownMs = P.lNowMs;
        if (bThrowButton && P.lNowMs - lDownMs >= 700)
            P.Context.bThrowing = true;
        if (!bThrowButton && P.Context.bThrowing) {
            P.Context.bThrowing = false;
            if (!P.Out.bThrowCancel && !bCancelled) {
                bThrown = true;
                P.Context.bThrowable = false;
            }
        }
        if (P.Out.bThrowCancel)
            bCancelled = true;
        if (bThrowButton && !bDown && !P.Out.bThrowCancel)
            bCancelled = false;
        bDown = bThrowButton;
    }
};

// Something throwable in hand: LT winds up (L3 held, ThrowItem) and RT
// throws; LT let go first calls it off; RT alone winds up and throws on release.
// L3 never goes up before THROW_MIN_MS, a throw waits
// for the game's wind-up, and RT never fires.
static void TestThrow() {
    SPad P;
    P.Context.bThrowable = true;
    // LT held, then RT: wind up, then throw once wound up.
    SThrowGame G;
    P.Press(PAD_LEFT2);
    for (int32 i = 0; i < 40; i++) {
        G.Frame(P);
        CHECK(P.Out.abPad[PAD_LEFTSTICK] && P.Out.bFocus && !P.Out.bThrowCancel);
    }
    CHECK(P.Context.bThrowing);
    P.Press(PAD_RIGHT2);
    G.Frame(P);
    CHECK(!P.Out.abPad[PAD_LEFTSTICK] && !P.Out.abPad[PAD_RIGHT1]);
    CHECK(G.bThrown);
    P.Let(PAD_RIGHT2);
    P.Let(PAD_LEFT2);
    for (int32 i = 0; i < 10; i++) {
        G.Frame(P);
        CHECK(!P.Out.abPad[PAD_LEFTSTICK] && !P.Out.bThrowCancel && !P.Out.abPad[PAD_RIGHT1]);
    }
    // LT let go first, wound up or not: the throw is called off.
    for (int32 lHold = 3; lHold <= 40; lHold += 37) {
        SPad Q;
        SThrowGame H;
        Q.Context.bThrowable = true;
        const uint64 lStart = Q.lNowMs + FRAME_MS;
        Q.Press(PAD_LEFT2);
        for (int32 i = 0; i < lHold; i++)
            H.Frame(Q);
        Q.Let(PAD_LEFT2);
        H.Frame(Q);
        CHECK(Q.Out.bThrowCancel);
        while (Q.Out.abPad[PAD_LEFTSTICK])
            H.Frame(Q);
        CHECK(Q.lNowMs - lStart >= SModernPadSDL::THROW_MIN_MS);
        CHECK(!H.bThrown && Q.Context.bThrowable);
    }
    // RT tapped alone: L3 held until the game winds up, then thrown.
    {
        SPad Q;
        SThrowGame H;
        Q.Context.bThrowable = true;
        Q.Press(PAD_RIGHT2);
        H.Frame(Q);
        Q.Let(PAD_RIGHT2);
        int32 lFrames = 0;
        while (!H.bThrown && lFrames < 100) {
            H.Frame(Q);
            CHECK(!Q.Out.abPad[PAD_RIGHT1] && !Q.Out.bThrowCancel && !Q.Out.bFocus);
            lFrames++;
        }
        CHECK(H.bThrown);
        CHECK(lFrames * FRAME_MS >= 700 + SModernPadSDL::THROW_CHARGE_MS - FRAME_MS * 2);
    }
    // The game never winding up: L3 lets go after THROW_WAIT_MS.
    {
        SPad Q;
        Q.Context.bThrowable = true;
        Q.Press(PAD_RIGHT2);
        Q.Frame();
        Q.Let(PAD_RIGHT2);
        int32 lFrames = 0;
        while (Q.Frame().abPad[PAD_LEFTSTICK] && lFrames < 200)
            lFrames++;
        CHECK(lFrames * FRAME_MS <= SModernPadSDL::THROW_WAIT_MS + FRAME_MS);
    }
    // A menu opening during a wind-up calls it off.
    P.Context.bThrowable = true;
    P.Press(PAD_LEFT2);
    P.Frames(15);
    P.Context.bGameplay = false;
    CHECK(P.Frame().bThrowCancel);
    P.Let(PAD_LEFT2);
    P.Context.bGameplay = true;
    P.Frames(10);
    CHECK(!P.Out.abPad[PAD_LEFTSTICK]);
    // Without anything throwable RT fires and LT only frames.
    P.Context.bThrowable = false;
    P.Press(PAD_LEFT2);
    P.Press(PAD_RIGHT2);
    P.Frame();
    CHECK(P.Out.abPad[PAD_RIGHT1] && !P.Out.abPad[PAD_LEFTSTICK] && P.Out.bFocus);
    P.Let(PAD_LEFT2);
    P.Let(PAD_RIGHT2);
    CHECK(Quiet(P.Frame()));
    CHECK(P.TakeRequests() == 0);
}

// A scoped weapon: LT looks through the scope and letting go leaves it.
static void TestScope() {
    SPad P;
    P.Context.bSniperWeapon = true;
    P.Context.bFirearm = true;
    P.Press(PAD_LEFT2);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_SCOPE_IN);
    P.Context.bScope = true;
    P.Frames(5);
    CHECK(P.TakeRequests() == 0);
    // D-pad up and down zoom while scoped.
    P.Press(PAD_UP);
    CHECK(P.Frame().abPad[PAD_UP]);
    CHECK(!P.Out.abPad[PAD_SQUARE]);
    P.Let(PAD_UP);
    CHECK(!P.Frame().abPad[PAD_UP]);
    P.Press(PAD_DOWN);
    CHECK(P.Frame().abPad[PAD_DOWN]);
    CHECK(!P.Out.abPad[PAD_TRIANGLE]);
    P.Let(PAD_DOWN);
    P.Frame();
    P.Let(PAD_LEFT2);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_SCOPE_OUT);
    // B leaves the scope too.
    P.Press(PAD_CIRCLE);
    P.Frame();
    P.Let(PAD_CIRCLE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_SCOPE_OUT);
    // B leaves the binoculars by letting go of square (ScopeHolster).
    P.Context.bScope = false;
    P.Context.bBinoculars = true;
    P.Press(PAD_CIRCLE);
    P.Frame();
    P.Let(PAD_CIRCLE);
    CHECK(P.Frame().abPad[PAD_SQUARE]);
    CHECK(P.FramesDown(PAD_SQUARE) * FRAME_MS < 200);
}

// LB sprints instead of crouching; the stick walks otherwise.
static void TestSprint() {
    SPad P;
    P.Frame();
    CHECK(P.Out.bWalk && !P.Out.bSprint);
    P.Press(PAD_LEFT1);
    for (int32 i = 0; i < 10; i++) {
        P.Frame();
        CHECK(P.Out.bSprint);
        CHECK(!P.Out.abPad[PAD_LEFT1]);
    }
    P.Let(PAD_LEFT1);
    CHECK(!P.Frame().bSprint);
    // Held into gameplay from a menu, LB still sprints and never crouches.
    P.Context.bGameplay = false;
    P.Press(PAD_LEFT1);
    CHECK(P.Frame().abPad[PAD_LEFT1]);
    P.Context.bGameplay = true;
    CHECK(!P.Frame().abPad[PAD_LEFT1]);
    CHECK(P.Out.bSprint);
    P.Let(PAD_LEFT1);
    P.Frame();

    const float fDeadZone = 0.2f;
    float fX = 1.0f, fY = 0.0f;
    ModernPadShapeStick(&fX, &fY, false, fDeadZone);
    // After the dead zone the walk stays below the run threshold of 0.6.
    const float fAfter = (fX - fDeadZone) / (1.0f - fDeadZone);
    CHECK(fAfter > 0.5f && fAfter < 0.6f);
    fX = 0.3f;
    fY = 0.0f;
    ModernPadShapeStick(&fX, &fY, false, fDeadZone);
    CHECK(fX == 0.3f);
    fX = 0.0f;
    fY = -0.5f;
    ModernPadShapeStick(&fX, &fY, true, fDeadZone);
    CHECK(SDL_fabsf(fY + 1.0f) < 0.0001f && fX == 0.0f);
    fX = 0.1f;
    fY = 0.0f;
    ModernPadShapeStick(&fX, &fY, true, fDeadZone);
    CHECK(fX == 0.1f);
}

// View: tapped, the map (left2 with right2 up); held, the objectives once.
static void TestView() {
    SPad P;
    P.Press(PAD_SELECT);
    P.Frame();
    CHECK(!P.Out.abPad[PAD_SELECT] && !P.Out.abPad[PAD_LEFT2]);
    P.Let(PAD_SELECT);
    P.Frame();
    CHECK(P.Out.abPad[PAD_LEFT2]);
    CHECK(!P.Out.abPad[PAD_RIGHT2]);
    CHECK(!P.Out.abPad[PAD_SELECT]);
    CHECK(P.FramesDown(PAD_LEFT2) * FRAME_MS < 200);

    P.Press(PAD_SELECT);
    int32 lSelect = 0;
    for (int32 i = 0; i < 40; i++) {
        P.Frame();
        lSelect += P.Out.abPad[PAD_SELECT] ? 1 : 0;
        CHECK(!P.Out.abPad[PAD_LEFT2]);
    }
    CHECK(lSelect > 0 && lSelect * FRAME_MS < 200);
    P.Let(PAD_SELECT);
    for (int32 i = 0; i < 10; i++) {
        P.Frame();
        CHECK(!P.Out.abPad[PAD_LEFT2] && !P.Out.abPad[PAD_SELECT]);
    }

    // A reload and the map at once take turns, so Map sees right2 up.
    P.Press(PAD_RIGHT1);
    P.Press(PAD_SELECT);
    P.Frame();
    P.Let(PAD_RIGHT1);
    P.Let(PAD_SELECT);
    bool bMap = false, bReload = false;
    for (int32 i = 0; i < 20; i++) {
        P.Frame();
        CHECK(!(P.Out.abPad[PAD_LEFT2] && P.Out.abPad[PAD_RIGHT2]));
        bMap |= P.Out.abPad[PAD_LEFT2];
        bReload |= P.Out.abPad[PAD_RIGHT2];
    }
    CHECK(bMap && bReload);

    // In the map, View closes it and B backs out (ZW_CANCEL).
    P.Context.bGameplay = false;
    P.Context.bMapOpen = true;
    P.Press(PAD_SELECT);
    P.Frames(15);
    P.Let(PAD_SELECT);
    CHECK(P.Frame().abPad[PAD_LEFT2]);
    P.Frames(5);
    P.Press(PAD_CIRCLE);
    CHECK(P.Frame().abPad[PAD_TRIANGLE]);
    CHECK(!P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CIRCLE);
    P.Frames(5);
    CHECK(Quiet(P.Out));
}

// RS toggles crouching; a menu, cut sequence or death lets go of it.
static void TestCrouch() {
    SPad P;
    P.Press(PAD_RIGHTSTICK);
    P.Frame();
    P.Let(PAD_RIGHTSTICK);
    for (int32 i = 0; i < 10; i++) {
        P.Frame();
        CHECK(P.Out.abPad[PAD_LEFT1]);
        CHECK(!P.Out.abPad[PAD_RIGHTSTICK]);
    }
    // The inventory or a list keeps it.
    P.Context.bGameplay = false;
    P.Context.bInventoryOpen = true;
    CHECK(P.Frame().abPad[PAD_LEFT1]);
    P.Context.bGameplay = true;
    P.Context.bInventoryOpen = false;
    P.Press(PAD_RIGHTSTICK);
    CHECK(!P.Frame().abPad[PAD_LEFT1]);
    P.Let(PAD_RIGHTSTICK);
    CHECK(!P.Frame().abPad[PAD_LEFT1]);
    P.Press(PAD_RIGHTSTICK);
    P.Frame();
    P.Let(PAD_RIGHTSTICK);
    CHECK(P.Frame().abPad[PAD_LEFT1]);
    // The pause menu.
    P.Context.bGameplay = false;
    CHECK(!P.Frame().abPad[PAD_LEFT1]);
    P.Context.bGameplay = true;
    CHECK(!P.Frame().abPad[PAD_LEFT1]);
}

// D-up holsters, D-down drops: short presses the game reads as fasttap and tap.
static void TestDpad() {
    SPad P;
    P.Press(PAD_UP);
    P.Frame();
    CHECK(P.Out.abPad[PAD_SQUARE]);
    CHECK(!P.Out.abPad[PAD_UP]);
    const int32 lSquare = P.FramesDown(PAD_SQUARE);
    CHECK(lSquare >= 1 && lSquare * FRAME_MS < 200);
    // Holding D-up does nothing more.
    for (int32 i = 0; i < 20; i++)
        CHECK(!P.Frame().abPad[PAD_SQUARE] && !P.Out.abPad[PAD_UP]);
    P.Let(PAD_UP);
    P.Frame();
    P.Press(PAD_DOWN);
    CHECK(P.Frame().abPad[PAD_TRIANGLE]);
    CHECK(!P.Out.abPad[PAD_DOWN]);
    CHECK(P.FramesDown(PAD_TRIANGLE) * FRAME_MS < 200);
    P.Let(PAD_DOWN);
    P.Frame();
    // Quick taps, even faster than a pulse, each reach the game as a press.
    for (uint64 lTapMs = 2; lTapMs <= 3 * FRAME_MS; lTapMs += 15) {
        SPad Q;
        Q.Frame();
        int32 lEdges = 0;
        bool bWas = false;
        for (int32 i = 0; i < 60; i++) {
            const bool bTap = i < 12 && (i % 4) == 0;
            if (bTap)
                Q.Press(PAD_DOWN);
            Q.lNowMs += bTap ? lTapMs : 0;
            Q.Frame();
            Q.Let(PAD_DOWN);
            if (Q.Out.abPad[PAD_TRIANGLE] && !bWas)
                lEdges++;
            bWas = Q.Out.abPad[PAD_TRIANGLE];
        }
        CHECK(lEdges == 3);
        CHECK(!bWas);
    }
    // Two taps on consecutive frames still give two presses.
    SPad R;
    R.Frame();
    int32 lEdges = 0;
    bool bWas = false;
    for (int32 i = 0; i < 20; i++) {
        if (i == 0 || i == 2)
            R.Press(PAD_DOWN);
        R.Frame();
        R.Let(PAD_DOWN);
        if (R.Out.abPad[PAD_TRIANGLE] && !bWas)
            lEdges++;
        bWas = R.Out.abPad[PAD_TRIANGLE];
    }
    CHECK(lEdges == 2);
    CHECK(!bWas);
}

// D-left or D-right opens the inventory at once (INPUT_MODERN_INVENTORY), holding
// square meanwhile; D-left and D-right turn it; A takes the item, B leaves it
// unchanged; square never stays held.
static void TestInventory() {
    SPad P;
    P.Press(PAD_LEFT);
    P.Frame();
    CHECK(P.Out.abPad[PAD_SQUARE]);
    CHECK(!P.Out.abPad[PAD_LEFT]);
    CHECK(P.TakeRequests() == INPUT_MODERN_INVENTORY);
    P.Frames(4);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    P.Let(PAD_LEFT);
    P.Frames(2);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    // The inventory opens (InventoryMenuOpen fired after 0.2 s).
    P.Context.bGameplay = false;
    P.Context.bInventoryOpen = true;
    P.Frames(30);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    P.Press(PAD_RIGHT);
    CHECK(P.Frame().abPad[PAD_RIGHT]);
    P.Let(PAD_RIGHT);
    CHECK(!P.Frame().abPad[PAD_RIGHT]);
    P.Press(PAD_LEFT);
    CHECK(P.Frame().abPad[PAD_LEFT]);
    P.Let(PAD_LEFT);
    P.Frame();
    // A: let go of square, no cross.
    P.Press(PAD_CROSS);
    P.Frame();
    CHECK(!P.Out.abPad[PAD_SQUARE]);
    CHECK(!P.Out.abPad[PAD_CROSS] && !P.Out.abPad[PAD_CIRCLE]);
    P.Context.bInventoryOpen = false;
    P.Context.bGameplay = true;
    P.Frames(10);
    CHECK(!P.Out.abPad[PAD_CROSS] && !P.Out.abPad[PAD_SQUARE]);
    P.Let(PAD_CROSS);
    P.Frames(2);
    CHECK(Quiet(P.Out));
    CHECK(P.TakeRequests() == 0);

    // B: a cancel request; square stays held (letting go would take the item)
    // until the inventory has closed, and the request repeats until then.
    P.Press(PAD_RIGHT);
    P.Frames(8);
    CHECK(P.TakeRequests() == INPUT_MODERN_INVENTORY);
    P.Let(PAD_RIGHT);
    P.Context.bGameplay = false;
    P.Context.bInventoryOpen = true;
    P.Frames(3);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    P.Press(PAD_CIRCLE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    CHECK(P.Out.abPad[PAD_SQUARE] && !P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CIRCLE);
    P.Frames(3);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    CHECK(P.TakeRequests() == 0);
    P.Frames(4);
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    CHECK(P.Out.abPad[PAD_SQUARE]);
    P.Context.bInventoryOpen = false;
    P.Context.bGameplay = true;
    CHECK(!P.Frame().abPad[PAD_SQUARE]);
    P.Frames(15);
    CHECK(Quiet(P.Out));
    CHECK(P.TakeRequests() == 0);

    // A while the cancel waits takes the item after all.
    P.Press(PAD_LEFT);
    P.Frames(8);
    P.Let(PAD_LEFT);
    P.Context.bGameplay = false;
    P.Context.bInventoryOpen = true;
    P.Frame();
    P.Press(PAD_CIRCLE);
    P.Frame();
    P.Let(PAD_CIRCLE);
    CHECK(P.Frame().abPad[PAD_SQUARE]);
    P.Press(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_SQUARE]);
    CHECK(!P.Out.abPad[PAD_CROSS]);
    P.Let(PAD_CROSS);
    P.Context.bInventoryOpen = false;
    P.Context.bGameplay = true;
    P.Frames(3);
    CHECK(Quiet(P.Out));
    P.TakeRequests();

    // An inventory that does not open lets go of square.
    P.Press(PAD_LEFT);
    P.Frame();
    P.Let(PAD_LEFT);
    int32 lHeld = 0;
    for (int32 i = 0; i < 60; i++)
        lHeld += P.Frame().abPad[PAD_SQUARE] ? 1 : 0;
    CHECK(!P.Out.abPad[PAD_SQUARE]);
    CHECK(lHeld * FRAME_MS >= 200 && lHeld * FRAME_MS <= 800);

    // An inventory the game opened by itself (no ammo): A presses and lets go of square.
    P.Context.bGameplay = false;
    P.Context.bInventoryOpen = true;
    P.Frame();
    CHECK(!P.Out.abPad[PAD_SQUARE]);
    P.Press(PAD_CROSS);
    CHECK(P.Frame().abPad[PAD_SQUARE]);
    CHECK(P.FramesDown(PAD_SQUARE) * FRAME_MS < 200);
    P.Let(PAD_CROSS);
    P.Frame();

    // The pause menu while it opens lets go.
    P.Context.bGameplay = true;
    P.Context.bInventoryOpen = false;
    P.Press(PAD_RIGHT);
    CHECK(P.Frame().abPad[PAD_SQUARE]);
    P.Context.bGameplay = false;
    CHECK(!P.Frame().abPad[PAD_SQUARE]);
    P.Let(PAD_RIGHT);
    P.Frame();
    CHECK(Quiet(P.Out));
}

// RB: tapped, reload (right2) on release; held, Instinct and never right2.
static void TestReloadInstinct() {
    SPad P;
    P.Press(PAD_RIGHT1);
    P.Frame();
    CHECK(!P.Out.abPad[PAD_RIGHT2] && !P.Out.abPad[PAD_RIGHT1]);
    P.Frame();
    P.Let(PAD_RIGHT1);
    CHECK(P.Frame().abPad[PAD_RIGHT2]);
    CHECK(!P.Out.bInstinct);
    CHECK(P.FramesDown(PAD_RIGHT2) * FRAME_MS < 200);

    P.Press(PAD_RIGHT1);
    bool bInstinct = false;
    for (int32 i = 0; i < 30; i++) {
        P.Frame();
        CHECK(!P.Out.abPad[PAD_RIGHT2]);
        bInstinct |= P.Out.bInstinct;
    }
    CHECK(bInstinct && P.Out.bInstinct);
    P.Let(PAD_RIGHT1);
    for (int32 i = 0; i < 10; i++) {
        P.Frame();
        CHECK(!P.Out.abPad[PAD_RIGHT2]);
        CHECK(!P.Out.bInstinct);
    }
    // Instinct stops when a menu opens.
    P.Press(PAD_RIGHT1);
    P.Frames(15);
    CHECK(P.Out.bInstinct);
    P.Context.bGameplay = false;
    CHECK(!P.Frame().bInstinct);
    P.Context.bGameplay = true;
    CHECK(!P.Frame().bInstinct);
    P.Let(PAD_RIGHT1);
    P.Frames(5);
    CHECK(Quiet(P.Out));
}

// A tapped asks the GUI to interact or pick up (INPUT_MODERN_INTERACT, which
// never drags); held, cross (or circle) holds the list it opens; B closes the
// list without a choice.
static void TestInteract() {
    SPad P;
    P.Context.bHasAction = true;
    P.Context.bHasPickup = true;
    P.Press(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_CROSS]);
    CHECK(!P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_CROSS]);
    CHECK(P.TakeRequests() == INPUT_MODERN_INTERACT);

    P.Context.bHasAction = false;
    P.Press(PAD_CROSS);
    P.Frames(3);
    CHECK(!P.Out.abPad[PAD_CROSS] && !P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_CIRCLE]);
    CHECK(P.TakeRequests() == INPUT_MODERN_INTERACT);
    // Not in a menu.
    P.Context.bGameplay = false;
    P.Press(PAD_CROSS);
    P.Frame();
    P.Context.bGameplay = true;
    P.Let(PAD_CROSS);
    P.Frame();
    CHECK(P.TakeRequests() == 0);

    // Held: the action list opens and stays open while A is held; D-pad chooses.
    P.Context.bHasAction = true;
    P.Press(PAD_CROSS);
    P.Frames(8);
    CHECK(!P.Out.abPad[PAD_CROSS]);
    P.Frames(4);
    CHECK(P.Out.abPad[PAD_CROSS]);
    P.Context.bGameplay = false;
    P.Context.bListOpen = true;
    P.Frames(3);
    CHECK(P.Out.abPad[PAD_CROSS]);
    P.Press(PAD_DOWN);
    CHECK(P.Frame().abPad[PAD_DOWN]);
    CHECK(!P.Out.abPad[PAD_TRIANGLE]);
    P.Let(PAD_DOWN);
    P.Press(PAD_UP);
    CHECK(P.Frame().abPad[PAD_UP]);
    CHECK(!P.Out.abPad[PAD_SQUARE]);
    P.Let(PAD_UP);
    P.Frame();
    // Letting go of A chooses (ActionMenuClose).
    P.Let(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_CROSS]);
    P.Context.bGameplay = true;
    P.Context.bListOpen = false;
    P.Frames(3);

    // B in the list: a cancel. Cross stays held (letting go would choose) until
    // the list has closed, even if A is let go first; then A is quiet until pressed
    // again.
    P.Press(PAD_CROSS);
    P.Frames(12);
    P.Context.bGameplay = false;
    P.Context.bListOpen = true;
    P.Frame();
    P.Press(PAD_CIRCLE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    CHECK(P.Out.abPad[PAD_CROSS] && !P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CROSS);
    CHECK(P.Frame().abPad[PAD_CROSS]);
    P.Press(PAD_CROSS);
    P.Frames(8);
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    P.Context.bGameplay = true;
    P.Context.bListOpen = false;
    for (int32 i = 0; i < 20; i++)
        CHECK(!P.Frame().abPad[PAD_CROSS]);
    P.Let(PAD_CIRCLE);
    P.Let(PAD_CROSS);
    P.Frames(3);
    CHECK(Quiet(P.Out));
    CHECK(P.TakeRequests() == 0);

    // The same with the pickup list, which A holds open with circle.
    P.Context.bHasAction = false;
    P.Press(PAD_CROSS);
    P.Frames(12);
    CHECK(P.Out.abPad[PAD_CIRCLE]);
    P.Context.bGameplay = false;
    P.Context.bListOpen = true;
    P.Press(PAD_CIRCLE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    CHECK(P.Out.abPad[PAD_CIRCLE] && !P.Out.abPad[PAD_CROSS]);
    P.Context.bGameplay = true;
    P.Context.bListOpen = false;
    CHECK(!P.Frame().abPad[PAD_CIRCLE]);
    P.Let(PAD_CIRCLE);
    P.Let(PAD_CROSS);
    P.Frames(3);
    CHECK(Quiet(P.Out));
    P.Context.bHasAction = true;

    // B in a container list cancels too.
    P.Context.bGameplay = false;
    P.Context.bContainerOpen = true;
    P.Press(PAD_CIRCLE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_CANCEL);
    CHECK(!P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CIRCLE);
    P.Frame();
    // A in the container list is cross (ContainerMenuClose).
    P.Press(PAD_CROSS);
    CHECK(P.Frame().abPad[PAD_CROSS]);
    P.Let(PAD_CROSS);
    CHECK(!P.Frame().abPad[PAD_CROSS]);
}

// B: tapped, drops a body or human shield; held, drags a body. Y held takes
// clothes; X tapped is melee, held places or retrieves.
static void TestHolds() {
    SPad P;
    // B tapped with nothing to drop: nothing at all.
    P.Press(PAD_CIRCLE);
    P.Frame();
    P.Let(PAD_CIRCLE);
    for (int32 i = 0; i < 5; i++)
        CHECK(Quiet(P.Frame()));
    CHECK(P.TakeRequests() == 0);
    P.Context.bDragOrShield = true;
    P.Press(PAD_CIRCLE);
    P.Frame();
    CHECK(!P.Out.abPad[PAD_TRIANGLE] && !P.Out.abPad[PAD_CIRCLE]);
    P.Let(PAD_CIRCLE);
    CHECK(P.Frame().abPad[PAD_TRIANGLE]);
    CHECK(P.FramesDown(PAD_TRIANGLE) * FRAME_MS < 200);
    P.Context.bDragOrShield = false;
    // B held.
    P.Press(PAD_CIRCLE);
    P.Frames(8);
    CHECK(P.TakeRequests() == 0);
    P.Frames(3);
    CHECK(P.TakeRequests() == INPUT_MODERN_DRAG);
    P.Frames(20);
    CHECK(P.TakeRequests() == 0);
    P.Let(PAD_CIRCLE);
    P.Frames(3);
    CHECK(Quiet(P.Out) && P.TakeRequests() == 0);
    // In a closet B leaves through its exit entry, as A.
    P.Context.bCloset = true;
    P.Press(PAD_CIRCLE);
    P.Frame();
    P.Let(PAD_CIRCLE);
    CHECK(P.Frame().abPad[PAD_CROSS]);
    CHECK(P.FramesDown(PAD_CROSS) * FRAME_MS < 200);
    P.Context.bCloset = false;

    // Y.
    P.Press(PAD_TRIANGLE);
    for (int32 i = 0; i < 20; i++)
        CHECK(!P.Frame().abPad[PAD_TRIANGLE]);
    CHECK(P.TakeRequests() == INPUT_MODERN_CLOTHES);
    P.Let(PAD_TRIANGLE);
    P.Frame();
    P.Press(PAD_TRIANGLE);
    P.Frame();
    P.Let(PAD_TRIANGLE);
    P.Frames(3);
    CHECK(Quiet(P.Out) && P.TakeRequests() == 0);

    // X held.
    P.Press(PAD_SQUARE);
    for (int32 i = 0; i < 20; i++)
        CHECK(!P.Frame().abPad[PAD_SQUARE]);
    CHECK(P.TakeRequests() == INPUT_MODERN_PLACE);
    P.Let(PAD_SQUARE);
    P.Frames(3);
    CHECK(Quiet(P.Out) && P.TakeRequests() == 0);
    // X tapped with a melee entry.
    P.Context.bHasMelee = true;
    P.Press(PAD_SQUARE);
    P.Frame();
    P.Let(PAD_SQUARE);
    P.Frame();
    CHECK(P.TakeRequests() == INPUT_MODERN_MELEE);
    CHECK(!P.Out.abPad[PAD_RIGHT1]);
    P.Context.bHasMelee = false;
    // Without one, unarmed: fire for a moment (a swing or push).
    P.Press(PAD_SQUARE);
    P.Frame();
    P.Let(PAD_SQUARE);
    CHECK(P.Frame().abPad[PAD_RIGHT1]);
    const int32 lFire = P.FramesDown(PAD_RIGHT1);
    CHECK(lFire >= 2 && lFire * FRAME_MS < 200);
    CHECK(P.TakeRequests() == 0);
    // With a firearm: nothing.
    P.Context.bFirearm = true;
    P.Press(PAD_SQUARE);
    P.Frame();
    P.Let(PAD_SQUARE);
    for (int32 i = 0; i < 5; i++)
        CHECK(Quiet(P.Frame()));
    CHECK(P.TakeRequests() == 0);
}

// A button held from a menu into gameplay stays quiet; leaving gameplay lets go
// of everything; holds do not fire outside gameplay.
static void TestNothingStuck() {
    SPad P;
    P.Context.bGameplay = false;
    P.Press(PAD_CIRCLE);
    P.Press(PAD_TRIANGLE);
    P.Press(PAD_LEFT2);
    CHECK(P.Frame().abPad[PAD_CIRCLE]);
    P.Context.bGameplay = true;
    P.Frames(20);
    CHECK(Quiet(P.Out));
    CHECK(P.TakeRequests() == 0);
    P.Let(PAD_CIRCLE);
    P.Let(PAD_TRIANGLE);
    P.Let(PAD_LEFT2);
    P.Frame();

    P.Context.bHasAction = true;
    P.Press(PAD_CROSS);
    P.Press(PAD_LEFT2);
    P.Press(PAD_RIGHT2);
    P.Press(PAD_SQUARE);
    P.Frame();
    // A waits to tell a tap from a hold.
    CHECK(!P.Out.abPad[PAD_CROSS] && P.Out.abPad[PAD_RIGHT1] && P.Out.bFocus);
    // The pause menu: A let go after it is no tap.
    P.Context.bGameplay = false;
    P.Frame();
    CHECK(!P.Out.abPad[PAD_CROSS] && !P.Out.bFocus);
    // RT keeps its plain meaning (right1) everywhere.
    CHECK(P.Out.abPad[PAD_RIGHT1]);
    P.Frames(20);
    CHECK(P.TakeRequests() == 0);
    P.Context.bGameplay = true;
    P.Frames(3);
    CHECK(!P.Out.abPad[PAD_CROSS] && !P.Out.bFocus);
    P.Let(PAD_CROSS);
    P.Let(PAD_LEFT2);
    P.Let(PAD_RIGHT2);
    P.Let(PAD_SQUARE);
    P.Frames(3);
    CHECK(Quiet(P.Out));
    CHECK(P.TakeRequests() == 0);

    // Reset (the pad removed) lets go of everything.
    P.Press(PAD_RIGHTSTICK);
    P.Frame();
    P.Let(PAD_RIGHTSTICK);
    P.Press(PAD_RIGHT);
    P.Frame();
    CHECK(P.Out.abPad[PAD_LEFT1] && P.Out.abPad[PAD_SQUARE]);
    P.Pad.Reset();
    SDL_zeroa(P.abPhysical);
    CHECK(Quiet(P.Frame()));
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    TestPlainInMenus();
    TestAimAndFire();
    TestThrow();
    TestScope();
    TestSprint();
    TestView();
    TestCrouch();
    TestDpad();
    TestInventory();
    TestReloadInstinct();
    TestInteract();
    TestHolds();
    TestNothingStuck();
    SDL_Log("modern pad: %d checks, %d failures", s_lChecks, s_lFailures);
    return s_lFailures ? 1 : 0;
}
