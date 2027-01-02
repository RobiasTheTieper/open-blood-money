#include "engine/system/_sdl/pcdata/pcletters.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/system/_sdl/xbox360.h"
#include "engine/zwindows/zttfont.h"
#include <SDL3/SDL.h>

namespace {

enum {
    SIDE = SPcLetterPage::SIDE,
    SCALE = SPcLetterPage::SCALE,
    GUTTER = SPcLetterPage::GUTTER,
    FIELD_WIDTH = 512
};

// A small mark of its own, such as the dots of a 14-texel y, can peak at a
// third of full coverage: steepened around one half it would vanish. Such
// marks are raised to this, by WEAK_GAIN at most.
const float WEAK_COVERAGE = 0.65f;
const float WEAK_GAIN = 2.5f;

int SDLCALL CompareLetters(const void *pA, const void *pB)
{
    const SPcLetter &A = *static_cast<const SPcLetter *>(pA);
    const SPcLetter &B = *static_cast<const SPcLetter *>(pB);
    if (A.lPage != B.lPage)
        return A.lPage < B.lPage ? -1 : 1;
    if (A.lY != B.lY)
        return A.lY < B.lY ? -1 : 1;
    if (A.lX != B.lX)
        return A.lX < B.lX ? -1 : 1;
    return 0;
}

// Two letters can share a picture. A size of 0 marks one that cannot be
// enlarged, which leaves its whole page as it is.
uint32 Unique(SPcLetter *pLetters, uint32 lCount)
{
    uint32 lKept = 0;
    for (uint32 i = 0; i < lCount; ++i) {
        if (lKept && !CompareLetters(&pLetters[lKept - 1], &pLetters[i])) {
            SPcLetter &Kept = pLetters[lKept - 1];
            if (Kept.lWidth != pLetters[i].lWidth || Kept.lHeight != pLetters[i].lHeight)
                Kept.lWidth = Kept.lHeight = 0;
        } else {
            pLetters[lKept++] = pLetters[i];
        }
    }
    return lKept;
}

// Whether a letter's picture has lSize texels: as many as its metrics, or twice
// that in a halved Xbox 360 font (xbox360.h), whose odd sizes were rounded.
bool HasPicture(const SGlyph &Glyph, uint32 lAxis, int32 lSize)
{
    const int32 lMetric = Glyph.vSize[lAxis];
    if ((Glyph._pad & XBOX_GLYPH_HALF_MARK_MASK) != XBOX_GLYPH_HALF_MARK)
        return lSize == lMetric;
    return lSize > 0 && lSize >= lMetric * 2 - 1 && lSize <= lMetric * 2 + 1;
}

struct SFontBlock {
    const SGlyph *pGlyphs;
    uint32 lCount;
};

bool ReadFontBlock(const char *pPrims, size_t lSize, uint32 lHandle, SFontBlock *pFont)
{
    const uint32 lOffset = PortReadU32LE(pPrims + lHandle);
    const uint32 lLength = PortReadU32LE(pPrims + lHandle + 4);
    if (!PortReadU32LE(pPrims + lHandle + 8) || lOffset % 4 || lOffset > lSize || lLength > lSize - lOffset ||
        lLength < 32 + sizeof(SGlyph))
        return false;
    const char *pData = pPrims + lOffset;
    if (PortReadU32LE(pData) != 1 || PortReadU32LE(pData + 4) != 8)
        return false;
    const SFontData *pHeader = reinterpret_cast<const SFontData *>(pData + 8);
    if (!pHeader->lNumChars || pHeader->lNumChars > (lLength - 32) / sizeof(SGlyph))
        return false;
    pFont->pGlyphs = reinterpret_cast<const SGlyph *>(pData + 32);
    pFont->lCount = pHeader->lNumChars;
    return true;
}

// Catmull-Rom weights of the four texels around a point fT past the second.
void Weights(float fT, float *pWeights)
{
    const float fT2 = fT * fT, fT3 = fT2 * fT;
    pWeights[0] = -0.5f * fT3 + fT2 - 0.5f * fT;
    pWeights[1] = 1.5f * fT3 - 2.5f * fT2 + 1.0f;
    pWeights[2] = -1.5f * fT3 + 2.0f * fT2 + 0.5f * fT;
    pWeights[3] = 0.5f * fT3 - 0.5f * fT2;
}

// The letter's coverage with an empty border as wide as the filter's reach
// past the gutter, weak marks raised.
enum { BORDER = GUTTER + 2,
    PADDED = SIDE + 2 * BORDER };

void ReadCoverage(const SPcLetterCell &Cell, const uint8 *pRgba, float *pOut)
{
    const auto Coverage = [&](int32 lX, int32 lY) {
        return lX < 0 || lY < 0 || lX >= Cell.lWidth || lY >= Cell.lHeight
            ? 0.0f
            : static_cast<float>(pRgba[((Cell.lY + lY) * SIDE + Cell.lX + lX) * 4 + 3]) / 255.0f;
    };
    SDL_memset(pOut, 0, sizeof(float) * PADDED * (Cell.lHeight + 2 * BORDER));
    for (int32 y = 0; y < Cell.lHeight; ++y) {
        for (int32 x = 0; x < Cell.lWidth; ++x) {
            const float fCoverage = Coverage(x, y);
            if (fCoverage <= 0.0f)
                continue;
            float fPeak = 0.0f;
            for (int32 j = -1; j <= 1; ++j)
                for (int32 i = -1; i <= 1; ++i)
                    fPeak = SDL_max(fPeak, Coverage(x + i, y + j));
            const float fGain = fPeak < WEAK_COVERAGE ? SDL_min(WEAK_COVERAGE / fPeak, WEAK_GAIN) : 1.0f;
            pOut[(y + BORDER) * PADDED + x + BORDER] = fCoverage * fGain;
        }
    }
}

// pTexels and pRows are scratch: PADDED x PADDED and PADDED x (SIDE + 2 GUTTER) SCALE.
void DrawCell(const SPcLetterCell &Cell, const uint8 *pRgba, SPcLetterPage *pPage, float *pTexels, float *pRows)
{
    ReadCoverage(Cell, pRgba, pTexels);
    float aWeights[SCALE][4];
    int32 alFirst[SCALE];
    for (int32 i = 0; i < SCALE; ++i) {
        // The enlarged pixel's centre, from the centre of its texel.
        const float fCentre = (static_cast<float>(i) + 0.5f) / SCALE - 0.5f;
        const float fFloor = SDL_floorf(fCentre);
        alFirst[i] = static_cast<int32>(fFloor) - 1;
        Weights(fCentre - fFloor, aWeights[i]);
    }
    const int32 lWidth = (Cell.lWidth + 2 * GUTTER) * SCALE;
    const int32 lHeight = (Cell.lHeight + 2 * GUTTER) * SCALE;
    const int32 lStride = (SIDE + 2 * GUTTER) * SCALE;
    for (int32 y = 0; y < Cell.lHeight + 2 * BORDER; ++y) {
        for (int32 x = 0; x < lWidth; ++x) {
            const float *pWeights = aWeights[x % SCALE];
            const float *pIn = pTexels + y * PADDED + x / SCALE + BORDER - GUTTER + alFirst[x % SCALE];
            pRows[y * lStride + x] = pIn[0] * pWeights[0] + pIn[1] * pWeights[1] + pIn[2] * pWeights[2] + pIn[3] * pWeights[3];
        }
    }
    for (int32 y = 0; y < lHeight; ++y) {
        const float *pWeights = aWeights[y % SCALE];
        const float *pIn = pRows + (y / SCALE + BORDER - GUTTER + alFirst[y % SCALE]) * lStride;
        uint8 *pOut = pPage->pField + (Cell.lFieldY + y) * pPage->lWidth + Cell.lFieldX;
        for (int32 x = 0; x < lWidth; ++x) {
            const float fCoverage = pIn[x] * pWeights[0] + pIn[x + lStride] * pWeights[1] + pIn[x + 2 * lStride] * pWeights[2] +
                pIn[x + 3 * lStride] * pWeights[3];
            pOut[x] = static_cast<uint8>(SDL_clamp(fCoverage, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
}

// Only plain white letters: the shader draws them in the text's own colour.
bool IsWhite(const SPcLetter &Letter, const uint8 *pRgba)
{
    for (uint32 y = Letter.lY; y < Letter.lY + static_cast<uint32>(Letter.lHeight); ++y) {
        const uint8 *pTexel = pRgba + (y * SIDE + Letter.lX) * 4;
        for (uint32 x = 0; x < Letter.lWidth; ++x, pTexel += 4) {
            if (pTexel[3] && (pTexel[0] < 250 || pTexel[1] < 250 || pTexel[2] < 250))
                return false;
        }
    }
    return true;
}

// Rows of letters, the tallest first. Returns the height they take.
uint32 PlaceCells(SPcLetterCell *pCells, uint32 lCount)
{
    uint32 lX = 0, lY = 0, lRow = 0;
    for (uint32 lHeight = SIDE; lHeight; --lHeight) {
        for (uint32 i = 0; i < lCount; ++i) {
            SPcLetterCell &Cell = pCells[i];
            if (Cell.lHeight != lHeight)
                continue;
            const uint32 lWidth = (Cell.lWidth + 2 * GUTTER) * SCALE;
            if (lX + lWidth > FIELD_WIDTH) {
                lX = 0;
                lY += lRow;
                lRow = 0;
            }
            Cell.lFieldX = static_cast<uint16>(lX);
            Cell.lFieldY = static_cast<uint16>(lY);
            lX += lWidth;
            lRow = SDL_max(lRow, (lHeight + 2 * GUTTER) * SCALE);
        }
    }
    return lY + lRow;
}

}

SPcLetter *PcLettersFind(const char *pPrims, size_t lSize, uint32 *plCount)
{
    *plCount = 0;
    if (!pPrims || lSize < 12)
        return nullptr;
    const uint32 lTable = PortReadU32LE(pPrims);
    const uint32 lHandles = PortReadU32LE(pPrims + 4);
    if (lTable > lSize || lHandles > (lSize - lTable) / 16)
        return nullptr;
    uint32 lGlyphs = 0;
    SFontBlock Font;
    for (uint32 i = 0; i < lHandles; ++i) {
        if (ReadFontBlock(pPrims, lSize, lTable + i * 16, &Font))
            lGlyphs += Font.lCount;
    }
    SPcLetter *pLetters = lGlyphs ? static_cast<SPcLetter *>(SDL_malloc(lGlyphs * sizeof(SPcLetter))) : nullptr;
    if (!pLetters)
        return nullptr;
    uint32 lCount = 0;
    for (uint32 i = 0; i < lHandles; ++i) {
        if (!ReadFontBlock(pPrims, lSize, lTable + i * 16, &Font))
            continue;
        for (uint32 j = 0; j < Font.lCount; ++j) {
            const SGlyph &Glyph = Font.pGlyphs[j];
            const uint8 lX = static_cast<uint8>(Glyph.vUV1[0]), lY = static_cast<uint8>(Glyph.vUV1[1]);
            const uint8 lRight = static_cast<uint8>(Glyph.vUV2[0]), lBottom = static_cast<uint8>(Glyph.vUV2[1]);
            if (Glyph.uChar == ' ' || !Glyph.vSize[0] || !Glyph.vSize[1] || Glyph.rTexture < PCTEXTURE_MAX_ID)
                continue;
            SPcLetter &Letter = pLetters[lCount++];
            Letter.lPage = Glyph.rTexture - PCTEXTURE_MAX_ID;
            Letter.lX = lX;
            Letter.lY = lY;
            // Icons, and the Xbox 360 demo's letters (twice the size of their
            // metrics, pchdfonts.cpp), are drawn as they are.
            const bool bPlain = !Glyph.bIcon && HasPicture(Glyph, 0, lRight - lX) && HasPicture(Glyph, 1, lBottom - lY) && lRight <= SIDE && lBottom <= SIDE;
            Letter.lWidth = bPlain ? static_cast<uint8>(lRight - lX) : 0;
            Letter.lHeight = bPlain ? static_cast<uint8>(lBottom - lY) : 0;
        }
    }
    SDL_qsort(pLetters, lCount, sizeof(SPcLetter), CompareLetters);
    *plCount = Unique(pLetters, lCount);
    return pLetters;
}

SPcLetterPage *PcLetterPageCreate(const SPcLetter *pLetters, uint32 lCount, const uint8 *pRgba)
{
    for (uint32 i = 0; i < lCount; ++i) {
        const SPcLetter &Letter = pLetters[i];
        if (!Letter.lWidth || !Letter.lHeight || Letter.lX + Letter.lWidth > SIDE || Letter.lY + Letter.lHeight > SIDE ||
            !IsWhite(Letter, pRgba))
            return nullptr;
    }
    SPcLetterPage *pPage = lCount ? static_cast<SPcLetterPage *>(SDL_calloc(1, sizeof(SPcLetterPage))) : nullptr;
    if (!pPage)
        return nullptr;
    pPage->pCells = static_cast<SPcLetterCell *>(SDL_calloc(lCount, sizeof(SPcLetterCell)));
    float *pTexels = static_cast<float *>(SDL_malloc(sizeof(float) * PADDED * PADDED));
    float *pRows = static_cast<float *>(SDL_malloc(sizeof(float) * PADDED * (SIDE + 2 * GUTTER) * SCALE));
    if (pPage->pCells) {
        pPage->lCells = lCount;
        for (uint32 i = 0; i < lCount; ++i) {
            SPcLetterCell &Cell = pPage->pCells[i];
            Cell.lX = pLetters[i].lX;
            Cell.lY = pLetters[i].lY;
            Cell.lWidth = pLetters[i].lWidth;
            Cell.lHeight = pLetters[i].lHeight;
        }
        pPage->lWidth = FIELD_WIDTH;
        pPage->lHeight = PlaceCells(pPage->pCells, lCount);
        pPage->pField = static_cast<uint8 *>(SDL_calloc(pPage->lHeight, pPage->lWidth));
    }
    const bool bReady = pTexels && pRows && pPage->pField;
    for (uint32 i = 0; bReady && i < lCount; ++i)
        DrawCell(pPage->pCells[i], pRgba, pPage, pTexels, pRows);
    SDL_free(pTexels);
    SDL_free(pRows);
    if (bReady)
        return pPage;
    PcLetterPageFree(pPage);
    return nullptr;
}

void PcLetterPageFree(SPcLetterPage *pPage)
{
    if (!pPage)
        return;
    SDL_free(pPage->pCells);
    SDL_free(pPage->pField);
    SDL_free(pPage);
}

const SPcLetterCell *PcLetterPageCell(const SPcLetterPage *pPage, float fLeft, float fTop)
{
    const int32 lKey = static_cast<int32>(fTop * SIDE + 0.5f) * 256 + static_cast<int32>(fLeft * SIDE + 0.5f);
    uint32 lFirst = 0;
    uint32 lCount = pPage->lCells;
    while (lCount) {
        const uint32 lHalf = lCount / 2;
        const SPcLetterCell &Cell = pPage->pCells[lFirst + lHalf];
        const int32 lCell = Cell.lY * 256 + Cell.lX;
        if (lCell == lKey)
            return &Cell;
        if (lCell < lKey) {
            lFirst += lHalf + 1;
            lCount -= lHalf + 1;
        } else {
            lCount = lHalf;
        }
    }
    return nullptr;
}
