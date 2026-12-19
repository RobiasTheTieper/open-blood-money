// Checks the pad button icons the PC-data mode adds to every scene's textures
// (port/engine/system/_sdl/pcdata/pcpadglyphs.cpp).
//
//   pc_pad_glyphs_test PC.TEX [OUT.RGBA]
//       Converts the PC member, adds the icon texture, checks that the record
//       is found under PCPADGLYPH_TEXTURE_ID, that every older texture is
//       still found under its id, that the texture decodes, and that each of
//       the glyphs names it with UVs inside it. With OUT.RGBA, writes
//       level 0 (512 x 256 RGBA8) there.
//
// Build (from the repository root):
//   clang++ -std=gnu++14 -O2 -fsigned-char -fno-strict-aliasing -fno-exceptions -fno-rtti -nostdinc++ -DNON_MATCHING
//       -Isrc -Iport tools/port/tests/pc_pad_glyphs_test.cpp port/engine/system/_sdl/pcdata/pcpadglyphs.cpp
//       port/engine/system/_sdl/pcdata/pctexture.cpp -o build/pc-only/tex/pc_pad_glyphs_test

#include "engine/system/_sdl/pcdata/pcpadglyphs.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/zwindows/zttfont.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool PcDataActive() {
    return true;
}

static uint8 *ReadFile(const char *pszPath, size_t *plSize) {
    FILE *pFile = fopen(pszPath, "rb");
    if (!pFile)
        return 0;
    fseek(pFile, 0, SEEK_END);
    long lSize = ftell(pFile);
    fseek(pFile, 0, SEEK_SET);
    uint8 *pData = static_cast<uint8 *>(malloc(lSize > 0 ? lSize : 1));
    *plSize = fread(pData, 1, lSize, pFile);
    fclose(pFile);
    return pData;
}

static uint32 ReadU32(const uint8 *p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32>(p[3]) << 24);
}

