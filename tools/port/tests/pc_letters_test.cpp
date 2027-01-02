#include "engine/system/_sdl/pcdata/pcletters.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/system/_sdl/xbox360.h"
#include "engine/zwindows/zttfont.h"
#include <SDL3/SDL.h>

enum { SIDE = SPcLetterPage::SIDE,
    SCALE = SPcLetterPage::SCALE,
    GUTTER = SPcLetterPage::GUTTER };

static uint8 s_aPage[SIDE * SIDE * 4];

static void SetCoverage(uint32 lX, uint32 lY, uint8 lCoverage) {
    uint8 *pTexel = s_aPage + (lY * SIDE + lX) * 4;
    pTexel[0] = pTexel[1] = pTexel[2] = 255;
    pTexel[3] = lCoverage;
}

static int Field(const SPcLetterPage *pPage, const SPcLetterCell *pCell, int32 lX, int32 lY) {
    return pPage->pField[(pCell->lFieldY + lY) * static_cast<int32>(pPage->lWidth) + pCell->lFieldX + lX];
}

// The enlarged pixel at the middle of a texel, which a letter drawn at the
// font's own size shows.
static int Middle(const SPcLetterPage *pPage, const SPcLetterCell *pCell, int32 lX, int32 lY) {
    return Field(pPage, pCell, (lX + GUTTER) * SCALE + SCALE / 2, (lY + GUTTER) * SCALE + SCALE / 2);
}

// One font in a primitive buffer: a handle to a block that starts 1, 8.
static bool CheckFind() {
    const uint32 lPage = PCTEXTURE_MAX_ID + 7;
    const SGlyph aGlyphs[] = {
        { ' ', lPage, { 1, 1 }, { 3, 3 }, { 2, 2 } },
        { 'B', lPage, { 20, 4 }, { 28, 16 }, { 8, 12 } },
        { 'A', lPage, { 4, 4 }, { 14, 16 }, { 10, 12 } },
        { 'a', lPage, { 4, 4 }, { 14, 16 }, { 10, 12 } },           // shares A's picture
        { 'C', lPage + 1, { 0, 0 }, { 20, 24 }, { 10, 12 } },       // twice the size of its metrics
        { 'D', lPage + 2, { 0, 0 }, { 10, 12 }, { 10, 12 }, {}, {}, 1 }, // an icon
        { 'E', 40, { 0, 0 }, { 10, 12 }, { 10, 12 } },              // not a font page
        // Halved Xbox 360 letters: odd sizes, and one whose picture is not twice its size.
        { 'F', lPage + 3, { 0, 0 }, { 21, 25 }, { 11, 12 }, {}, {}, 0, XBOX_GLYPH_HALF_MARK | XBOX_GLYPH_HALF_END_X },
        { 'G', lPage + 4, { 0, 0 }, { 10, 12 }, { 10, 12 }, {}, {}, 0, XBOX_GLYPH_HALF_MARK }
    };
    static uint32 alBuffer[256];
    char *pBuffer = reinterpret_cast<char *>(alBuffer);
    const uint32 lLength = 32 + sizeof(aGlyphs) + sizeof(SGlyph);
    PortWriteU32LE(pBuffer, 16);
    PortWriteU32LE(pBuffer + 4, 2);
    PortWriteU32LE(pBuffer + 16, 48);
    PortWriteU32LE(pBuffer + 20, lLength);
    PortWriteU32LE(pBuffer + 24, 1);
    PortWriteU32LE(pBuffer + 32, sizeof(alBuffer)); // past the end: skipped
    PortWriteU32LE(pBuffer + 36, 64);
    PortWriteU32LE(pBuffer + 40, 1);
    PortWriteU32LE(pBuffer + 48, 1);
    PortWriteU32LE(pBuffer + 52, 8);
    reinterpret_cast<SFontData *>(pBuffer + 56)->lNumChars = SDL_arraysize(aGlyphs);
    SDL_memcpy(pBuffer + 80, aGlyphs, sizeof(aGlyphs));
    uint32 lCount = 0;
    SPcLetter *pLetters = PcLettersFind(pBuffer, sizeof(alBuffer), &lCount);
    const SPcLetter aExpected[] = { { 7, 4, 4, 10, 12 }, { 7, 20, 4, 8, 12 }, { 8, 0, 0, 0, 0 }, { 9, 0, 0, 0, 0 },
        { 10, 0, 0, 21, 25 }, { 11, 0, 0, 0, 0 } };
    const bool bOk = lCount == SDL_arraysize(aExpected) && !SDL_memcmp(pLetters, aExpected, sizeof(aExpected));
    SDL_free(pLetters);
    return bOk && !PcLettersFind(pBuffer, 8, &lCount) && !lCount;
}

