#include "engine/mods/_sdl/modanimfile.h"
#include "engine/system/_sdl/pcdata/pcanimations.h"
#include "engine/system/_sdl/pcdata/pcanimformat.h"
#include "engine/system/_sdl/portbytes.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

using namespace PcAnimFormat;

namespace {

enum {
    HEADER_BLEND = 0x24,
    HEADER_CYCLE = 0x28,
    MASK_UPPER_BODY = 0x8,
    MASK_GROUND_MOVES = 0x40,
    MASK_DISCRETE = 0x04000000,
    ALL_PARTS = 511,
    STATE_QUATS = 10,
    MAX_BLEND_FRAMES = 250,
    // StreamPacker's channel types: 0 to 2 are one float, 3 a quaternion, 4 and up a bone.
    TYPE_QUAT = 3
};

bool Fail(SModAnimFile *pFile, const char *pszFormat, ...)
{
    va_list Args;
    va_start(Args, pszFormat);
    vsnprintf(pFile->szError, sizeof(pFile->szError), pszFormat, Args);
    va_end(Args);
    return false;
}

float ReadFloat(const uint8 *p, float fLimit)
{
    const uint32 lBits = PortReadU32LE(p);
    float f;
    memcpy(&f, &lBits, sizeof(f));
    return f >= -fLimit && f <= fLimit ? f : 0.0f;
}

uint32 Word(const SModAnimFile *pFile, int32 i)
{
    return PortReadU32LE(pFile->pDatabase + 4 * i);
}

const uint8 *Header(const SModAnimFile *pFile, int32 i)
{
    return pFile->pDatabase + 4 * MANAGER_WORDS + i * HEADER_SIZE;
}

// Name lId of the list that starts lSkip lists after the bone names, or 0.
const char *Name(const SModAnimFile *pFile, int32 lList, uint32 lId)
{
    const char *p = reinterpret_cast<const char *>(Header(pFile, pFile->lCount) + Word(pFile, 1));
    for (int32 i = 0; i < lList; i++)
        p += Word(pFile, 2 + i);
    const char *pEnd = p + Word(pFile, 2 + lList);
    for (; p < pEnd; lId--) {
        const char *pNul = static_cast<const char *>(memchr(p, 0, pEnd - p));
        if (!pNul)
            return 0;
        if (!lId)
            return p;
        p = pNul + 1;
    }
    return 0;
}

uint32 StreamSize(const uint8 *p, int32 lFrames)
{
    uint32 lHead = 1 + 3 * p[0];
    lHead += lHead & 1;
    const uint32 lOffsets = lHead + 6 + 2 * PortReadU16LE(p + lHead + 2);
    const uint32 lBlocks = (static_cast<uint32>(lFrames) + 7) >> 3;
    return lOffsets + 2 * (lBlocks + 1) + 2 * PortReadU16LE(p + lOffsets + 2 * lBlocks);
}

// PcCheckAnimations knows the ids to be in range. A channel of the wrong type
// would still write past its place in the state or the pose weights.
bool TypesFit(const uint8 *p, int32 lStream)
{
    const uint32 n = p[0];
    for (uint32 c = 0; c < n; c++) {
        const uint32 lType = p[1 + 2 * n + c] & 0xf;
        const uint32 lId = PortReadU16LE(p + 1 + 2 * c);
        const bool bOk = lStream == MOD_ANIM_STATE ? (lId < STATE_QUATS ? lType == TYPE_QUAT : lType < TYPE_QUAT)
            : lStream == MOD_ANIM_POSE             ? lType < TYPE_QUAT
                                                   : lType > TYPE_QUAT;
        if (!bOk)
            return false;
    }
    return lStream != MOD_ANIM_GROUND || n == 1;
}

} // namespace

bool ModAnimFileOpen(const uint8 *pData, size_t lSize, SModAnimFile *pFile)
{
    memset(pFile, 0, sizeof(*pFile));
    SPcAnimationsReport Report;
    if (!PcCheckAnimations(pData, lSize, &Report))
        return Fail(pFile, "%s", Report.szError);
    uint32 lPos = 16;
    for (uint32 i = PortReadU32LE(pData + 12); i && !pFile->pDatabase; i--) {
        const uint32 lTotal = PortReadU32LE(pData + lPos + 4);
        if (PortReadU32LE(pData + lPos) == CHUNK_ANIMATIONS && !(lTotal & CHUNK_TYPE_MASK))
            pFile->pDatabase = pData + lPos + 8;
        lPos += lTotal & CHUNK_SIZE_MASK;
    }
    if (!pFile->pDatabase || !Report.lAnimations)
        return Fail(pFile, "no animations in it");
    pFile->lCount = Report.lAnimations;
    return true;
}

