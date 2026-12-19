#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCPADGLYPHS_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCPADGLYPHS_H

// Controller button glyphs for the PC fonts.
//
// ZGameData::GetIcon turns {cross}, {ZW_SELECT} and the other button tags
// into the private-use characters U+E004 (circle), U+E005 (square), U+E006
// (triangle), U+E007 (cross) and U+E009 (start). Every PS2 font has glyph
// records for them that name one icon texture, a page of the font
// ("..._Dm-Normal-1.ttf-14_1": 16 by 16 texels per button, drawn untinted
// because the records' bIcon is set). The PC fonts have neither the records
// nor the page (docs/development/pc-differences/gui-and-input.md), so a
// prompt draws as a space.
//
// For PC and Xbox 360 data, ZTTFONT::GetCharInfo resolves supported pad
// characters through a generated texture first, using PS2 font metrics
// (16 by 16, 13 above the baseline, advance 18). Standalone HUD buttons
// draw at twice that size. GetIcon uses U+2022 for {bullet_square} on PC.

#include "openblood/engine_types.h"
#include <stddef.h>

struct SGlyph;

enum {
    // Unused in all 68 scene textures of the Steam release (ids go up to
    // 1,366), and below RENDER_MAX_TEXTURES.
    PCPADGLYPH_TEXTURE_ID = 2040
};

// Adds the icon texture to a converted texture buffer (PcConvertTextures).
bool PcPadGlyphsAddTexture(uint8 **ppBuffer, size_t *plSize);

// The icon glyph for uChar, or 0 when it is not a supported icon or the port
// is not running from PC data.
const SGlyph *PcPadGlyph(uint32 uChar);
uint32 PcPadLabelGlyph(const char *label);

#endif
