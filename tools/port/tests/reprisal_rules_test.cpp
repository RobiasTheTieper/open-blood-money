// Unit tests for the arithmetic of Reprisal's gameplay rules
// (port/hitman3/hitman3/_sdl/reprisalrulessdl.h): the fibre wire's facing angle
// and rear sector, the last stand's head shots and draining health, the
// hot-swap's last round, busy movements, ammunition warnings and blood splats.

#include "hitman3/hitman3/_sdl/reprisalrulessdl.h"
#include "hitman3/characters/characterstate.h"
#include "engine/drawing/watersurface.h"
#include "engine/geomsbase/bloodeffects.h"
#include "engine/geomsbase/bloodlimit.h"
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

static bool Near(float a, float b, float fTolerance) {
    return fabsf(a - b) <= fTolerance;
}

static bool Same(const char *a, const char *b) {
    return a == b || (a && b && SDL_strcmp(a, b) == 0);
}

static void TestFacing() {
    CHECK(Near(ReprisalFacingAngle(0.0f, 5.0f, 0.0f, 1.0f), 0.0f, 0.01f));
    CHECK(Near(ReprisalFacingAngle(3.0f, 0.0f, 0.0f, 2.0f), 90.0f, 0.01f));
    CHECK(Near(ReprisalFacingAngle(0.0f, -1.0f, 0.0f, 1.0f), 180.0f, 0.01f));
    CHECK(Near(ReprisalFacingAngle(1.0f, 1.0f, 0.0f, 1.0f), 45.0f, 0.01f));
    // Zero vectors stay zero: a dot of 0, so 90 degrees.
    CHECK(Near(ReprisalFacingAngle(0.0f, 0.0f, 0.0f, 1.0f), 90.0f, 0.01f));
    CHECK(Near(ReprisalFacingAngle(1.0f, 0.0f, 0.0f, 0.0f), 90.0f, 0.01f));
    // Classic's 45 and Enhanced's 90.
    CHECK(ReprisalFacingAngle(1.0f, 1.01f, 0.0f, 1.0f) <= 45.0f);
    CHECK(ReprisalFacingAngle(1.0f, 0.99f, 0.0f, 1.0f) > 45.0f);
    CHECK(ReprisalFacingAngle(1.0f, 0.0f, 0.0f, 1.0f) <= 90.0f);
    CHECK(ReprisalFacingAngle(1.0f, -0.01f, 0.0f, 1.0f) > 90.0f);
}

static void TestRearSector() {
    // A sector of 120: 47 at least 120 degrees round from the target's front.
    CHECK(ReprisalInRearSector(120.0f, 120.0f));
    CHECK(ReprisalInRearSector(-180.0f, 120.0f));
    CHECK(!ReprisalInRearSector(119.9f, 120.0f));
    CHECK(!ReprisalInRearSector(-60.0f, 120.0f));
    CHECK(ReprisalInRearSector(91.0f, 180.0f));
}

static void TestLastStand() {
    CHECK(ReprisalLastStandHeadshots(0) == 1);
    CHECK(ReprisalLastStandHeadshots(1) == 1);
    CHECK(ReprisalLastStandHeadshots(2) == 2);
    CHECK(ReprisalLastStandHeadshots(3) == 3);
    CHECK(ReprisalLastStandHealth(0.0f, 2.0f) == 100);
    CHECK(ReprisalLastStandHealth(1.0f, 2.0f) == 50);
    CHECK(ReprisalLastStandHealth(1.5f, 3.0f) == 50);
    CHECK(ReprisalLastStandHealth(2.0f, 2.0f) == 0);
    CHECK(ReprisalLastStandHealth(0.019f, 2.0f) == 100);
}

