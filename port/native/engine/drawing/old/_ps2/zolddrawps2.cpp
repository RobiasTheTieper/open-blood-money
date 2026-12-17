#include "engine/system/minmaxoperator.h"
#include "openblood/engine_types.h"

// 0x0029e09c: memsetuint32 (160 bytes)
void memsetuint32(uint32 *pDest, uint32 lVal, int lWords)
{
    int first = static_cast<int>((-(reinterpret_cast<uintptr>(pDest) / sizeof(uint32))) & 3);
    int aligned = ZMIN(first, lWords);
    for (int i = 0; i < aligned; i++)
        *pDest++ = lVal;
    int remaining = lWords - aligned;
    uint32 packed = (lVal & 0xffffu) * 0x10001u;
    int bulk = remaining / 16 * 16;
    for (int i = 0; i < bulk; i++)
        *pDest++ = packed;
    for (int i = bulk; i < remaining; i++)
        *pDest++ = lVal;
}

// 0x002a1070: GenQuadruple (124 bytes)
int32 GenQuadruple(float f1, float f2, float f3, float f4)
{
    f1 = ZMAX(-128.0f, f1);
    f2 = ZMAX(0.0f, f2);
    f3 = ZMAX(0.0f, f3);
    f4 = ZMAX(0.0f, f4);
    f1 = ZMIN(127.0f, f1);
    f2 = ZMIN(255.0f, f2);
    f3 = ZMIN(255.0f, f3);
    f4 = ZMIN(255.0f, f4);
    return (static_cast<uint32>(static_cast<int32>(f1)) << 24) | (static_cast<uint32>(f2) << 16) | (static_cast<uint32>(f3) << 8) | static_cast<uint32>(f4);
}
