#include "engine/system/_sdl/pcdata/pchdfonts.h"
#include "engine/system/_sdl/pcdata/pctexture.h"
#include "engine/system/_sdl/pczip.h"
#include "engine/system/_sdl/portbytes.h"
#include "engine/system/_sdl/userfiles.h"
#include "engine/zwindows/zttfont.h"
#include <SDL3/SDL.h>
#include <zlib.h>

namespace {

struct SHdFont {
    uint32 lSize;
    uint32 lHeight;
    const char *pszTexture;
    SGlyph aGlyphs[155];
};

SHdFont s_aFonts[] = {
    { 14, 15, "Dm-Normal-1.ttf-14#", {} },
    { 16, 17, "Condensed BT.ttf-16#", {} },
    { 20, 22, "Condensed BT.ttf-20#", {} }
};
SPcFontPages s_Pages;
bool s_bLoaded;

enum {
    DEMO_FRONTEND_BLOCK = 169757,
    DEMO_FRONTEND_SIZE = 37698129,
    STFS_BLOCK_SIZE = 4096,
    STFS_GROUP = 170
};

uint32 DemoOffset(uint32 lBlock)
{
    const uint32 lHashBlocks = lBlock / STFS_GROUP + 1 + lBlock / (STFS_GROUP * STFS_GROUP) + 1;
    return (12 + lBlock + lHashBlocks) * STFS_BLOCK_SIZE;
}

uint8 *ReadDemoScene(const char *pszPath)
{
    SDL_IOStream *pFile = SDL_IOFromFile(pszPath, "rb");
    if (!pFile)
        return nullptr;
    const uint32 lStart = DemoOffset(DEMO_FRONTEND_BLOCK);
    const uint32 lLast = DEMO_FRONTEND_BLOCK + (DEMO_FRONTEND_SIZE - 1) / STFS_BLOCK_SIZE;
    const uint32 lBytes = DemoOffset(lLast) - lStart + (DEMO_FRONTEND_SIZE - 1) % STFS_BLOCK_SIZE + 1;
    uint8 aMagic[4];
    const bool bHeader = SDL_ReadIO(pFile, aMagic, 4) == 4;
    uint8 *pData = static_cast<uint8 *>(SDL_malloc(lBytes));
    bool bRead = bHeader && pData && !SDL_memcmp(aMagic, "LIVE", 4) &&
        SDL_SeekIO(pFile, lStart, SDL_IO_SEEK_SET) == lStart && SDL_ReadIO(pFile, pData, lBytes) == lBytes;
    SDL_CloseIO(pFile);
    if (bHeader && pData && PortReadU32LE(aMagic) == 0x04034b50)
        bRead = ZipReadRange(pszPath, 0xe9398315, lStart, pData, lBytes);
    if (bRead) {
        uint32 lBlock = DEMO_FRONTEND_BLOCK;
        uint32 lWritten = 0;
        while (lWritten < DEMO_FRONTEND_SIZE) {
            const uint32 lChunk = SDL_min(DEMO_FRONTEND_SIZE - lWritten, (STFS_GROUP - lBlock % STFS_GROUP) * STFS_BLOCK_SIZE);
            SDL_memmove(pData + lWritten, pData + (DemoOffset(lBlock) - lStart), lChunk);
            lWritten += lChunk;
            lBlock += lChunk / STFS_BLOCK_SIZE;
        }
        if (crc32(0, pData, DEMO_FRONTEND_SIZE) == 0x929eb329)
            return pData;
    }
    SDL_free(pData);
    return nullptr;
}

bool ReadGlyphs(const uint8 *pPrm, size_t lSize)
{
    const uint32 lTable = PortReadU32BE(pPrm);
    const uint32 lCount = PortReadU32BE(pPrm + 4);
    if (lTable > lSize || lCount != (lSize - lTable) / 16)
        return false;
    uint32 lFonts = 0;
    for (SHdFont &Font : s_aFonts)
        Font.aGlyphs[0].uChar = 0;
    for (uint32 i = 0; i < lCount; ++i) {
        const uint8 *pHandle = pPrm + lTable + 16 * i;
        const uint32 lOffset = PortReadU32BE(pHandle);
        const uint32 lLength = PortReadU32BE(pHandle + 4);
        if (lOffset > lTable || lLength > lTable - lOffset || lLength < 32 + 162 * 20)
            continue;
        const uint8 *pBlock = pPrm + lOffset;
        if (PortReadU32BE(pBlock) != 1 || PortReadU32BE(pBlock + 4) != 8 || PortReadU32BE(pBlock + 16) != 162)
            continue;
        for (SHdFont &Font : s_aFonts) {
            if (PortReadU32BE(pBlock + 8) != 2 * Font.lSize)
                continue;
            if (Font.aGlyphs[0].uChar)
                return false;
            uint32 lGlyphs = 0;
            for (uint32 j = 0; j < 162; ++j) {
                const uint8 *pChar = pBlock + 32 + j * 20;
                const uint32 lChar = PortReadU32BE(pChar);
                if (lChar == ' ' || pChar[18])
                    continue;
                if (!lChar || lGlyphs >= SDL_arraysize(Font.aGlyphs) || (lGlyphs && lChar <= Font.aGlyphs[lGlyphs - 1].uChar) ||
                    pChar[8] >= pChar[10] || pChar[9] >= pChar[11] || pChar[10] >= 128 || pChar[11] >= 128)
                    return false;
                SGlyph &Glyph = Font.aGlyphs[lGlyphs++];
                Glyph.uChar = lChar;
                Glyph.rTexture = PortReadU32BE(pChar + 4) - PCTEXTURE_MAX_ID;
                SDL_memcpy(Glyph.vUV1, pChar + 8, sizeof(Glyph.vUV1));
                SDL_memcpy(Glyph.vUV2, pChar + 10, sizeof(Glyph.vUV2));
            }
            if (lGlyphs != SDL_arraysize(Font.aGlyphs))
                return false;
            ++lFonts;
        }
    }
    return lFonts == SDL_arraysize(s_aFonts);
}

bool ReadPage(const uint8 *pTex, uint32 lTable, uint32 lId, uint8 *pOut)
{
    const uint32 lOffset = PortReadU32BE(pTex + lTable + 4 * lId);
    if (!lOffset || lOffset > lTable || lTable - lOffset < 36)
        return false;
    const uint8 *pRecord = pTex + lOffset;
    const uint32 lLength = PortReadU32BE(pRecord);
    const uint32 lBytes = sizeof(s_Pages.aRgba[0]);
    if (lLength > lTable - lOffset || lLength < 36 + 6 + 1 + 4 + lBytes ||
        SDL_memcmp(pRecord + 4, "RGBA", 4) || PortReadU32BE(pRecord + 12) != lId ||
        PortReadU32BE(pRecord + 16) != 0x00800080 || PortReadU32BE(pRecord + 20) != 1 ||
        SDL_memcmp(pRecord + 36, "Fonts/", 6))
        return false;
    const uint8 *pPixels = pRecord + lLength - lBytes;
    if (pPixels[-5] || PortReadU32BE(pPixels - 4) != lBytes)
        return false;
    for (uint32 p = 0; p < lBytes; p += 4)
        PortWriteU32LE(pOut + p, PortReadU32BE(pPixels + p));
    return true;
}

bool ReadPages(const uint8 *pTex, size_t lSize)
{
    const uint32 lTable = PortReadU32BE(pTex);
    if (lTable > lSize || lSize - lTable < 4 * PCTEXTURE_MAX_ID)
        return false;
    uint32 alPages[PCTEXTURE_MAX_ID] = {};
    uint32 lPages = 0;
    for (SHdFont &Font : s_aFonts) {
        for (SGlyph &Glyph : Font.aGlyphs) {
            if (Glyph.rTexture >= PCTEXTURE_MAX_ID)
                return false;
            uint32 &lId = alPages[Glyph.rTexture];
            if (!lId) {
                if (lPages == SPcFontPages::COUNT || !ReadPage(pTex, lTable, Glyph.rTexture, s_Pages.aRgba[lPages]))
                    return false;
                lId = SPcFontPages::FIRST_ID + lPages++;
            }
            Glyph.rTexture = PCTEXTURE_MAX_ID + lId;
        }
    }
    return lPages == SPcFontPages::COUNT;
}

bool ReadFonts(const SZipArchive *pZip)
{
    const int32 iPrm = ZipArchiveFind(pZip, "Scenes/hitmanbloodmoney.PRM");
    const int32 iTex = ZipArchiveFind(pZip, "Scenes/hitmanbloodmoney.TEX");
    if (iPrm < 0 || iTex < 0 || ZipArchiveSize(pZip, iPrm) != 12612992 || ZipArchiveSize(pZip, iTex) != 89949408)
        return false;
    size_t lSize;
    uint8 *pPrm = static_cast<uint8 *>(ZipArchiveRead(pZip, iPrm, &lSize));
    const bool bGlyphs = pPrm && ReadGlyphs(pPrm, lSize);
    SDL_free(pPrm);
    if (!bGlyphs)
        return false;
    uint8 *pTex = static_cast<uint8 *>(ZipArchiveRead(pZip, iTex, &lSize));
    const bool bPages = pTex && ReadPages(pTex, lSize);
    SDL_free(pTex);
    return bPages;
}

}

