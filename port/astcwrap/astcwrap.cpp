#include "astcwrap.h"
#include <astcenc.h>
#include <cstdlib>
#include <new>

extern "C" void *obm_astc_alloc(size_t size)
{
    if (void *memory = std::malloc(size ? size : 1))
        return memory;
    throw std::bad_alloc();
}

extern "C" void obm_astc_free(void *memory)
{
    std::free(memory);
}

static const astcenc_swizzle s_Swizzle = { ASTCENC_SWZ_R, ASTCENC_SWZ_G, ASTCENC_SWZ_B, ASTCENC_SWZ_A };

SAstcCoder *AstcCoderCreate(int bDecompressOnly)
{
    astcenc_config Config;
    if (astcenc_config_init(ASTCENC_PRF_LDR, 4, 4, 1, ASTCENC_PRE_FAST, bDecompressOnly ? ASTCENC_FLG_DECOMPRESS_ONLY : 0, &Config) !=
        ASTCENC_SUCCESS)
        return 0;
    SAstcCoder *pCoder = 0;
    try {
        return astcenc_context_alloc(&Config, 1, &pCoder, 0) == ASTCENC_SUCCESS ? pCoder : 0;
    } catch (const std::bad_alloc &) {
        return 0;
    }
}

void AstcCoderFree(SAstcCoder *pCoder)
{
    astcenc_context_free(pCoder);
}

static astcenc_image Image(uint32_t lWidth, uint32_t lHeight, void **ppSlice)
{
    astcenc_image Out;
    Out.dim_x = lWidth;
    Out.dim_y = lHeight;
    Out.dim_z = 1;
    Out.data_type = ASTCENC_TYPE_U8;
    Out.data = ppSlice;
    return Out;
}

int AstcCompress(SAstcCoder *pCoder, const uint8_t *pPixels, uint32_t lWidth, uint32_t lHeight, uint8_t *pOut, size_t lOutSize)
{
    void *pSlice = const_cast<uint8_t *>(pPixels);
    astcenc_image In = Image(lWidth, lHeight, &pSlice);
    const astcenc_error Error = astcenc_compress_image(pCoder, &In, &s_Swizzle, pOut, lOutSize, 0);
    astcenc_compress_reset(pCoder);
    return Error == ASTCENC_SUCCESS;
}

void AstcCancel(SAstcCoder *pCoder)
{
    if (pCoder)
        astcenc_compress_cancel(pCoder);
}

int AstcDecompress(SAstcCoder *pCoder, const uint8_t *pData, size_t lSize, uint32_t lWidth, uint32_t lHeight, uint8_t *pPixels)
{
    void *pSlice = pPixels;
    astcenc_image Out = Image(lWidth, lHeight, &pSlice);
    const astcenc_error Error = astcenc_decompress_image(pCoder, pData, lSize, &Out, &s_Swizzle, 0);
    astcenc_decompress_reset(pCoder);
    return Error == ASTCENC_SUCCESS;
}
