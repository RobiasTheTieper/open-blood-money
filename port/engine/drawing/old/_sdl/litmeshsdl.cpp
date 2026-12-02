#include "engine/drawing/old/_sdl/litmeshsdl.h"
#include "engine/drawing/old/_sdl/lightssdl.h"
#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/primdecodesdl.h"
#include "engine/drawing/old/_sdl/rendersdl.h"
#include "engine/drawing/_ps2/zprimcontrolps2.h"
#include "engine/drawing/old/zolddrawbase.h"
#include "engine/zstdlib/zbasegeom.h"

enum {
    LITMESH_CACHE_INITIAL = 1024,
    LITMESH_PRIM_TYPE_STRIPS = 0,
    LITMESH_PRIM_TYPE_BONES = 1,
    LITMESH_PRIM_TYPE_WIRE = 3,
    LITMESH_PRIM_TYPE_WIRE_STRIPS = 4,
    LITMESH_PRIM_TYPE_BONE_VARIANT = 5,
    LITMESH_DRAWMODE_UNLIT = 0x8,
    LITMESH_DRAWMODE_LIT = 0x80,
    LITMESH_GEOM_FORCE_LIGHT = 0x8000,
    LITMESH_UNLIT_COLOR = 0x7f,
    LITMESH_WHITE = 0x80
};

static const float LITMESH_NORMAL_TO_VU = 63.0f / 64.0f;

struct SLitPrimSDL {
    const SPrims *pPrim;
    bool bReady;
    bool bDirty;
    uint32 revision;
    SPrimDecodeVertex *pVertices;
    uint32 lNrVertices;
};

struct SLitInstanceSDL {
    const ZPrimInstDrawEntry *pInstance;
    const SPrims *pPrim;
    uint8 *pLight;
    uint32 lNrVertices;
    SDL_GPUBuffer *pVertexBuffer;
    uint32 lBufferBytes;
    uint32 lLastDrawFrame;
    uint32 revision;
    bool bDirty;
};

static SLitPrimSDL *s_pLitPrims;
static uint32 s_lLitPrimCapacity;
static uint32 s_lLitPrimCount;
static SLitInstanceSDL *s_pLitInstances;
static uint32 s_lLitInstanceCapacity;
static uint32 s_lLitInstanceCount;
static uint32 s_lLitGeneration;

static uint32 PointerHash(const void *pKey, uint32 lCapacity)
{
    uintptr lKey = reinterpret_cast<uintptr>(pKey) >> 3;
    return static_cast<uint32>((lKey * 0x9e3779b97f4a7c15ull) >> 32) & (lCapacity - 1);
}

static SLitPrimSDL *LitPrimSlot(SLitPrimSDL *pSlots, uint32 lCapacity, const SPrims *pPrim)
{
    uint32 lIndex = PointerHash(pPrim, lCapacity);
    while (pSlots[lIndex].pPrim && pSlots[lIndex].pPrim != pPrim)
        lIndex = (lIndex + 1) & (lCapacity - 1);
    return &pSlots[lIndex];
}

static SLitInstanceSDL *LitInstanceSlot(SLitInstanceSDL *pSlots, uint32 lCapacity, const ZPrimInstDrawEntry *pInstance)
{
    uint32 lIndex = PointerHash(pInstance, lCapacity);
    while (pSlots[lIndex].pInstance && pSlots[lIndex].pInstance != pInstance)
        lIndex = (lIndex + 1) & (lCapacity - 1);
    return &pSlots[lIndex];
}

void LitMeshCacheClear(SDL_GPUDevice *pDevice)
{
    for (uint32 i = 0; i != s_lLitPrimCapacity; i++)
        SDL_free(s_pLitPrims[i].pVertices);
    for (uint32 i = 0; i != s_lLitInstanceCapacity; i++) {
        SLitInstanceSDL *pLit = &s_pLitInstances[i];
        if (pLit->pVertexBuffer && pDevice)
            SDL_ReleaseGPUBuffer(pDevice, pLit->pVertexBuffer);
        SDL_free(pLit->pLight);
    }
    if (s_pLitPrims)
        SDL_memset(s_pLitPrims, 0, s_lLitPrimCapacity * sizeof(SLitPrimSDL));
    if (s_pLitInstances)
        SDL_memset(s_pLitInstances, 0, s_lLitInstanceCapacity * sizeof(SLitInstanceSDL));
    s_lLitPrimCount = 0;
    s_lLitInstanceCount = 0;
    s_lLitGeneration = MeshCacheGeneration();
}