bool PcHdFontsLoad(const char *pszPath)
{
    static char szLoaded[USER_FILE_MAX_PATH];
    static SDL_PathInfo LoadedInfo;
    SDL_PathInfo Info = {};
    if (pszPath && *pszPath && SDL_GetPathInfo(pszPath, &Info) && s_bLoaded &&
        !SDL_strcmp(szLoaded, pszPath) && Info.modify_time == LoadedInfo.modify_time && Info.size == LoadedInfo.size)
        return true;
    s_bLoaded = false;
    if (!pszPath || !*pszPath)
        return false;
    uint8 *pScene = ReadDemoScene(pszPath);
    if (pScene) {
        SZipArchive *pZip = ZipArchiveOpenMemory(pScene, DEMO_FRONTEND_SIZE);
        s_bLoaded = pZip && ReadFonts(pZip);
        ZipArchiveClose(pZip);
        if (s_bLoaded) {
            SDL_strlcpy(szLoaded, pszPath, sizeof(szLoaded));
            LoadedInfo = Info;
        }
    }
    SDL_free(pScene);
    SDL_Log("pc data: %s: %s", pszPath, s_bLoaded ? "loaded three HD fonts" : "unsupported Xbox 360 demo, keeping PC fonts");
    return s_bLoaded;
}

