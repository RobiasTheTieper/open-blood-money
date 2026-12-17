#include "engine/system/_sdl/pcdata/pchdfonts.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/zwindows/zttfont.h"
#include <SDL3/SDL.h>
#include <stdlib.h>

static bool CheckGlyphs() {
    SGlyph aPc[] = {
        { ' ', 2050, {}, {}, {}, {}, { 5, 22 } },
        { 'A', 2050, { 44, 83 }, { 55, 98 }, { 11, 15 }, { 0, -14 }, { 10, 22 } },
        { 0xc0, 2051, { 1, 2 }, { 10, 18 }, { 9, 16 }, { 0, -15 }, { 10, 22 } },
        { 0x2014, 2051, { 2, 1 }, { 12, 4 }, { 10, 3 }, { 1, -6 }, { 11, 22 } },
        { 0x2022, 2051 },
        { 0xe004, 2040, {}, {}, { 16, 16 }, { 0, -13 }, { 18, 16 }, 1 }
    };
    SGlyph aHd[] = {
        { ' ', 4048 },
        { 'A', 4049, { 0, 0 }, { 21, 29 }, { 21, 29 }, { 0, -28 }, { 20, 40 } },
        { 'B', 4049 },
        { 0x2014, 4050, { 4, 2 }, { 24, 8 } },
        { 0xe004, 4051 }
    };
    SGlyph aExpected[SDL_arraysize(aPc)];
    SDL_memcpy(aExpected, aPc, sizeof(aPc));
    aExpected[1].rTexture = 4049;
    aExpected[1].vUV1[0] = aExpected[1].vUV1[1] = 0;
    aExpected[1].vUV2[0] = 21;
    aExpected[1].vUV2[1] = 29;
    aExpected[3].rTexture = 4050;
    aExpected[3].vUV1[0] = 4;
    aExpected[3].vUV1[1] = 2;
    aExpected[3].vUV2[0] = 24;
    aExpected[3].vUV2[1] = 8;
    return PcHdFontMap(aPc, SDL_arraysize(aPc), aHd, SDL_arraysize(aHd)) == 2 && !SDL_memcmp(aExpected, aPc, sizeof(aPc));
}

static bool CheckPages(uint32 lId, const char *pszName, bool bExpectHd) {
    static SPcFontPages Pages;
    uint8 aTex[128 + 2 * 8192] = {};
    PortWriteU32LE(aTex, 128);
    PortWriteU32LE(aTex + 4, 128 + 8192);
    PortWriteU32LE(aTex + 128 + 4 * lId, 16);
    uint8 *pRecord = aTex + 16;
    const uint32 lNameSize = SDL_strlen(pszName) + 1;
    PortWriteU32LE(pRecord, 36 + lNameSize + 8);
    SDL_memcpy(pRecord + 4, "ABGRABGR", 8);
    PortWriteU32LE(pRecord + 12, lId);
    PortWriteU32LE(pRecord + 16, 0x00010001);
    PortWriteU32LE(pRecord + 20, 1);
    SDL_memcpy(pRecord + 36, pszName, lNameSize);
    PortWriteU32LE(pRecord + 36 + lNameSize, 4);
    SPcTexturesReport Report;
    uint8 *pOut = nullptr;
    size_t lSize = 0;
    if (!PcConvertTextures(aTex, sizeof(aTex), &pOut, &lSize, &Report, &Pages))
        return false;
    bool bOk = Report.lTextures == 1u + (bExpectHd ? SPcFontPages::COUNT : 0) && PcTexturesFindRecord(pOut, lSize, lId);
    for (uint32 i = 0; i < SPcFontPages::COUNT; ++i) {
        const uint8 *pPage = PcTexturesFindRecord(pOut, lSize, SPcFontPages::FIRST_ID + i);
        const bool bHd = pPage && !SDL_strcmp(reinterpret_cast<const char *>(pPage + 20), "openblood_hd_font");
        if (bHd != bExpectHd)
            bOk = false;
    }
    free(pOut);
    return bOk;
}

int main(int argc, char **argv) {
    if (!CheckGlyphs())
        return 1;
    if (!CheckPages(1, "Fonts/test", true) || !CheckPages(1, "Other", false) || !CheckPages(SPcFontPages::FIRST_ID + 2, "Fonts/test", false))
        return 2;
    for (int i = 1; i < argc; ++i) {
        if (!PcHdFontsLoad(argv[i]) || !PcHdFontPages())
            return 3;
    }
    if (PcHdFontsLoad("") || PcHdFontPages())
        return 4;
    return 0;
}