bool ModAnimFileClip(SModAnimFile *pFile, int32 i, SModAnimClip *pClip)
{
    static const int32 s_alFields[MOD_ANIM_STREAMS] = { HEADER_STATE_OFFSET, HEADER_QUAT_OFFSET, HEADER_GROUND_OFFSET,
        HEADER_POSE_OFFSET };
    memset(pClip, 0, sizeof(*pClip));
    const uint8 *h = Header(pFile, i);
    const int32 lMask = PortReadS32LE(h + HEADER_MASK);
    pClip->pszName = Name(pFile, 1, i);
    if (!pClip->pszName || !pClip->pszName[0] || strlen(pClip->pszName) >= MOD_ANIM_MAX_NAME)
        return Fail(pFile, "animation %d has no usable name", i);
    pClip->lFrames = static_cast<int16>(PortReadU16LE(h + HEADER_FRAMES));
    if (pClip->lFrames < 2)
        return Fail(pFile, "'%s' has fewer than 2 frames", pClip->pszName);
    if (lMask & (HEADERMASK_HAS_UNCOMPRESSED | MASK_DISCRETE))
        return Fail(pFile, "'%s' is stored in a way that mods cannot use", pClip->pszName);
    pClip->bUpperBody = (lMask & MASK_UPPER_BODY) != 0;
    pClip->bMoves = (lMask & MASK_GROUND_MOVES) != 0;
    pClip->fBlendFrames = ReadFloat(h + HEADER_BLEND, MAX_BLEND_FRAMES);
    if (pClip->fBlendFrames < 0.0f)
        pClip->fBlendFrames = 0.0f;
    for (int32 k = 0; k < 3; k++)
        pClip->vCycle[k] = ReadFloat(h + HEADER_CYCLE + 4 * k, 1e6f);
    const uint8 *pStreams = Header(pFile, pFile->lCount);
    for (int32 k = 0; k < MOD_ANIM_STREAMS; k++) {
        const int32 lOffset = PortReadS32LE(h + s_alFields[k]);
        if (lOffset == -1)
            continue;
        pClip->apStreams[k] = pStreams + lOffset;
        pClip->alSizes[k] = StreamSize(pClip->apStreams[k], pClip->lFrames);
        if (!TypesFit(pClip->apStreams[k], k))
            return Fail(pFile, "'%s' has a channel of the wrong type", pClip->pszName);
    }
    if (pClip->apStreams[MOD_ANIM_STATE])
        pClip->lStates = static_cast<int32>(PortReadU16LE(h)) & ALL_PARTS;
    if (!pClip->lStates && !pClip->apStreams[MOD_ANIM_BONES])
        return Fail(pFile, "'%s' moves nothing", pClip->pszName);
    return true;
}

void ModAnimFileCopyStream(const SModAnimFile *pFile, const SModAnimClip *pClip, int32 lStream, uint8 *pOut,
    ModAnimFindId pFind, void *pContext)
{
    const uint8 *pIn = pClip->apStreams[lStream];
    memcpy(pOut, pIn, pClip->alSizes[lStream]);
    const bool bPose = lStream == MOD_ANIM_POSE;
    if (lStream != MOD_ANIM_BONES && !bPose)
        return;
    for (uint32 c = 0; c < pIn[0]; c++) {
        const uint32 lId = PortReadU16LE(pIn + 1 + 2 * c);
        // The first bone ids are the engine's own (Animation::EBoneID), the same in every scene.
        if (!bPose && lId < EBONE_IDS)
            continue;
        const char *pszName = Name(pFile, bPose ? 2 : 0, lId);
        const int32 lMissing = bPose ? MOD_ANIM_NO_POSE : MOD_ANIM_NO_BONE;
        int32 lNew = pszName && pszName[0] ? pFind(pContext, bPose, pszName) : -1;
        if (lNew < 0 || lNew > lMissing)
            lNew = lMissing;
        pOut[1 + 2 * c] = static_cast<uint8>(lNew);
        pOut[2 + 2 * c] = static_cast<uint8>(lNew >> 8);
    }
}