static void TestHotSwap() {
    CHECK(ReprisalHotSwapLastRound(1, 12, 0));
    CHECK(ReprisalHotSwapLastRound(0, 12, 0));
    CHECK(!ReprisalHotSwapLastRound(2, 12, 0));
    CHECK(!ReprisalHotSwapLastRound(1, 12, 1));
    // The infinite clip's 999 rounds never start it.
    CHECK(!ReprisalHotSwapLastRound(999, 12, 0));
}

static void TestBusy() {
    static const uint32 s_alBusy[] = { 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 23 };
    for (uint32 i = 0; i < SDL_arraysize(s_alBusy); i++)
        CHECK(ReprisalBusyMovement(s_alBusy[i]));
    static const uint32 s_alFree[] = { 0, 6, 7, 8, 9, 16, 21, 22, 24, 31, 100 };
    for (uint32 i = 0; i < SDL_arraysize(s_alFree); i++)
        CHECK(!ReprisalBusyMovement(s_alFree[i]));
}

static void TestAmmoWarning() {
    bool bPulse = true;
    CHECK(Same(ReprisalAmmoWarningRule(false, true, 0, 0, false, false, &bPulse), "RELOADING") && !bPulse);
    CHECK(ReprisalAmmoWarningRule(false, false, 0, 0, false, false, &bPulse) == 0);
    // Empty, with rounds to reload: RELOAD pulsing only without auto reload.
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 12, 0, true, false, &bPulse), "RELOAD") && bPulse);
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 12, 0, true, true, &bPulse), "RELOAD") && !bPulse);
    // Empty with nothing left: NO AMMO pulsing, whatever the magazine.
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 12, 0, false, true, &bPulse), "NO AMMO") && bPulse);
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 2, 0, false, true, &bPulse), "NO AMMO") && bPulse);
    // A quarter or less left.
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 12, 3, true, true, &bPulse), "RELOAD") && !bPulse);
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 12, 3, false, true, &bPulse), "LOW AMMO") && !bPulse);
    CHECK(ReprisalAmmoWarningRule(true, false, 12, 4, false, true, &bPulse) == 0);
    // Three rounds or fewer never ask for a reload, but warn of LOW AMMO.
    CHECK(ReprisalAmmoWarningRule(true, false, 2, 0, true, false, &bPulse) == 0);
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 2, 0, true, true, &bPulse), 0));
    CHECK(Same(ReprisalAmmoWarningRule(true, false, 3, 0, false, true, &bPulse), "NO AMMO"));
    CHECK(ReprisalAmmoWarningRule(true, false, 4, 1, true, true, &bPulse) && !bPulse);
}

static void TestBloodSplatLimit() {
    CHECK(BloodLimit::FromChoice(0) == 0);
    CHECK(BloodLimit::FromChoice(1) == 32);
    CHECK(BloodLimit::FromChoice(2) == 64);
    CHECK(BloodLimit::FromChoice(3) == BloodLimit::MaxSplats);
    CHECK(BloodLimit::FromChoice(4) == 0);

    struct MockPrims {
        uint32 calls;
        uint32 GetActiveNrTriangles(uint32 prim) {
            ++calls;
            CHECK(prim != 0);
            return prim;
        }
    } control = {};
    float coordinates[24] = {};
    float *uv = coordinates;
    CHECK(BloodMarkTriangles(&control, 1, true, uv) == 1);
    uv += 6;
    CHECK(BloodMarkTriangles(&control, 0, false, uv) == 0);
    CHECK(uv == coordinates + 6 && control.calls == 1);
    CHECK(BloodMarkTriangles(&control, 2, false, uv) == 0);
    CHECK(uv == coordinates + 18 && control.calls == 2);
    CHECK(BloodMarkTriangles(&control, 1, true, uv) == 1);
    uv = nullptr;
    CHECK(BloodMarkTriangles(&control, 0, false, uv) == 0 && control.calls == 3);
    CHECK(BloodLimit::EvictOldest(15, 0, 16));
    CHECK(!BloodLimit::EvictOldest(14, 0, 16));

    // Saving a partially filled queue must not bring back expired splats.
    uint8 active[BloodLimit::MaxPrims] = {};
    active[63] = 17;
    active[0] = 3;
    CHECK(BloodLimit::SaveIndex(0, 63, 1, 64, active) == 17);
    CHECK(BloodLimit::SaveIndex(1, 63, 1, 64, active) == 3);
    CHECK(BloodLimit::SaveIndex(2, 63, 1, 64, active) == -1);
    CHECK(BloodLimit::SaveIndex(0, 4, 4, 64, active) == -1);

    // A full queue wraps through zero. The save gets only the newest 16,
    // in creation order even when their storage slots were recycled.
    for (int choice = 1; choice <= 3; ++choice) {
        const uint32 limit = BloodLimit::FromChoice(choice);
        const uint32 capacity = limit * 2;
        CHECK(!BloodLimit::EvictOldest(limit - 1, limit, capacity));
        CHECK(BloodLimit::EvictOldest(limit, limit, capacity));
        const uint32 read = limit + 5;
        for (uint32 i = 0; i < limit; ++i)
            active[(read + i) % capacity] = static_cast<uint8>(limit - 1 - i);
        for (int i = 0; i < 16; ++i)
            CHECK(BloodLimit::SaveIndex(i, read, 5, capacity, active) == 15 - i);
    }
}