const SPcFontPages *PcHdFontPages()
{
    return s_bLoaded ? &s_Pages : nullptr;
}

uint32 PcHdFontMap(SGlyph *pChars, uint32 lCount, const SGlyph *pHd, uint32 lHdCount)
{
    uint32 lReplaced = 0;
    uint32 k = 0;
    for (uint32 j = 0; j < lCount; ++j) {
        SGlyph &Char = pChars[j];
        while (k < lHdCount && pHd[k].uChar < Char.uChar)
            ++k;
        if (k == lHdCount)
            break;
        if (Char.bIcon || pHd[k].bIcon || pHd[k].uChar != Char.uChar || Char.uChar == ' ')
            continue;
        Char.rTexture = pHd[k].rTexture;
        SDL_memcpy(Char.vUV1, pHd[k].vUV1, sizeof(Char.vUV1));
        SDL_memcpy(Char.vUV2, pHd[k].vUV2, sizeof(Char.vUV2));
        ++lReplaced;
    }
    return lReplaced;
}

void PcHdFontsApply(char *pPrims, size_t lSize, ZTextureBase *const *pTextures)
{
    if (!s_bLoaded || !pPrims || lSize < 12)
        return;
    for (uint32 i = 0; i < SPcFontPages::COUNT; ++i) {
        const ZTextureBase *pPage = pTextures[SPcFontPages::FIRST_ID + i];
        if (!pPage || SDL_strcmp(pPage->Name(), "openblood_hd_font"))
            return;
    }
    const uint32 lTable = PortReadU32LE(pPrims);
    const uint32 lCount = PortReadU32LE(pPrims + 4);
    if (lTable > lSize || lCount > (lSize - lTable) / 16)
        return;
    uint32 lReplaced = 0;
    for (uint32 i = 0; i < lCount; ++i) {
        const char *pHandle = pPrims + lTable + i * 16;
        const uint32 lOffset = PortReadU32LE(pHandle);
        const uint32 lLength = PortReadU32LE(pHandle + 4);
        if (!PortReadU32LE(pHandle + 8) || lOffset % 4 || lOffset > lSize ||
            lLength > lSize - lOffset || lLength < 32 + sizeof(SGlyph))
            continue;
        char *pData = pPrims + lOffset;
        if (PortReadU32LE(pData) != 1 || PortReadU32LE(pData + 4) != 8)
            continue;
        SFontData *pFont = reinterpret_cast<SFontData *>(pData + 8);
        if (!pFont->lNumChars || pFont->lNumChars > (lLength - 32) / sizeof(SGlyph))
            continue;
        SGlyph *pChars = reinterpret_cast<SGlyph *>(pData + 32);
        const uint32 lId = pChars[0].rTexture - PCTEXTURE_MAX_ID;
        if (lId >= PCTEXTURE_MAX_ID || !pTextures[lId])
            continue;
        for (const SHdFont &Font : s_aFonts) {
            if (pFont->lFontSize != Font.lSize || pFont->lMaxHeight != Font.lHeight ||
                !SDL_strstr(pTextures[lId]->Name(), Font.pszTexture))
                continue;
            lReplaced += PcHdFontMap(pChars, pFont->lNumChars, Font.aGlyphs, SDL_arraysize(Font.aGlyphs));
        }
    }
    if (lReplaced)
        SDL_Log("pc data: using %u HD glyphs", lReplaced);
}
