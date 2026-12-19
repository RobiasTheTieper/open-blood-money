#include "engine/system/_sdl/pcdata/pcpadglyphs.h"
#include "engine/system/_sdl/pcdata/pcdata.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/zwindows/zttfont.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Four rows of 64px cells. UVs are signed bytes in units of 1/128.
enum {
    ICON_CELL = 64,
    ICON_WIDTH = 512,
    ICON_HEIGHT = 256,
    ICON_COLUMNS = ICON_WIDTH / ICON_CELL,
    ICON_LEVELS = 4,
    ICON_SAMPLES = 4,            // per side, per texel
    ICON_UV_W = 128 / ICON_COLUMNS,
    ICON_UV_H = 128 * ICON_CELL / ICON_HEIGHT
};

enum EIconCell {
    CELL_CIRCLE,
    CELL_SQUARE,
    CELL_TRIANGLE,
    CELL_CROSS,
    CELL_START,
    CELL_A,
    CELL_B,
    CELL_X,
    CELL_Y,
    CELL_UP,
    CELL_DOWN,
    CELL_LEFT,
    CELL_RIGHT,
    CELL_MENU,
    CELL_VIEW,
    CELL_LB,
    CELL_RB,
    CELL_LT,
    CELL_RT,
    CELL_LS,
    CELL_RS,
    CELL_L1,
    CELL_R1,
    CELL_L2,
    CELL_R2,
    CELL_L3,
    CELL_R3,
    CELL_COUNT
};
static_assert(CELL_COUNT <= ICON_COLUMNS * ICON_HEIGHT / ICON_CELL, "pad icon atlas full");

struct SColor {
    float r, g, b;
};

// PlayStation symbol palette.
static const SColor s_aSymbolColors[CELL_START] = {
    { 0.87f, 0.38f, 0.33f },     // circle
    { 0.83f, 0.45f, 0.64f },     // square
    { 0.27f, 0.72f, 0.66f },     // triangle
    { 0.54f, 0.60f, 0.90f }      // cross
};

struct SVec {
    float x, y;
};

static float Length(float x, float y)
{
    return sqrtf(x * x + y * y);
}

static float SegmentDistance(SVec p, SVec a, SVec b)
{
    const float fDx = b.x - a.x;
    const float fDy = b.y - a.y;
    float t = ((p.x - a.x) * fDx + (p.y - a.y) * fDy) / (fDx * fDx + fDy * fDy);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return Length(p.x - a.x - t * fDx, p.y - a.y - t * fDy);
}

static float Edge(SVec p, SVec a, SVec b)
{
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
}

static bool InTriangle(SVec p, const SVec *pCorners)
{
    const float e0 = Edge(p, pCorners[0], pCorners[1]);
    const float e1 = Edge(p, pCorners[1], pCorners[2]);
    const float e2 = Edge(p, pCorners[2], pCorners[0]);
    return (e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f) || (e0 <= 0.0f && e1 <= 0.0f && e2 <= 0.0f);
}

static float TriangleOutline(SVec p, const SVec *pCorners)
{
    float d = SegmentDistance(p, pCorners[0], pCorners[1]);
    const float d1 = SegmentDistance(p, pCorners[1], pCorners[2]);
    const float d2 = SegmentDistance(p, pCorners[2], pCorners[0]);
    d = d1 < d ? d1 : d;
    return d2 < d ? d2 : d;
}

static float Saturate(float value)
{
    return value < 0 ? 0 : (value > 1 ? 1 : value);
}