static void TestCharacterState() {
    const int slots[3] = {};
    CHECK(OutfitAccessoryCount(slots, -1) == 0);
    CHECK(OutfitAccessoryCount(slots, 0) == 0);
    CHECK(OutfitAccessoryCount(slots, 1) == 1);
    CHECK(OutfitAccessoryCount(slots, 3) == 3);
    CHECK(OutfitAccessoryCount(slots, 4) == 3);
    CHECK(OutfitAccessoryCount(slots, 127) == 3);
    for (int i = 0; i <= 1; ++i) {
        const bool preference = i != 0;
        CHECK(WireAutoCrouch(-1, preference) == preference);
        CHECK(!WireAutoCrouch(0, preference));
        CHECK(WireAutoCrouch(1, preference));
        CHECK(WireAutoCrouch(2, preference));
    }
}

static void TestWaterSurface() {
    const SWaterSurface sea = { -1580, -496, 357, 15000, 15000 };
    const float above[] = { 3970, -316, 507 };
    const float seabed[] = { 3970, -735, 507 };
    const float dock[] = { 3970, -397, 507 };
    const float shore[] = { 3970, -496, 357 };
    const float outside[] = { 3970, -500, 300 };
    const float beyond[] = { 3970, -735, 300 };
    CHECK(CrossesWaterSurface(sea, above, seabed));
    CHECK(CrossesWaterSurface(sea, seabed, above));
    CHECK(!CrossesWaterSurface(sea, above, dock));
    CHECK(CrossesWaterSurface(sea, above, shore));
    CHECK(!CrossesWaterSurface(sea, above, outside));
    CHECK(CrossesWaterSurface(sea, above, beyond));
    CHECK(!CrossesWaterSurface(sea, outside, seabed));
}

static void TestWaterSheets() {
    const SWaterSurface sea = { -1580, -496, 357, 15000, 15000 };
    // M00's Fakewaterplanen01: 24,000 units wide, rising 463 to the horizon.
    const float centre[] = { 4441, -230, 8760 };
    const float half[] = { 12215, 232, 10455 };
    CHECK(IsSheetOverWater(sea, centre, half, 50));
    const float under[] = { 4441, -300, 8760 };
    CHECK(!IsSheetOverWater(sea, under, half, 50));
    const float high[] = { 4441, -100, 8760 };
    CHECK(!IsSheetOverWater(sea, high, half, 50));
    const float away[] = { 30000, -230, 8760 };
    CHECK(!IsSheetOverWater(sea, away, half, 50));
    // A wall standing in the water, and a crate floating on it.
    const float wall[] = { 200, 300, 5 };
    CHECK(!IsSheetOverWater(sea, centre, wall, 50));
    const float crateCentre[] = { 4441, -430, 8760 };
    const float crate[] = { 50, 50, 50 };
    CHECK(!IsSheetOverWater(sea, crateCentre, crate, 50));
    // M00's two sea tiles; the second one's object is turned half a circle.
    CHECK(WaterPatchStart(1022, -665, 15000, false) == 357);
    CHECK(WaterPatchStart(82, 970, 15000, true) == -15888);
}

