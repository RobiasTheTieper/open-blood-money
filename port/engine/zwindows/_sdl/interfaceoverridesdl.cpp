// Port replacements of ZWINOBJ::CalcPosScale
// (src/engine/zwindows/interface.cpp, 0x00203fc0), whose PC release drops the
// PS2's 0.05f half-texel TV offset (docs/development/pc-differences/README.md),
// and of ZCHAROBJ::CreateGeometry and FormatText, which place the Xbox 360 fonts'
// letters and break their lines to the half unit.
#include "engine/zwindows/interface.h"
#include "engine/system/sysinterface.h"
#include "engine/zstdlib/zcameraspace.h"
#include "engine/drawing/old/zdrawbuffer.h"
#include "engine/shared/v3copy.h"
#include "engine/zstdlib/zmath.h"
#include "engine/zstdlib/zbasegeom.h"
#include "engine/system/_sdl/settingssdl.h"
#include "engine/system/_sdl/disc.h"
#include "engine/system/_sdl/xbox360.h"
#include "engine/zwindows/zttfont.h"
#include "engine/zstdlib/zstring.h"
#include "engine/zwindows/zlineobj.h"
#include "engine/zwindows/winsys.h"
#include "engine/zwindows/xmlinterface/readers/_sdl/pcmenublockssdl.h"
#include "engine/zwindows/zwindowspack.h"
#include "engine/zstdlib/ccom.h"
#include "openblood/crt.h"
#include "engine/drawing/renderbase.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/enginedata/enginedatabase.h"

void ZWINOBJ::CalcPosScale(ZCameraSpace *pCameraSpace, const float *m0, const float *p0,
    V3 &vPos, V3 &vScale, M33 &mMat, ZDrawBuffer *pDrawBuffer)
{
    float fViewport[4];
    int32 iX;
    int32 iY;
    V3 vAlignmentScaled;
    float fXW;
    float fYW;
    float fScaleY;
    float fPers;

    mcpy(mMat, m0);
    CopyV3(vPos, p0);
    pCameraSpace->GetViewport(fViewport);
    if (pDrawBuffer) {
        iX = pDrawBuffer->GetSizeX();
        iY = pDrawBuffer->GetSizeY();
    } else {
        iX = g_pSysInterface->m_lResolution[0];
        iY = g_pSysInterface->m_lResolution[1];
    }
    fXW = fViewport[2] * static_cast<float>(iX >> 1);
    fYW = fViewport[3] * static_cast<float>(iY >> 1);
    vPos[0] -= fXW;
    vPos[1] -= fYW;
    vPos[2] += 6.0f;
    zmath::vset(vAlignmentScaled, m_vAlignmentOffset[0], m_vAlignmentOffset[1]);
    m_pBaseGeom->ParentGroup()->GetRootVect(vAlignmentScaled);
    v2add(vPos, vAlignmentScaled);
    if (Settings().lVersion != GAME_VERSION_PC) {
        vPos[0] += 0.05f;
        vPos[1] += 0.05f;
    }
    if (m_v2Scale[0] == 0.0f)
        vPos[0] = 0.0f;
    else
        vPos[0] /= m_v2Scale[0];
    if (m_v2Scale[1] == 0.0f)
        vPos[1] = 0.0f;
    else
        vPos[1] /= m_v2Scale[1];
    fScaleY = static_cast<float>(iX) * (fViewport[2] - fViewport[0]) / (static_cast<float>(iY) * (fViewport[3] - fViewport[1]));
    fPers = pCameraSpace->m_fPers / vPos[2];
    vScale[0] = m_v2Scale[0] / (static_cast<float>(iX) * (fViewport[2] - fViewport[0]) * fPers);
    vScale[1] = -m_v2Scale[1] / ((fViewport[3] - fViewport[1]) * static_cast<float>(iY) * fPers * fScaleY);
    vScale[2] = 1.0f;
}

// The exact half of a halved Xbox 360 glyph value (xbox360.h): the stored
// value, less half a unit when its bit is set.
static float GlyphExact(int32 lValue, uint8 lHalves, uint8 lBit)
{
    return static_cast<float>(lValue) - ((lHalves & lBit) ? 0.5f : 0.0f);
}

static bool GlyphIsHalved(const SGlyph *pGlyph)
{
    return (pGlyph->_pad & XBOX_GLYPH_HALF_MARK_MASK) == XBOX_GLYPH_HALF_MARK;
}