static float SmoothStep(float edge0, float edge1, float value)
{
    const float t = Saturate((value - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

// The shapes below were measured on the retail icons: the 360's font
// pages (31 by 32 texels) and the PS2's (16 by 16), scaled to a cell.
// q is in cell texels from the centre, so one 360 texel is two units.

// The 360 icons' coverage: opaque to radius 29, then a soft edge that
// the font page clips at the sides.
static float XenonEdge(float distance)
{
    return 1.0f - SmoothStep(28.8f, 35.3f, distance);
}

// One bowl of B, in 360 texels: a bar closed by a half circle.
static bool Bowl(SVec t, float top, float bottom, float right)
{
    const float radius = (bottom - top) * 0.5f;
    const float dx = t.x - (right - radius);
    return t.y > top && t.y < bottom && Length(dx > 0 ? dx : 0, t.y - top - radius) < radius;
}

// The 360's black lettering, in texels of its 31 by 32 icon.
static bool FaceLetter(uint32 cell, SVec t)
{
    if (t.y < 6.2f || t.y > 27.0f)
        return false;
    switch (cell) {
    case CELL_A: {
        const float x = fabsf(t.x - 15.6f);
        const float side = 2.16f + 0.38f * (t.y - 6.2f);
        return x < side && (x > side - 4.1f || (t.y > 18.7f && t.y < 22.2f));
    }
    case CELL_B:
        if (t.x < 7.2f)
            return false;
        return t.x < 11.2f || (Bowl(t, 6.2f, 17.95f, 23.93f) && !Bowl(t, 9.7f, 14.53f, 19.96f)) ||
            (Bowl(t, 14.53f, 27.0f, 24.65f) && !Bowl(t, 17.95f, 23.55f, 20.68f));
    case CELL_X: {
        const float x = t.x - 14.63f, y = t.y - 16.04f;
        return fabsf(x - 0.652f * y) < 2.35f || fabsf(x + 0.652f * y) < 2.35f;
    }
    default: { // Y
        const float x = fabsf(t.x - 15.0f), down = t.y - 6.2f;
        return fabsf(x - (7.37f - 0.626f * down)) < 2.23f || (x < 1.98f && down > 8.2f);
    }
    }
}

// The face buttons' colour, per channel, over { 1, x, y, x^2, xy, y^2, z }
// on the unit sphere, least-squares fitted to the 360 icons. The light comes
// from the upper left and the colours saturate there.
static const float s_aFaceShading[4][3][7] = {
    { { -0.094f, -0.348f, -0.335f, 0.324f, 0.270f, 0.300f, 0.425f }, { 1.422f, -0.539f, -0.557f, -0.480f, 0.053f, -0.453f, -0.571f },
        { -0.307f, -0.369f, -0.406f, 0.092f, 0.331f, 0.016f, 0.288f } }, // A, green
    { { 1.215f, -0.684f, -0.685f, -0.192f, 0.276f, -0.179f, -0.336f }, { -0.510f, -0.305f, -0.339f, 0.336f, 0.415f, 0.259f, 0.496f },
        { -0.120f, -0.920f, -0.918f, -0.335f, -0.159f, -0.370f, 0.130f } }, // B, red
    { { -0.423f, -0.271f, -0.295f, 0.245f, 0.392f, 0.182f, 0.393f }, { 0.222f, -0.346f, -0.331f, 0.181f, 0.215f, 0.169f, 0.258f },
        { 1.352f, -0.532f, -0.539f, -0.266f, 0.156f, -0.247f, -0.399f } }, // X, blue
    { { 1.498f, -0.919f, -0.912f, -0.005f, 0.546f, -0.008f, -0.351f }, { 1.455f, -0.445f, -0.410f, -0.582f, -0.159f, -0.590f, -0.671f },
        { -0.501f, -0.450f, -0.456f, 0.222f, 0.399f, 0.171f, 0.462f } } // Y, yellow
};

// As on the font pages, colours fade with the coverage, so the soft edge
// darkens to a thin outline.
static void FaceButton(uint32 cell, SVec q, SColor *color, float *alpha)
{
    *alpha = XenonEdge(Length(q.x, q.y));
    if (FaceLetter(cell, { q.x * 0.5f + 15.5f, q.y * 0.5f + 16.0f }))
        return;
    const float x = q.x / 31.0f, y = q.y / 31.0f;
    const float basis[7] = { 1.0f, x, y, x * x, x * y, y * y, sqrtf(Saturate(1.0f - x * x - y * y)) };
    float rgb[3];
    for (uint32 channel = 0; channel != 3; channel++) {
        const float *weights = s_aFaceShading[cell - CELL_A][channel];
        float sum = 0.0f;
        for (uint32 i = 0; i != 7; i++)
            sum += weights[i] * basis[i];
        rgb[channel] = Saturate(sum) * *alpha;
    }
    *color = { rgb[0], rgb[1], rgb[2] };
}

// Start and Back: a black disc in a white ring, with a white triangle.
static bool XenonArrow(bool back, SVec q)
{
    const float x = back ? -q.x : q.x;
    return Length(q.x, q.y) > 27.6f || (x > -11.7f && fabsf(q.y) < 21.3f * (21.3f - x) / 33.0f);
}

// The sticks, smaller than the buttons: a cap with a thumb dimple and
// two rings to its lower right. Left is white, right black.
static bool XenonStickMark(SVec q)
{
    return Length(q.x + 10.7f, q.y + 8.2f) < 6.3f || fabsf(Length(q.x + 6.0f, q.y + 3.5f) - 23.6f) < 1.3f ||
        fabsf(Length(q.x + 2.1f, q.y + 0.9f) - 27.9f) < 1.8f;
}

// The PS2 icons: a dark ball, lighter towards the top centre, fitted
// to the disc's icon page.
static float PlayStationEdge(float distance)
{
    return 1.0f - SmoothStep(29.5f, 33.9f, distance);
}

static float PlayStationShade(SVec q)
{
    const float x = q.x / 31.0f, y = q.y / 31.0f;
    const float r2 = Saturate(x * x + y * y);
    const float r8 = r2 * r2 * r2 * r2;
    return Saturate(-0.863f - 0.04f * y + 0.471f * x * x + 0.529f * y * y + 1.226f * sqrtf(1.0f - r2) + 0.407f * r8);
}

// Each pair shares its suffix. Use continuous strokes for the small
// legends so LB, LT and LS remain distinct when minified.
static bool ShoulderLegend(uint32 cell, SVec q)
{
    const uint32 pair = cell - CELL_LB;
    const float y = q.y;
    if (fabsf(y) > 15.0f)
        return false;
    if (q.x < 0) {
        const float x = q.x + 23.0f;
        if (x < 0)
            return false;
        if (x < 5)
            return true;
        if (pair % 2 == 0)
            return x < 18 && y > 10; // L
        const float d = Length(x > 10 ? x - 10 : 0, y + 6.0f);
        return (d < 9 && d > 4) || (y > 0 && fabsf(x - 10 - 0.51f * y) < 3); // R
    }
    const float x = q.x - 13.0f;
    const float d = Length(x > 1 ? x - 1 : 0, fabsf(y) - 7.0f);
    switch (pair / 2) {
    case 0: // B
        return x >= -10 && (x < -5 || (d < 8 && d > 3));
    case 1: // T
        return fabsf(x) < 2.7f || (y < -10 && fabsf(x) < 10);
    case 2: { // S
        const float side = y < 0 ? -x : x;
        const float bend = Length(side > 2 ? side - 2 : 0, fabsf(y) - 7.0f);
        return bend < 8 && bend > 3 && side > -8;
    }
    case 3: // 1
        return fabsf(x) < 2.7f || (x > -8 && x < 0 && fabsf(y + 12 + x * 0.65f) < 2.6f);
    case 4: { // 2
        const float arch = Length(x, y + 6.0f);
        return (y <= -6 && arch > 4 && arch < 9) ||
            SegmentDistance(q, { 19, -6 }, { 6, 12 }) < 2.7f || (y >= 10 && fabsf(x) < 10);
    }
    default: // 3
        return d < 8 && d > 3 && x > (fabsf(y) < 4 ? -4 : -8);
    }
}

// The bumpers and triggers have no retail icons. They take the 360's
// Start style (or the PS2's ball) on a shape that tells them apart at
// 16 pixels: a wide bar for a bumper, a tall slanted cap for a trigger.
// Returns the signed distance to the outline, negative inside.
static float ShoulderEdge(uint32 cell, SVec q)
{
    const uint32 kind = (cell - CELL_LB) / 2 % 3;
    if (kind == 2)
        return Length(q.x, q.y) - 32.0f;
    const bool trigger = kind == 1;
    const float x = fabsf(q.x) + (trigger ? 0.12f * q.y : 0.0f);
    const float dx = x - (trigger ? 12.0f : 17.0f), dy = fabsf(q.y) - (trigger ? 16.0f : 10.0f);
    return Length(dx > 0 ? dx : 0, dy > 0 ? dy : 0) - (trigger ? 13.0f : 12.0f);
}

// One sample of a cell, in texels from the cell's top left corner: the
// colour and coverage of the shape there.
static void Sample(uint32 lCell, SVec p, SColor *pColor, float *pfAlpha)
{
    const float fCentre = ICON_CELL * 0.5f;
    SVec q = { p.x - fCentre, p.y - fCentre };
    const float fDistance = Length(q.x, q.y);
    pColor->r = pColor->g = pColor->b = 0.0f;
    *pfAlpha = 0.0f;
    if (lCell == CELL_START) {
        // A grey arrowhead pointing right, lighter at the top.
        static const SVec s_aArrow[3] = { { -26.0f, -19.0f }, { 29.0f, 0.0f }, { -26.0f, 19.0f } };
        if (!InTriangle(q, s_aArrow))
            return;
        const float fShade = 0.62f - (q.y + 19.0f) / 38.0f * 0.34f;
        const bool bRim = TriangleOutline(q, s_aArrow) < 2.5f;
        const float fValue = bRim ? fShade * 0.45f : fShade;
        pColor->r = pColor->g = pColor->b = fValue;
        *pfAlpha = 1.0f;
        return;
    }
    if (lCell >= CELL_A && lCell <= CELL_Y) {
        FaceButton(lCell, q, pColor, pfAlpha);
        return;
    }
    if (lCell == CELL_MENU || lCell == CELL_VIEW) {
        *pfAlpha = XenonEdge(fDistance);
        const float fWhite = XenonArrow(lCell == CELL_VIEW, q) ? *pfAlpha : 0.0f;
        *pColor = { fWhite, fWhite, fWhite };
        return;
    }
    if (lCell == CELL_LS || lCell == CELL_RS) {
        *pfAlpha = 1.0f - SmoothStep(22.7f, 30.2f, fDistance);
        const float fWhite = XenonStickMark(q) == (lCell == CELL_RS) ? *pfAlpha : 0.0f;
        *pColor = { fWhite, fWhite, fWhite };
        return;
    }
    if (lCell >= CELL_UP && lCell <= CELL_RIGHT) {
        // The 360's Start disc around a cross, the pressed arm in white.
        *pfAlpha = XenonEdge(fDistance);
        const bool bHorizontal = lCell >= CELL_LEFT;
        const bool bReverse = lCell == CELL_UP || lCell == CELL_LEFT;
        const float fAlong = (bHorizontal ? q.x : q.y) * (bReverse ? -1.0f : 1.0f);
        const float fAcross = fabsf(bHorizontal ? q.y : q.x);
        const float fArm = fminf(fabsf(q.x), fabsf(q.y));
        float fShade = 0.0f;
        if (fDistance > 27.6f)
            fShade = 1.0f;
        else if (fAlong > 4.0f && fAcross < 7.5f && fAlong < 22.0f)
            fShade = fAlong > 19.0f || fAcross > 5.0f ? 0.55f : 1.0f;
        else if (fArm < 7.5f && fDistance < 22.0f)
            fShade = fArm > 5.0f || fDistance > 19.0f ? 0.55f : 0.22f;
        fShade *= *pfAlpha;
        *pColor = { fShade, fShade, fShade };
        return;
    }
    if (lCell >= CELL_LB) {
        const float fEdge = ShoulderEdge(lCell, q);
        const bool bXbox = lCell <= CELL_RT;
        const uint32 lKind = (lCell - CELL_LB) / 2 % 3;
        // Two letters in about the space one face letter takes.
        const float fScale = lKind == 1 ? 1.3f : 1.15f;
        const bool bLegend = ShoulderLegend(lCell, { q.x * fScale, q.y * fScale });
        float fShade;
        if (bXbox) {
            *pfAlpha = 1.0f - SmoothStep(-3.25f, 3.25f, fEdge);
            fShade = fEdge > -4.45f || bLegend ? 1.0f : 0.0f;
        } else {
            *pfAlpha = 1.0f - SmoothStep(-2.5f, 1.9f, fEdge);
            // Shade as the ball, by the distance to the outline.
            const float fRadial = (32.0f + fEdge) / fmaxf(fDistance, 0.001f);
            fShade = bLegend ? 0.84f : PlayStationShade({ q.x * fRadial, q.y * fRadial });
        }
        fShade *= *pfAlpha;
        *pColor = { fShade, fShade, fShade };
        return;
    }
    // A PS2 symbol button: the dark ball with a coloured outline symbol.
    *pfAlpha = PlayStationEdge(fDistance);
    if (*pfAlpha <= 0.0f)
        return;
    const float fHalfLine = 2.5f;
    float fSymbol;
    switch (lCell) {
    case CELL_CIRCLE:
        fSymbol = fabsf(fDistance - 20.5f);
        break;
    case CELL_SQUARE: {
        const float fDx = fabsf(q.x) - 16.8f;
        const float fDy = fabsf(q.y) - 16.8f;
        const float fOutside = Length(fDx > 0.0f ? fDx : 0.0f, fDy > 0.0f ? fDy : 0.0f);
        const float fInside = (fDx > fDy ? fDx : fDy) < 0.0f ? (fDx > fDy ? fDx : fDy) : 0.0f;
        fSymbol = fabsf(fOutside + fInside);
        break;
    }
    case CELL_TRIANGLE: {
        static const SVec s_aTriangle[3] = { { 0.0f, -20.9f }, { 20.3f, 14.0f }, { -20.3f, 14.0f } };
        fSymbol = TriangleOutline(q, s_aTriangle);
        break;
    }
    default: {
        const SVec a = { -15.9f, -15.9f }, b = { 15.9f, 15.9f }, c = { 15.9f, -15.9f }, d = { -15.9f, 15.9f };
        const float d0 = SegmentDistance(q, a, b);
        const float d1 = SegmentDistance(q, c, d);
        fSymbol = d0 < d1 ? d0 : d1;
        break;
    }
    }
    const float fBall = PlayStationShade(q);
    const SColor Color = fSymbol < fHalfLine ? s_aSymbolColors[lCell] : SColor{ fBall, fBall, fBall };
    *pColor = { Color.r * *pfAlpha, Color.g * *pfAlpha, Color.b * *pfAlpha };
}

static uint8 ToByte(float fValue)
{
    const float f = fValue * 255.0f + 0.5f;
    return static_cast<uint8>(f < 0.0f ? 0.0f : (f > 255.0f ? 255.0f : f));
}

// Level 0, supersampled: each texel averages ICON_SAMPLES^2 samples, colour
// weighted by coverage.
static void DrawCells(uint8 *pPixels)
{
    memset(pPixels, 0, ICON_WIDTH * ICON_HEIGHT * 4);
    const float fStep = 1.0f / ICON_SAMPLES;
    for (uint32 lCell = 0; lCell != CELL_COUNT; lCell++) {
        const uint32 start = (lCell / ICON_COLUMNS * ICON_WIDTH + lCell % ICON_COLUMNS) * ICON_CELL;
        for (uint32 y = 0; y != ICON_CELL; y++) {
            for (uint32 x = 0; x != ICON_CELL; x++) {
                float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
                for (uint32 sy = 0; sy != ICON_SAMPLES; sy++) {
                    for (uint32 sx = 0; sx != ICON_SAMPLES; sx++) {
                        SVec p = { x + (sx + 0.5f) * fStep, y + (sy + 0.5f) * fStep };
                        SColor Color;
                        float fAlpha;
                        Sample(lCell, p, &Color, &fAlpha);
                        r += Color.r * fAlpha;
                        g += Color.g * fAlpha;
                        b += Color.b * fAlpha;
                        a += fAlpha;
                    }
                }
                uint8 *pTexel = pPixels + (start + y * ICON_WIDTH + x) * 4;
                if (a > 0.0f) {
                    pTexel[0] = ToByte(r / a);
                    pTexel[1] = ToByte(g / a);
                    pTexel[2] = ToByte(b / a);
                }
                pTexel[3] = ToByte(a / (ICON_SAMPLES * ICON_SAMPLES));
            }
        }
    }
}

// The next level: each texel the alpha-weighted mean of four.
static void HalveLevel(const uint8 *pSource, uint32 lWidth, uint32 lHeight, uint8 *pTarget)
{
    const uint32 lTargetWidth = lWidth / 2;
    for (uint32 y = 0; y != lHeight / 2; y++) {
        for (uint32 x = 0; x != lTargetWidth; x++) {
            uint32 alSum[4] = { 0, 0, 0, 0 };
            for (uint32 i = 0; i != 4; i++) {
                const uint8 *pTexel = pSource + ((y * 2 + i / 2) * lWidth + x * 2 + i % 2) * 4;
                for (uint32 c = 0; c != 3; c++)
                    alSum[c] += pTexel[c] * pTexel[3];
                alSum[3] += pTexel[3];
            }
            uint8 *pOut = pTarget + (y * lTargetWidth + x) * 4;
            for (uint32 c = 0; c != 3; c++)
                pOut[c] = static_cast<uint8>(alSum[3] ? (alSum[c] + alSum[3] / 2) / alSum[3] : 0);
            pOut[3] = static_cast<uint8>((alSum[3] + 2) / 4);
        }
    }
}

bool PcPadGlyphsAddTexture(uint8 **ppBuffer, size_t *plSize)
{
    size_t lPixels = 0;
    for (uint32 lLevel = 0; lLevel != ICON_LEVELS; lLevel++)
        lPixels += static_cast<size_t>(ICON_WIDTH >> lLevel) * (ICON_HEIGHT >> lLevel) * 4;
    uint8 *pPixels = static_cast<uint8 *>(malloc(lPixels));
    if (!pPixels)
        return false;
    DrawCells(pPixels);
    uint8 *pLevel = pPixels;
    for (uint32 lLevel = 1; lLevel != ICON_LEVELS; lLevel++) {
        const uint32 lWidth = ICON_WIDTH >> (lLevel - 1);
        const uint32 lHeight = ICON_HEIGHT >> (lLevel - 1);
        uint8 *pNext = pLevel + lWidth * lHeight * 4;
        HalveLevel(pLevel, lWidth, lHeight, pNext);
        pLevel = pNext;
    }
    const bool bAdded = PcTexturesAppendRgba(ppBuffer, plSize, PCPADGLYPH_TEXTURE_ID, "openblood_pad_icons", ICON_WIDTH, ICON_HEIGHT,
        ICON_LEVELS, pPixels);
    free(pPixels);
    return bAdded;
}

// The PS2 fonts' icon records: 16 by 16, starting 13 above the baseline,
// advance 18; bIcon set, so the glyph is drawn untinted.
static constexpr int IconUV(int edge)
{
    return edge < 128 ? edge : 127;
}

#define PAD_GLYPH(uChar, lCell) \
    { uChar, PCPADGLYPH_TEXTURE_ID, { (lCell) % ICON_COLUMNS * ICON_UV_W, (lCell) / ICON_COLUMNS * ICON_UV_H }, \
        { IconUV(((lCell) % ICON_COLUMNS + 1) * ICON_UV_W), IconUV(((lCell) / ICON_COLUMNS + 1) * ICON_UV_H) }, \
        { 16, 16 }, { 0, -13 }, { 18, 15 }, 1, 0 }

// Handle both mapped controls and private characters in game strings.
// All of these glyphs point to the procedural texture.
static const SGlyph s_aPadGlyphs[] = {
    PAD_GLYPH(0xe004, CELL_CIRCLE),
    PAD_GLYPH(0xe005, CELL_SQUARE),
    PAD_GLYPH(0xe006, CELL_TRIANGLE),
    PAD_GLYPH(0xe007, CELL_CROSS),
    PAD_GLYPH(0xe009, CELL_START),
    PAD_GLYPH(0xe000, CELL_A),
    PAD_GLYPH(0xe001, CELL_B),
    PAD_GLYPH(0xe002, CELL_X),
    PAD_GLYPH(0xe003, CELL_Y),
    PAD_GLYPH(0xe104, CELL_UP),
    PAD_GLYPH(0xe105, CELL_DOWN),
    PAD_GLYPH(0xe106, CELL_LEFT),
    PAD_GLYPH(0xe107, CELL_RIGHT),
    PAD_GLYPH(0xe00a, CELL_MENU),
    PAD_GLYPH(0xe109, CELL_VIEW),
    PAD_GLYPH(0xe10a, CELL_LB),
    PAD_GLYPH(0xe10b, CELL_RB),
    PAD_GLYPH(0xe10c, CELL_LT),
    PAD_GLYPH(0xe10d, CELL_RT),
    PAD_GLYPH(0xe10e, CELL_LS),
    PAD_GLYPH(0xe10f, CELL_RS),
    PAD_GLYPH(0xe110, CELL_L1),
    PAD_GLYPH(0xe111, CELL_R1),
    PAD_GLYPH(0xe112, CELL_L2),
    PAD_GLYPH(0xe113, CELL_R2),
    PAD_GLYPH(0xe114, CELL_L3),
    PAD_GLYPH(0xe115, CELL_R3),
};

const SGlyph *PcPadGlyph(uint32 uChar)
{
    if (uChar < 0xe000 || uChar > 0xe115 || !PcDataActive())
        return 0;
    for (uint32 i = 0; i != sizeof(s_aPadGlyphs) / sizeof(s_aPadGlyphs[0]); i++) {
        if (s_aPadGlyphs[i].uChar == uChar)
            return &s_aPadGlyphs[i];
    }
    return 0;
}

// Keep text labels for Lua and accessibility. Only the game's font renderer
// substitutes glyphs, after remapping and the pad's physical layout.
uint32 PcPadLabelGlyph(const char *label)
{
    static const char *const labels[] = {
        "[CIRCLE]", "[SQUARE]", "[TRIANGLE]", "[CROSS]", nullptr,
        "[A]", "[B]", "[X]", "[Y]", "[UP]", "[DOWN]", "[LEFT]", "[RIGHT]",
        "[START]", "[VIEW]", "[LB]", "[RB]", "[LT]", "[RT]", "[LS]", "[RS]",
        "[L1]", "[R1]", "[L2]", "[R2]", "[L3]", "[R3]"
    };
    static_assert(sizeof(labels) / sizeof(labels[0]) == CELL_COUNT, "missing button label");
    static_assert(sizeof(s_aPadGlyphs) / sizeof(s_aPadGlyphs[0]) == CELL_COUNT, "missing glyph");
    if (!label || !PcDataActive())
        return 0;
    if (!strcmp(label, "[BACK]"))
        return s_aPadGlyphs[CELL_VIEW].uChar;
    for (uint32 i = 0; i < CELL_COUNT; ++i) {
        if (labels[i] && !strcmp(label, labels[i]))
            return s_aPadGlyphs[i].uChar;
    }
    return 0;
}