static int Fail(const char *pszWhat) {
    printf("FAIL: %s\n", pszWhat);
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        printf("usage: pc_pad_glyphs_test PC.TEX [OUT.RGBA]\n");
        return 2;
    }
    size_t lSize = 0;
    uint8 *pData = ReadFile(argv[1], &lSize);
    if (!pData)
        return Fail("cannot read the member");
    uint8 *pBuffer = 0;
    size_t lBuffer = 0;
    SPcTexturesReport Report;
    if (!PcConvertTextures(pData, lSize, &pBuffer, &lBuffer, &Report))
        return Fail(Report.szError);
    // Every texture before the addition, by id.
    uint32 alIds[PCTEXTURE_MAX_ID];
    uint32 lIds = 0;
    for (uint32 lId = 1; lId != PCTEXTURE_MAX_ID; lId++) {
        if (PcTexturesFindRecord(pBuffer, lBuffer, lId))
            alIds[lIds++] = lId;
    }
    if (!PcPadGlyphsAddTexture(&pBuffer, &lBuffer))
        return Fail("the icon texture was not added");
    if (PcPadGlyphsAddTexture(&pBuffer, &lBuffer))
        return Fail("the icon texture was added twice");
    for (uint32 i = 0; i != lIds; i++) {
        if (!PcTexturesFindRecord(pBuffer, lBuffer, alIds[i]))
            return Fail("a texture went missing");
    }
    const uint8 *pRecord = PcTexturesFindRecord(pBuffer, lBuffer, PCPADGLYPH_TEXTURE_ID);
    if (!pRecord)
        return Fail("no record under the icon texture's id");
    // The record's data handle (0x2c) through the handle table.
    const uint32 lTable = ReadU32(pBuffer + 4);
    const uint32 lHandle = ReadU32(pRecord + 0x2c);
    const uint32 lOffset = ReadU32(pBuffer + lTable + lHandle * 16);
    const uint32 lBlockSize = ReadU32(pBuffer + lTable + lHandle * 16 + 4);
    const SPcTextureBlock *pBlock = PcTextureBlock(ReadU32(pRecord + 0x34), pBuffer + lOffset, lBlockSize);
    if (!pBlock)
        return Fail("the icon texture's block does not check");
    uint8 *pPixels = static_cast<uint8 *>(malloc(pBlock->usWidth * pBlock->usHeight * 4));
    if (!PcTextureDecodeLevel(pBlock, 0, pPixels))
        return Fail("the icon texture does not decode");
    static const uint32 s_alChars[] = { 0xe004, 0xe005, 0xe006, 0xe007, 0xe009 };
    for (uint32 i = 0; i != sizeof(s_alChars) / sizeof(s_alChars[0]); i++) {
        const SGlyph *pGlyph = PcPadGlyph(s_alChars[i]);
        if (!pGlyph || pGlyph->uChar != s_alChars[i] || pGlyph->rTexture != PCPADGLYPH_TEXTURE_ID || !pGlyph->bIcon)
            return Fail("a glyph is missing or does not name the icon texture");
        if (pGlyph->vUV1[0] < 0 || pGlyph->vUV2[0] <= pGlyph->vUV1[0] || pGlyph->vUV2[1] <= pGlyph->vUV1[1])
            return Fail("a glyph's UVs are outside the texture");
    }
    // Already encoded prompts and remapped labels must use the same generated glyphs.
    if (PcPadLabelGlyph("[A]") != 0xe000 || PcPadLabelGlyph("[B]") != 0xe001 || PcPadLabelGlyph("[X]") != 0xe002 || PcPadLabelGlyph("[Y]") != 0xe003 || PcPadLabelGlyph("[START]") != 0xe00a)
        return Fail("controller labels no longer match the encoded button characters");
    static const char *const labels[] = { "[A]", "[B]", "[X]", "[Y]", "[UP]", "[DOWN]", "[LEFT]", "[RIGHT]", "[START]", "[VIEW]", "[LB]", "[RB]", "[LT]", "[RT]", "[LS]", "[RS]", "[L1]", "[R1]", "[L2]", "[R2]", "[L3]", "[R3]" };
    for (uint32 i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i) {
        const SGlyph *glyph = PcPadGlyph(PcPadLabelGlyph(labels[i]));
        if (!glyph || !glyph->bIcon || glyph->rTexture != PCPADGLYPH_TEXTURE_ID || glyph->vUV2[0] <= glyph->vUV1[0] || glyph->vUV2[1] <= glyph->vUV1[1])
            return Fail("missing controller icon");
    }
    // Check the decoded face buttons, including glyphs across a row
    // boundary. A coloured legend on a black disc reverses this contrast.
    for (int i = 0; i < 4; ++i) {
        const SGlyph *glyph = PcPadGlyph(PcPadLabelGlyph(labels[i]));
        const int x0 = glyph->vUV1[0] * pBlock->usWidth / 128;
        const int y0 = glyph->vUV1[1] * pBlock->usHeight / 128;
        const int x1 = glyph->vUV2[0] * pBlock->usWidth / 128;
        const int y1 = glyph->vUV2[1] * pBlock->usHeight / 128;
        int ink = 0, cap = 0, opaque = 0;
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                const uint8 *pixel = pPixels + (y * pBlock->usWidth + x) * 4;
                if (pixel[3] < 240)
                    continue;
                ++opaque;
                if (pixel[0] < 60 && pixel[1] < 60 && pixel[2] < 60)
                    ++ink;
                if (pixel[0] > 120 || pixel[1] > 120 || pixel[2] > 120)
                    ++cap;
            }
        }
        if (!opaque || ink * 10 < opaque || cap * 3 < opaque)
            return Fail("face button needs a bright cap and dark lettering");
    }
    if (PcPadLabelGlyph("[UNKNOWN]") || PcPadLabelGlyph(0))
        return Fail("unknown control lost its text fallback");
    if (PcPadGlyph(0xe008) || PcPadGlyph(0xe00b) || PcPadGlyph('A'))
        return Fail("a glyph for a character that is not a pad button");
    if (argc > 2) {
        FILE *pOut = fopen(argv[2], "wb");
        if (pOut) {
            fwrite(pPixels, 1, pBlock->usWidth * pBlock->usHeight * 4, pOut);
            fclose(pOut);
        }
    }
    printf("ok: %u textures kept, icon texture %ux%u with %u levels, buffer %u bytes\n", lIds, pBlock->usWidth, pBlock->usHeight,
        pBlock->lLevels, static_cast<uint32>(lBuffer));
    free(pPixels);
    free(pBuffer);
    free(pData);
    return 0;
}
