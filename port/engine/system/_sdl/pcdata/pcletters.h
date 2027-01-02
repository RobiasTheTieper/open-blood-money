#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCLETTERS_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCLETTERS_H

#include "openblood/engine_types.h"
#include <stddef.h>

// The PC version's letters and the Xbox 360's, enlarged without blur. Their fonts
// are pictures 12 to 58 texels high, made to be drawn one texel to a pixel. The HUD
// and menus follow the picture's height, so the letters are drawn larger than that.
//
// Each letter is resampled once to SCALE times its size, away from the
// neighbours it touches in the font page, with GUTTER texels around it for its
// outer edge. general.hlsl's LetterCoverage steepens that picture's edges to
// about a pixel at the size the letter is drawn. At one texel to a pixel the
// letter is the font's own.

// A letter's rectangle in its font page of SIDE x SIDE texels.
struct SPcLetter {
    uint32 lPage; // texture slot
    uint8 lX, lY, lWidth, lHeight;
};

// The same letter in the enlarged page; its gutter starts at lFieldX, lFieldY.
struct SPcLetterCell {
    uint8 lX, lY, lWidth, lHeight;
    uint16 lFieldX, lFieldY;
};

struct SPcLetterPage {
    enum { SIDE = 128,
        SCALE = 3,
        GUTTER = 1 };
    uint32 lCells;
    SPcLetterCell *pCells; // sorted by lY, then lX
    uint32 lWidth, lHeight;
    uint8 *pField; // lWidth x lHeight coverage bytes
};

// The letters of every font in a converted PC or Xbox 360 primitive buffer, SDL_malloc'd
// and sorted by page, row and column, or 0. *plCount is their number.
SPcLetter *PcLettersFind(const char *pPrims, size_t lSize, uint32 *plCount);
// The enlarged page for lCount letters of one page of RGBA8 texels, or 0 when
// they are not plain white letters.
SPcLetterPage *PcLetterPageCreate(const SPcLetter *pLetters, uint32 lCount, const uint8 *pRgba);
void PcLetterPageFree(SPcLetterPage *pPage);
// The letter whose top left texel a sprite's texture coordinates start at, or 0.
const SPcLetterCell *PcLetterPageCell(const SPcLetterPage *pPage, float fLeft, float fTop);

#endif