static void TestBoneMarks() {
    const float bone[] = { 0, 0, -1, 0, 1, 0, 1, 0, 0, 10, 20, 30 };
    const float point[] = { 2, 3, 5 };
    const float direction[] = { 1, -0.01f, 0 };
    float hit[3], shot[3], center[3];
    TransformBoneMark(hit, shot, bone, point, direction);
    CHECK(hit[0] == 15 && hit[1] == 23 && hit[2] == 28);
    CHECK(shot[0] == 0 && shot[1] == -0.01f && shot[2] == -1);
    const float cloth[] = { 12, 21, 28 };
    const float front[] = { 0, 1, 0 };
    const float back[] = { 0, -1, 0 };
    const float empty[] = { 0, 0, 0 };
    CHECK(ProjectBoneMark(center, hit, shot, cloth, front));
    CHECK(center[0] == hit[0] && center[1] == cloth[1] && center[2] == hit[2]);
    CHECK(!ProjectBoneMark(center, hit, shot, cloth, back));
    CHECK(!ProjectBoneMark(center, hit, shot, cloth, empty));
    CHECK(!ProjectBoneMark(center, hit, shot, point, front));
}

static void TestBloodEffects() {
    const float dock[] = { -1000.0f, -4000.0f, -2900.0f };
    const float railing[] = { -1000.0f, -3935.969f, -2900.0f };
    const float seam[] = { -1000.0f, -4001.0f, -2900.0f };
    const float wall[] = { -997.0f, -4000.0f, -2900.0f };
    CHECK(BloodProjectionOnSurface(dock, dock, BloodSplatterDepth));
    CHECK(BloodProjectionOnSurface(dock, seam, BloodSplatterDepth));
    CHECK(!BloodProjectionOnSurface(dock, railing, BloodSplatterDepth));
    CHECK(!BloodProjectionOnSurface(dock, wall, BloodSplatterDepth));
    CHECK(BloodProjectionOnSurface(dock, wall, BoneMarkDepth));
    CHECK(!BloodProjectionOnSurface(dock, railing, BoneMarkDepth));
    const float angle = BoneMarkAngle(123, 2, 4);
    CHECK(angle >= 0.0f && angle < 6.2831853f);
    CHECK(BoneMarkAngle(123, 2, 4) == angle);
    CHECK(BoneMarkAngle(124, 2, 4) != angle);
    CHECK(BloodSlideMultiplier(0.0f) == 1.0f);
    for (int fps = 30; fps <= 120; fps *= 2) {
        float slide = 1.0f;
        for (int frame = 0; frame < fps; ++frame)
            slide *= BloodSlideMultiplier(1.0f / fps);
        CHECK(Near(slide, powf(0.99f, 60.0f), 1e-5f));
    }
}

int main(int, char **) {
    TestFacing();
    TestRearSector();
    TestLastStand();
    TestHotSwap();
    TestBusy();
    TestAmmoWarning();
    TestBloodSplatLimit();
    TestCharacterState();
    TestWaterSurface();
    TestWaterSheets();
    TestBoneMarks();
    TestBloodEffects();
    SDL_Log("reprisal rules: %d checks, %d failures", static_cast<int>(s_lChecks), static_cast<int>(s_lFailures));
    return s_lFailures ? 1 : 0;
}