// Port copy of 0x00205394: ZCHAROBJ::GetCharPosition (248 bytes) (src/engine/zwindows/interface.cpp)
//
// Where CreateGeometry below puts the letters of a halved Xbox 360 font.
int32 ZCHAROBJ::GetCharPosition(int32 lIdx)
{
    const bool bHalves = DiscIsXbox360();
    const char *szChar = m_szTextPtr.GetString();
    int32 i = 0;
    UTC4CHAR uChar;
    UTC4CHAR uLastChar = 0;
    const float fSpacingScale = bHalves && GlyphIsHalved(m_pFont->GetCharInfo(' ')) ? 0.5f : 1.0f;
    float fWidth = 0.0f;
    while (i++ < lIdx && (uChar = GetNextUTC4Char(szChar))) {
        const SGlyph *ci = m_pFont->GetCharInfo(uChar);
        const uint8 lHalves = bHalves && GlyphIsHalved(ci) ? static_cast<uint8>(ci->_pad) : 0;
        fWidth += GlyphExact(ci->vAdvance[0], lHalves, XBOX_GLYPH_HALF_ADVANCE_X);
        if (uLastChar)
            fWidth -= static_cast<float>(m_pFont->GetKerning(uLastChar, uChar)) * fSpacingScale;
        uLastChar = (uChar == ' ') ? 0 : uChar;
    }
    return static_cast<int32>(fWidth + 0.5f);
}

// A letter's width in half units.
static int32 GlyphWidthHalves(const SGlyph *pGlyph)
{
    const bool bOdd = DiscIsXbox360() && GlyphIsHalved(pGlyph) && (pGlyph->_pad & XBOX_GLYPH_HALF_ADVANCE_X);
    return pGlyph->vAdvance[0] * 2 - (bOdd ? 1 : 0);
}

static int32 StringWidthHalves(const char *pszString, int32 iNumChars, ZFONT *pFont)
{
    int32 iWidth = 0;
    const char *pszCurrent = pszString;
    while (*pszCurrent && iNumChars-- != 0)
        iWidth += GlyphWidthHalves(pFont->GetCharInfo(GetNextUTC4Char(pszCurrent)));
    return iWidth;
}

// Port copy of 0x0020b194: FormatText (888 bytes) (src/engine/zwindows/zlineobj.cpp)
//
// Measured in half units: with every odd width of a halved Xbox 360 font rounded up,
// a line that just fits its box lost its last word. Other fonts break as before.
//
// On a screen 512 wide, the PS2's and the port's, a text takes 0.8 of its width. The PC
// (0x005522bd) leaves it at 1, and so do its own windows here.
bool FormatText(zstring &sFormattedText, const char *pszInputText, int &iNumOfLines, ZFONT *pFont, int iWidth)
{
    if (iWidth != 0 && pszInputText != 0) {
        const char *pText = pszInputText;
        sFormattedText.clean();
        iNumOfLines = 1;
        ZWINDOWS *pSystem = static_cast<ZWINDOWS *>(
            ZGEOM::RefToPtr(CComRead(g_pEngineData->GetSceneCom(), "rWindows")));
        float fScale = 1.0f;
        if (pSystem != 0 && !PortPcMenuOriginalLayout())
            fScale = pSystem->GetBgScale();
        int32 lMaxWidth = iWidth * 2;
        lMaxWidth *= fScale;
        while (pText != 0 && strlen(pText) != 0) {
            int32 iWidth = lMaxWidth;
            int32 iIndex = -1;
            const char *pText2 = pText;
            const char *pEndLetter;
            uint32 iByteSize;
            const char *p;
            UTC4CHAR c;
            bool bForceInsertLine;
            while (iWidth >= 0) {
                pEndLetter = pText2;
                if (!*pEndLetter)
                    break;
                UTC4CHAR cchar = GetNextUTC4Char(pText2);
                iIndex++;
                if (cchar == '\n' || cchar == '\r') {
                    iNumOfLines++;
                    pEndLetter = pText2;
                    break;
                }
                iWidth -= GlyphWidthHalves(pFont->GetCharInfo(cchar));
            }
            p = pEndLetter;
            c = GetNextUTC4Char(p);
            iByteSize = pEndLetter - pText;
            if (iIndex < 0 && c != '\n' && c != '\r')
                return false;
            bForceInsertLine = false;
            if (lMaxWidth < StringWidthHalves(pText, iIndex + 1, pFont)) {
                iNumOfLines++;
                int32 iLeftScan = 0;
                const char *szEndOfLine = reinterpret_cast<const char *>(
                    FindPrevUTF8Char(reinterpret_cast<const unsigned char *>(pText2) - 1, 5));
                while (iLeftScan < 26 && iLeftScan < iIndex) {
                    const char *pCurrentChar = reinterpret_cast<const char *>(
                        FindPrevUTF8Char(reinterpret_cast<const unsigned char *>(szEndOfLine) - 1, 5));
                    szEndOfLine = pCurrentChar;
                    UTC4CHAR cchar = GetNextUTC4Char(pCurrentChar);
                    if (cchar == 0 || cchar == '\n' || cchar == '\t' || cchar == ' ')
                        break;
                    iLeftScan++;
                }
                if (iLeftScan >= 26 || iLeftScan >= iIndex)
                    bForceInsertLine = true;
                else
                    iByteSize = szEndOfLine - pText;
            }
            char *szLine = new char[iByteSize + 1];
            memcpy(szLine, pText, iByteSize);
            szLine[iByteSize] = 0;
            sFormattedText += szLine;
            delete[] szLine;
            char cchar = pText[iByteSize];
            if (cchar == '\n' || cchar == '\r' || cchar == '\t' || cchar == ' ') {
                sFormattedText += "\n";
                if (pText[iByteSize + 1] == '\n')
                    pText += iByteSize + 2;
                else
                    pText += iByteSize + 1;
            } else if (cchar != 0) {
                if (bForceInsertLine)
                    sFormattedText += "\n";
                pText += iByteSize;
            } else {
                pText += iByteSize;
            }
        }
    }
    return true;
}