static void CheckGeneration()
{
    if (s_lLitGeneration != MeshCacheGeneration())
        LitMeshCacheClear(RenderDeviceSDL());
}

static void GrowLitPrims()
{
    uint32 lCapacity = s_lLitPrimCapacity ? s_lLitPrimCapacity * 2 : LITMESH_CACHE_INITIAL;
    SLitPrimSDL *pSlots = static_cast<SLitPrimSDL *>(SDL_calloc(lCapacity, sizeof(SLitPrimSDL)));
    for (uint32 i = 0; i != s_lLitPrimCapacity; i++) {
        if (s_pLitPrims[i].pPrim)
            *LitPrimSlot(pSlots, lCapacity, s_pLitPrims[i].pPrim) = s_pLitPrims[i];
    }
    SDL_free(s_pLitPrims);
    s_pLitPrims = pSlots;
    s_lLitPrimCapacity = lCapacity;
}

static void GrowLitInstances()
{
    uint32 lCapacity = s_lLitInstanceCapacity ? s_lLitInstanceCapacity * 2 : LITMESH_CACHE_INITIAL;
    SLitInstanceSDL *pSlots = static_cast<SLitInstanceSDL *>(SDL_calloc(lCapacity, sizeof(SLitInstanceSDL)));
    for (uint32 i = 0; i != s_lLitInstanceCapacity; i++) {
        if (s_pLitInstances[i].pInstance)
            *LitInstanceSlot(pSlots, lCapacity, s_pLitInstances[i].pInstance) = s_pLitInstances[i];
    }
    SDL_free(s_pLitInstances);
    s_pLitInstances = pSlots;
    s_lLitInstanceCapacity = lCapacity;
}

static bool DecodeLitPrim(SLitPrimSDL *pLitPrim)
{
    const SPrimStripsPS2 *pStrips = reinterpret_cast<const SPrimStripsPS2 *>(pLitPrim->pPrim);
    SPrimDecodeSizes Sizes;
    if (!PrimDecodeQueryStrips(pStrips, &Sizes) || !Sizes.lNrVertices || !Sizes.lNrIndices)
        return false;
    SPrimDecodeMesh Decoded;
    SDL_zero(Decoded);
    Decoded.pSubMeshes = static_cast<SPrimDecodeSubMesh *>(SDL_calloc(Sizes.lNrSubMeshes, sizeof(SPrimDecodeSubMesh)));
    Decoded.pVertices = static_cast<SPrimDecodeVertex *>(SDL_calloc(Sizes.lNrVertices, sizeof(SPrimDecodeVertex)));
    Decoded.pIndices = static_cast<uint16 *>(SDL_calloc(Sizes.lNrIndices, sizeof(uint16)));
    Decoded.pKeyVertices = static_cast<SPrimDecodeVertex *>(SDL_calloc(Sizes.lNrKeyVertices ? Sizes.lNrKeyVertices : 1, sizeof(SPrimDecodeVertex)));
    Decoded.Capacity = Sizes;
    bool bDecoded = PrimDecodeStrips(pStrips, 0, &Decoded);
    SDL_free(Decoded.pSubMeshes);
    SDL_free(Decoded.pIndices);
    SDL_free(Decoded.pKeyVertices);
    if (!bDecoded) {
        SDL_free(Decoded.pVertices);
        return false;
    }
    pLitPrim->pVertices = Decoded.pVertices;
    pLitPrim->lNrVertices = Decoded.Used.lNrVertices;
    return true;
}

