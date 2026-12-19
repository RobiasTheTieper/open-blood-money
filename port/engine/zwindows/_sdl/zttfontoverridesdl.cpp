// Use generated controller icons for both PC and Xbox 360 data.
// Kept out of the game source (port/overrides.json, docs/development/port/overrides.md).
#include "engine/zwindows/zttfont.h"
#include "openblood/crt.h"
#include "engine/system/_sdl/pcdata/pcpadglyphs.h"

int SimpleUInt32Compare(const void *elem1, const void *elem2);

// Port copy of ZTTFONT::GetCharInfo (src/engine/zwindows/zttfont.cpp, 0x00211cc4).
const SGlyph *ZTTFONT::GetCharInfo(uint32 uChar) const
{
    // Resolve supported controller characters before the scene font,
    // including icons already encoded in localized text.
    if (uChar >= 0xe000) {
        if (const SGlyph *button = PcPadGlyph(uChar))
            return button;
    }
    const SGlyph *pGlyph = static_cast<const SGlyph *>(bsearch(&uChar, m_pGlyphData, m_pFontData->lNumChars, sizeof(SGlyph), SimpleUInt32Compare));
    if (!pGlyph) {
        uChar = ' ';
        pGlyph = static_cast<const SGlyph *>(bsearch(&uChar, m_pGlyphData, m_pFontData->lNumChars, sizeof(SGlyph), SimpleUInt32Compare));
        if (!pGlyph) {
            pGlyph = m_pGlyphData;
        }
    }
    return pGlyph;
}