// Port copy of 0x00204e78: ZCHAROBJ::CreateGeometry (1308 bytes) (src/engine/zwindows/interface.cpp)
bool ZCHAROBJ::CreateGeometry()
{
    RemoveGeometry();
    if (!m_pFont)
        return false;
    UTC4CHAR uLastChar = 0;
    int32 iNumCharacters = 0;
    const char *pText = m_szTextPtr.GetString();
    STextureRef pTexRefs[5000];
    STextureRef *pTexRef = pTexRefs;
    UTC4CHAR uchar;
    while ((uchar = GetNextUTC4Char(pText)) != 0) {
        if (IsTexturedChar(uchar))
            iNumCharacters++;
    }
    if (!iNumCharacters)
        return false;
    m_pSprites = g_pRenderDll->m_pPrimControl->AllocSpriteArrayUV(iNumCharacters);
    if (!m_pSprites)
        return false;
    m_dwDrawMode = m_pFont->GetDrawMode();
    const SGlyph *pSpaceGlyph = m_pFont->GetCharInfo(' ');
    // Port: the Xbox 360's fonts, halved from twice the size, keep the half
    // units their glyphs' metrics lost (xbox360.h), and the pen moves by the
    // exact halves. Rounded, the letters of a word sat up to a unit apart or
    // together, unevenly. Other fonts' values are whole and place as before.
    const bool bHalves = DiscIsXbox360();
    // The extra kerning (ZKerningFont) and spacing (SetSpacingAdd) the game adds
    // between letters are pixels of the full-size font too. Added whole to the
    // halved one, they set the letters of every word up to a unit too far apart.
    const float fSpacingScale = bHalves && GlyphIsHalved(pSpaceGlyph) ? 0.5f : 1.0f;
    SSpriteArrayElementUV *pFace = m_pSprites;
    float vPen[2] = { 0.0f, 0.0f };
    int32 lLineLength = 0;
    m_iIconPrim = -1;
    pText = m_szTextPtr.GetString();
    UTC4CHAR uCurrentChar;
    while ((uCurrentChar = GetNextUTC4Char(pText)) != 0) {
        const uint8 lSpaceHalves = bHalves && GlyphIsHalved(pSpaceGlyph) ? static_cast<uint8>(pSpaceGlyph->_pad) : 0;
        switch (uCurrentChar) {
        case '\n':
            AlignFaces(static_cast<int32>(vPen[0] + 0.5f), lLineLength, pFace);
            lLineLength = 0;
            uLastChar = 0;
            vPen[1] = static_cast<float>(static_cast<int32>(vPen[1] + pSpaceGlyph->vAdvance[1] * 1.5f));
            vPen[1] += m_iLineSpacing;
            vPen[0] = 0.0f;
            break;
        case ' ': {
            float fAdvance = static_cast<float>(m_iMonoSpaceSize);
            if (m_iMonoSpaceSize == -1)
                fAdvance = GlyphExact(pSpaceGlyph->vAdvance[0], lSpaceHalves, XBOX_GLYPH_HALF_ADVANCE_X);
            vPen[0] += fAdvance;
        }
        case '\r':
            uLastChar = 0;
            break;
        case '\t': {
            const int32 lPen = static_cast<int32>(vPen[0]);
            vPen[0] += static_cast<float>(m_iTabSize - lPen % m_iTabSize);
            uLastChar = 0;
            break;
        }
        default: {
            lLineLength++;
            if (m_iMonoSpaceSize == -1 && uLastChar)
                vPen[0] -= static_cast<float>(m_pFont->GetKerning(uLastChar, uCurrentChar)) * fSpacingScale;
            uLastChar = uCurrentChar;
            const SGlyph *pGlyph = m_pFont->GetCharInfo(uCurrentChar);
            const uint8 lHalves = bHalves && GlyphIsHalved(pGlyph) ? static_cast<uint8>(pGlyph->_pad) : 0;
            const float fStartX = GlyphExact(pGlyph->vStart[0], lHalves, XBOX_GLYPH_HALF_START_X);
            const float fStartY = GlyphExact(pGlyph->vStart[1], lHalves, XBOX_GLYPH_HALF_START_Y);
            const float fEndX = GlyphExact(pGlyph->vStart[0] + pGlyph->vSize[0], lHalves, XBOX_GLYPH_HALF_END_X);
            const float fEndY = GlyphExact(pGlyph->vStart[1] + pGlyph->vSize[1], lHalves, XBOX_GLYPH_HALF_END_Y);
            const float fAdvance = GlyphExact(pGlyph->vAdvance[0], lHalves, XBOX_GLYPH_HALF_ADVANCE_X);
            pTexRef->rTexture = pGlyph->rTexture;
            pTexRef->iSprite = pFace - m_pSprites;
            float fWidth = fEndX - fStartX;
            pFace->fScale[0] = fWidth;
            pFace->fScale[1] = fEndY - fStartY;
            pFace->p[0] = vPen[0] + fStartX + fWidth * 0.5f;
            if (m_iMonoSpaceSize != -1)
                pFace->p[0] += (m_iMonoSpaceSize - fAdvance) * 0.5f;
            pFace->p[1] = -(vPen[1] + fStartY + pFace->fScale[1] * 0.5f);
            pFace->p[2] = 0.0f;
            pFace->u[0] = pGlyph->vUV1[0] / 128.0f;
            pFace->v[0] = pGlyph->vUV2[1] / 128.0f;
            pFace->u[1] = pGlyph->vUV2[0] / 128.0f;
            pFace->v[1] = pGlyph->vUV1[1] / 128.0f;
            if (pGlyph->bIcon) {
                uint32 dwWhiteColor = 0xffffffff;
                g_pRenderDll->m_pPrimControl->ColorUTOIU(&pFace->lColor, &dwWhiteColor);
                m_iIconPrim = pGlyph->rTexture;
            } else {
                g_pRenderDll->m_pPrimControl->ColorUTOIU(&pFace->lColor, &m_dwFaceColor);
            }
            pFace++;
            pTexRef++;
            if (m_iMonoSpaceSize == -1)
                vPen[0] += fAdvance + m_iSpacingAdd * fSpacingScale;
            else
                vPen[0] += m_iMonoSpaceSize;
            break;
        }
        }
    }
    uint32 *pIconTextureToPrim = (m_iIconPrim == -1) ? 0 : &m_iIconPrim;
    AlignFaces(static_cast<int32>(vPen[0] + 0.5f), lLineLength, pFace);
    m_iNumSprites = iNumCharacters;
    m_iNumSpriteArrays = CreateWinFaces(pTexRefs, m_pSprites, m_pPrims, m_pSpriteArrays,
        m_iNumSprites, m_dwDrawMode, this, pIconTextureToPrim);
    RecalcMaxMin();
    m_bModified = true;
    return true;
}