void LitMeshChanged(const SPrims *pPrim)
{
    if (!pPrim || !s_lLitPrimCapacity)
        return;
    SLitPrimSDL *entry = LitPrimSlot(s_pLitPrims, s_lLitPrimCapacity, pPrim);
    if (entry->pPrim)
        entry->bDirty = true;
}

static const SLitPrimSDL *LitPrimForPrim(const SPrims *pPrim)
{
    if ((s_lLitPrimCount + 1) * 2 > s_lLitPrimCapacity)
        GrowLitPrims();
    SLitPrimSDL *pLitPrim = LitPrimSlot(s_pLitPrims, s_lLitPrimCapacity, pPrim);
    if (!pLitPrim->pPrim) {
        pLitPrim->pPrim = pPrim;
        s_lLitPrimCount++;
        pLitPrim->bDirty = true;
    }
    if (pLitPrim->bDirty) {
        SDL_free(pLitPrim->pVertices);
        pLitPrim->pVertices = 0;
        pLitPrim->revision++;
        pLitPrim->bDirty = false;
        pLitPrim->bReady = DecodeLitPrim(pLitPrim);
    }
    return pLitPrim->bReady ? pLitPrim : 0;
}

bool LitMeshLightEnabled(const SPrims *pPrim)
{
    if (!pPrim || pPrim->lType != LITMESH_PRIM_TYPE_STRIPS)
        return false;
    const SPrimDrawSetup *pSetup = static_cast<const SPrimDrawSetup *>(pPrim);
    return !(pSetup->lDrawMode & LITMESH_DRAWMODE_UNLIT) && (pSetup->lDrawMode & LITMESH_DRAWMODE_LIT);
}

bool LitMeshPrim(const SPrims *pPrim, const ZGeomDrawEntry *pGeomDraw)
{
    if (!pPrim || (pPrim->lType != LITMESH_PRIM_TYPE_STRIPS && pPrim->lType != LITMESH_PRIM_TYPE_WIRE && pPrim->lType != LITMESH_PRIM_TYPE_WIRE_STRIPS))
        return false;
    return LitMeshLightEnabled(pPrim) || (pGeomDraw && pGeomDraw->m_pBaseGeom && (pGeomDraw->m_pBaseGeom->m_lControl & LITMESH_GEOM_FORCE_LIGHT));
}

uint32 LitMeshStaticLight(const SPrims *pPrim, const ZGeomDrawEntry *pGeomDraw)
{
    return LitMeshPrim(pPrim, pGeomDraw) ? LITMESH_UNLIT_COLOR : LITMESH_WHITE;
}

static SLitInstanceSDL *LitInstanceFor(const ZPrimInstDrawEntry *pInstance, const SPrims *pPrim, const SLitPrimSDL *pLitPrim)
{
    if ((s_lLitInstanceCount + 1) * 2 > s_lLitInstanceCapacity)
        GrowLitInstances();
    SLitInstanceSDL *pLit = LitInstanceSlot(s_pLitInstances, s_lLitInstanceCapacity, pInstance);
    if (!pLit->pInstance) {
        pLit->pInstance = pInstance;
        s_lLitInstanceCount++;
    }
    if (pLit->pPrim != pPrim || pLit->lNrVertices != pLitPrim->lNrVertices) {
        SDL_free(pLit->pLight);
        pLit->pPrim = pPrim;
        pLit->lNrVertices = pLitPrim->lNrVertices;
        pLit->pLight = static_cast<uint8 *>(SDL_malloc(pLit->lNrVertices * 4));
        SDL_memset(pLit->pLight, LITMESH_UNLIT_COLOR, pLit->lNrVertices * 4);
        pLit->bDirty = true;
    }
    return pLit;
}