static bool CheckPage() {
    // Two letters side by side without a gap, a full one and one with a stroke
    // of its own, and a faint dot.
    const SPcLetter aLetters[] = { { 0, 10, 10, 6, 8 }, { 0, 16, 10, 6, 8 }, { 0, 125, 120, 3, 8 } };
    SDL_zeroa(s_aPage);
    for (uint32 y = 0; y != 8; y++) {
        for (uint32 x = 0; x != 6; x++)
            SetCoverage(10 + x, 10 + y, 255);
        SetCoverage(18, 10 + y, 200);
    }
    SetCoverage(126, 121, 90);
    SPcLetterPage *pPage = PcLetterPageCreate(aLetters, SDL_arraysize(aLetters), s_aPage);
    if (!pPage)
        return false;
    const SPcLetterCell *pFull = PcLetterPageCell(pPage, 10.0f / SIDE, 10.0f / SIDE);
    const SPcLetterCell *pStroke = PcLetterPageCell(pPage, 16.0f / SIDE, 10.0f / SIDE);
    const SPcLetterCell *pDot = PcLetterPageCell(pPage, 125.0f / SIDE, 120.0f / SIDE);
    bool bOk = pFull && pStroke && pDot && pFull != pStroke && !PcLetterPageCell(pPage, 11.0f / SIDE, 10.0f / SIDE);
    for (int32 y = 0; bOk && y != 8; y++) {
        for (int32 x = 0; x != 6; x++)
            bOk = bOk && Middle(pPage, pFull, x, y) == 255 && Middle(pPage, pStroke, x, y) == (x == 2 ? 200 : 0);
    }
    // The stroke's letter shows nothing of the full one beside it, and every
    // letter fades out within its gutter (the filter rounds up to 1 at corners).
    for (int32 y = 0; bOk && y != (8 + 2 * GUTTER) * SCALE; y++) {
        bOk = Field(pPage, pStroke, GUTTER * SCALE, y) <= 1 && Field(pPage, pFull, 0, y) <= 1 && Field(pPage, pFull, (6 + 2 * GUTTER) * SCALE - 1, y) <= 1;
    }
    // The dot would be lost when its edge is steepened around one half.
    bOk = bOk && Middle(pPage, pDot, 1, 1) > 128;
    PcLetterPageFree(pPage);
    return bOk;
}

static bool CheckRejected() {
    const SPcLetter Letter = { 0, 10, 10, 6, 8 };
    const SPcLetter Icon = { 0, 10, 10, 0, 0 };
    const SPcLetter Outside = { 0, 124, 10, 6, 8 };
    SetCoverage(12, 12, 255);
    if (PcLetterPageCreate(&Icon, 1, s_aPage) || PcLetterPageCreate(&Outside, 1, s_aPage) || PcLetterPageCreate(&Letter, 0, s_aPage))
        return false;
    s_aPage[(12 * SIDE + 12) * 4 + 1] = 100;
    return !PcLetterPageCreate(&Letter, 1, s_aPage);
}

// Every size a font may have fits the page.
static bool CheckFull() {
    static SPcLetter aLetters[SIDE * SIDE];
    SDL_zeroa(s_aPage);
    for (uint32 lSize = 1; lSize <= SIDE; lSize = lSize < 8 ? lSize + 1 : lSize * 2) {
        uint32 lCount = 0;
        for (uint32 y = 0; y + lSize <= SIDE; y += lSize) {
            for (uint32 x = 0; x + lSize <= SIDE; x += lSize) {
                const SPcLetter Letter = { 0, static_cast<uint8>(x), static_cast<uint8>(y), static_cast<uint8>(lSize), static_cast<uint8>(lSize) };
                aLetters[lCount++] = Letter;
            }
        }
        SPcLetterPage *pPage = PcLetterPageCreate(aLetters, lCount, s_aPage);
        if (!pPage)
            return false;
        bool bOk = pPage->lCells == lCount;
        for (uint32 i = 0; i != lCount; i++) {
            const SPcLetterCell &Cell = pPage->pCells[i];
            bOk = bOk && Cell.lFieldX + (lSize + 2 * GUTTER) * SCALE <= pPage->lWidth && Cell.lFieldY + (lSize + 2 * GUTTER) * SCALE <= pPage->lHeight;
        }
        PcLetterPageFree(pPage);
        if (!bOk)
            return false;
    }
    return true;
}

int main() {
    if (!CheckFind())
        return 1;
    if (!CheckPage())
        return 2;
    if (!CheckRejected())
        return 3;
    return CheckFull() ? 0 : 4;
}
