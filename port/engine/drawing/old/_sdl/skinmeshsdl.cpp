#include "engine/drawing/old/_sdl/skinmeshsdl.h"
#include "engine/drawing/old/_sdl/drawtracesdl.h"
#include "engine/mods/_sdl/modglb.h"
#include <SDL3/SDL_stdinc.h>

enum ESkinMeshStateSDL {
    SKINMESH_STATE_READY = 1,
    SKINMESH_STATE_FAILED = 2
};

static const uint32 SKINMESH_CACHE_INITIAL = 1024;

static SSkinMeshSDL *s_pSkinMeshes;
static uint32 s_lSkinMeshCapacity;
static uint32 s_lSkinMeshCount;

static uint32 SkinMeshHash(const SPrimStripsPS2 *pPrim, uint32 lCapacity)
{
    uintptr lKey = reinterpret_cast<uintptr>(pPrim) >> 2;
    return static_cast<uint32>((lKey * 0x9e3779b97f4a7c15ull) >> 32) & (lCapacity - 1);
}

static SSkinMeshSDL *SkinMeshSlot(SSkinMeshSDL *pMeshes, uint32 lCapacity, const SPrimStripsPS2 *pPrim)
{
    uint32 lIndex = SkinMeshHash(pPrim, lCapacity);
    while (pMeshes[lIndex].pPrim && pMeshes[lIndex].pPrim != pPrim)
        lIndex = (lIndex + 1) & (lCapacity - 1);
    return &pMeshes[lIndex];
}

static void GrowSkinMeshCache()
{
    uint32 lCapacity = s_lSkinMeshCapacity ? s_lSkinMeshCapacity * 2 : SKINMESH_CACHE_INITIAL;
    SSkinMeshSDL *pMeshes = static_cast<SSkinMeshSDL *>(SDL_calloc(lCapacity, sizeof(SSkinMeshSDL)));
    for (uint32 i = 0; i != s_lSkinMeshCapacity; i++) {
        if (s_pSkinMeshes[i].pPrim)
            *SkinMeshSlot(pMeshes, lCapacity, s_pSkinMeshes[i].pPrim) = s_pSkinMeshes[i];
    }
    SDL_free(s_pSkinMeshes);
    s_pSkinMeshes = pMeshes;
    s_lSkinMeshCapacity = lCapacity;
}

void SkinMeshCacheClear()
{
    for (uint32 i = 0; i != s_lSkinMeshCapacity; i++) {
        SDL_free(s_pSkinMeshes[i].pVertices);
        SDL_free(s_pSkinMeshes[i].pIndices);
        SDL_zero(s_pSkinMeshes[i]);
    }
    s_lSkinMeshCount = 0;
}

static bool BuildSkinMesh(SSkinMeshSDL *pMesh)
{
    SPrimDecodeSizes Sizes;
    if (!PrimDecodeQueryStrips(pMesh->pPrim, &Sizes) || Sizes.lNrSubMeshes != 1 || !Sizes.lNrVertices || !Sizes.lNrIndices) {
        DrawTraceReason(Sizes.lNrSubMeshes != 1 ? "skin mesh: not one submesh" : "skin mesh: query failed or empty");
        return false;
    }
    SPrimDecodeMesh Decoded;
    SDL_zero(Decoded);
    Decoded.pSubMeshes = &pMesh->SubMesh;
    Decoded.pVertices = static_cast<SPrimDecodeVertex *>(SDL_calloc(Sizes.lNrVertices, sizeof(SPrimDecodeVertex)));
    Decoded.pIndices = static_cast<uint16 *>(SDL_calloc(Sizes.lNrIndices, sizeof(uint16)));
    Decoded.pKeyVertices = static_cast<SPrimDecodeVertex *>(SDL_calloc(Sizes.lNrKeyVertices ? Sizes.lNrKeyVertices : 1, sizeof(SPrimDecodeVertex)));
    Decoded.Capacity = Sizes;
    bool bDecoded = PrimDecodeStrips(pMesh->pPrim, 0, &Decoded);
    SDL_free(Decoded.pKeyVertices);
    if (!bDecoded) {
        DrawTraceReason("skin mesh: decode failed");
        SDL_free(Decoded.pVertices);
        SDL_free(Decoded.pIndices);
        return false;
    }
    SPrimDecodeMesh Custom;
    if (ModModelsTryOverrideSkin(0, pMesh->pPrim, &pMesh->SubMesh, &Custom) && Custom.Used.lNrSubMeshes > 0) {
        SDL_free(Decoded.pVertices);
        SDL_free(Decoded.pIndices);
        pMesh->SubMesh = Custom.pSubMeshes[0];
        SDL_free(Custom.pSubMeshes);
        SDL_free(Custom.pKeyVertices);
        pMesh->pVertices = Custom.pVertices;
        pMesh->pIndices = Custom.pIndices;
        return true;
    }
    pMesh->pVertices = Decoded.pVertices;
    pMesh->pIndices = Decoded.pIndices;
    return true;
}

const SSkinMeshSDL *SkinMeshForDraw(const SPrimStripsPS2 *pPrim)
{
    if (!pPrim)
        return 0;
    if ((s_lSkinMeshCount + 1) * 2 > s_lSkinMeshCapacity)
        GrowSkinMeshCache();
    SSkinMeshSDL *pMesh = SkinMeshSlot(s_pSkinMeshes, s_lSkinMeshCapacity, pPrim);
    if (!pMesh->pPrim) {
        pMesh->pPrim = pPrim;
        s_lSkinMeshCount++;
        pMesh->lState = BuildSkinMesh(pMesh) ? SKINMESH_STATE_READY : SKINMESH_STATE_FAILED;
    }
    if (pMesh->lState != SKINMESH_STATE_READY)
        DrawTraceReason("skin mesh: failed");
    return pMesh->lState == SKINMESH_STATE_READY ? pMesh : 0;
}