void LitMeshUpdate(const ZPrimInstDrawEntry *pInstance, const SPrims *pPrim, const ZGeomDrawEntry *pGeomDraw, const SLightSetSDL *pSet)
{
    CheckGeneration();
    const SLitPrimSDL *pLitPrim = LitPrimForPrim(pPrim);
    if (!pLitPrim)
        return;
    SLitInstanceSDL *pLit = LitInstanceFor(pInstance, pPrim, pLitPrim);
    SStaticLightingSDL Lighting;
    LightsStaticSetup(pSet, &pGeomDraw->m_RootMatrix, &Lighting);
    for (uint32 v = 0; v != pLit->lNrVertices; v++) {
        const SPrimDecodeVertex *pVertex = &pLitPrim->pVertices[v];
        float Normal[3];
        for (uint32 c = 0; c != 3; c++)
            Normal[c] = pVertex->vNormal[c] * LITMESH_NORMAL_TO_VU;
        LightsStaticVertex(&Lighting, pVertex->vPosition, Normal, &pLit->pLight[v * 4]);
    }
    pLit->bDirty = true;
}

void LitMeshForgetInstance(const ZPrimInstDrawEntry *pInstance)
{
    CheckGeneration();
    if (!s_lLitInstanceCapacity)
        return;
    SLitInstanceSDL *pLit = LitInstanceSlot(s_pLitInstances, s_lLitInstanceCapacity, pInstance);
    if (!pLit->pInstance)
        return;
    // The draw list may still reference this buffer. Keep it in the pool
    // slot for MeshUploadData to reuse or retire when the slot is reassigned.
    SDL_free(pLit->pLight);
    pLit->pPrim = 0;
    pLit->pLight = 0;
    pLit->lNrVertices = 0;
    pLit->bDirty = false;
}

static uint8 LitChannel(uint8 lLight, uint8 lColor)
{
    uint32 lValue = static_cast<uint32>(lLight) * lColor / LITMESH_WHITE;
    return static_cast<uint8>(lValue > 255 ? 255 : lValue);
}

SDL_GPUBuffer *LitMeshVertexBuffer(SDrawListSDL *pList, const ZPrimInstDrawEntry *pInstance, const SPrims *pPrim)
{
    CheckGeneration();
    if (!s_lLitInstanceCapacity)
        return 0;
    SLitInstanceSDL *pLit = LitInstanceSlot(s_pLitInstances, s_lLitInstanceCapacity, pInstance);
    if (!pLit->pInstance || pLit->pPrim != pPrim)
        return 0;
    const SLitPrimSDL *pLitPrim = LitPrimForPrim(pPrim);
    if (!pLitPrim || pLitPrim->lNrVertices != pLit->lNrVertices)
        return 0;
    const bool drawnThisFrame = pLit->lLastDrawFrame == pList->pGpu->lFrame;
    pLit->lLastDrawFrame = pList->pGpu->lFrame;
    if (!pLit->bDirty && pLit->revision == pLitPrim->revision)
        return pLit->pVertexBuffer;
    pLit->bDirty = true;
    pLit->revision = pLitPrim->revision;
    SDrawVertexSDL *pVertices = static_cast<SDrawVertexSDL *>(SDL_malloc(pLit->lNrVertices * sizeof(SDrawVertexSDL)));
    for (uint32 v = 0; v != pLit->lNrVertices; v++) {
        const SPrimDecodeVertex *pIn = &pLitPrim->pVertices[v];
        SDrawVertexSDL *pOut = &pVertices[v];
        pOut->Position[0] = pIn->vPosition[0];
        pOut->Position[1] = pIn->vPosition[1];
        pOut->Position[2] = pIn->vPosition[2];
        pOut->Position[3] = 1.0f;
        pOut->UV[0] = pIn->vUV[0];
        pOut->UV[1] = pIn->vUV[1];
        for (uint32 c = 0; c != 3; c++)
            pOut->Color[c] = LitChannel(pLit->pLight[v * 4 + c], pIn->aColor[c]);
        pOut->Color[3] = pIn->aColor[3];
    }
    const uint32 lBytes = pLit->lNrVertices * sizeof(SDrawVertexSDL);
    pLit->bDirty = !MeshUploadData(pList, SDL_GPU_BUFFERUSAGE_VERTEX, pVertices, lBytes,
        &pLit->pVertexBuffer, &pLit->lBufferBytes, drawnThisFrame);
    SDL_free(pVertices);
    return pLit->bDirty ? 0 : pLit->pVertexBuffer;
}
