#ifndef OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCHDFONTS_H
#define OPENBLOOD_PORT_ENGINE_SYSTEM__SDL_PCDATA_PCHDFONTS_H

#include "engine/drawing/old/ztexturebase.h"
#include <stddef.h>

struct SGlyph;
struct SPcFontPages;

bool PcHdFontsLoad(const char *pszPath);
const SPcFontPages *PcHdFontPages();
uint32 PcHdFontMap(SGlyph *pChars, uint32 lCount, const SGlyph *pHd, uint32 lHdCount);
void PcHdFontsApply(char *pPrims, size_t lSize, ZTextureBase *const *pTextures);

#endif
