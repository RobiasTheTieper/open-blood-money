#include "engine/drawing/old/_sdl/meshsdl.h"
#include "engine/drawing/old/_sdl/litmeshsdl.h"
#include "engine/drawing/old/_sdl/pcmaterialsdl.h"
#include "engine/drawing/old/_sdl/ptrtablesdl.h"
#include "engine/drawing/old/_sdl/shadowmeshsdl.h"
#include "engine/drawing/zprimcontrolbase.h"
#include "engine/debug/_sdl/debugstats.h"
#include "engine/drawing/old/_sdl/drawtracesdl.h"
#include "engine/mods/_sdl/modglb.h"

static const uint32 MESH_CACHE_INITIAL = 4096;

static SMeshBufferPoolSDL s_vertices(SDL_GPU_BUFFERUSAGE_VERTEX, sizeof(SDrawVertexSDL));
static SMeshBufferPoolSDL s_indices(SDL_GPU_BUFFERUSAGE_INDEX, sizeof(uint16));
static SMeshSDL *s_pMeshes;
static uint32 s_lMeshCapacity;
static uint32 s_lMeshCount;
static uint32 s_lMeshGeneration;
// The draw list's uploads, whose retired list MeshRetireBuffer adds to.
static SBufferUploadsSDL *s_pRetireUploads;

static SMeshSDL *MeshSlot(const SPrims *pPrim)
{
    return PtrTableSlotSDL(s_pMeshes, s_lMeshCapacity, &SMeshSDL::pPrim, pPrim);
}

static void ReleaseMesh(SDL_GPUDevice *pDevice, SMeshSDL *pMesh)
{
    pMesh->vertices.retire(pDevice);
    pMesh->indices.retire(pDevice);
    SDL_free(pMesh->pSubMeshes);
    SDL_zerop(pMesh);
}

void MeshCacheClear(SDL_GPUDevice *pDevice)
{
    for (uint32 i = 0; i != s_lMeshCapacity; i++) {
        if (s_pMeshes[i].pPrim)
            ReleaseMesh(pDevice, &s_pMeshes[i]);
    }
    s_vertices.clear(pDevice);
    s_indices.clear(pDevice);
    s_lMeshCount = 0;
    s_lMeshGeneration++;
}

uint32 MeshCacheGeneration()
{
    return s_lMeshGeneration;
}

uint32 MeshCacheCount()
{
    return s_lMeshCount;
}

static bool GrowUploads(SBufferUploadsSDL *pUploads)
{
    uint32 lCapacity = pUploads->lCapacity ? pUploads->lCapacity * 2 : MESH_UPLOADS_INITIAL;
    SBufferUploadSDL *pPending = static_cast<SBufferUploadSDL *>(SDL_realloc(pUploads->pPending, lCapacity * sizeof(SBufferUploadSDL)));
    if (!pPending)
        return false;
    pUploads->pPending = pPending;
    pUploads->lCapacity = lCapacity;
    return true;
}

static const uint32 MESH_STAGING_INITIAL = 262144;

static bool GrowStaging(SBufferUploadsSDL *pUploads, uint32 lNeeded)
{
    uint32 lCapacity = pUploads->lStagingCapacity ? pUploads->lStagingCapacity : MESH_STAGING_INITIAL;
    while (lCapacity < lNeeded)
        lCapacity *= 2;
    uint8 *pStaging = static_cast<uint8 *>(SDL_realloc(pUploads->pStaging, lCapacity));
    if (!pStaging)
        return false;
    pUploads->pStaging = pStaging;
    pUploads->lStagingCapacity = lCapacity;
    return true;
}

void MeshUploadsFree(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads)
{
    MeshReleaseRetired(pDevice, pUploads);
    if (pUploads == s_pRetireUploads)
        s_pRetireUploads = 0;
    if (pUploads->pTransfer && pDevice)
        SDL_ReleaseGPUTransferBuffer(pDevice, pUploads->pTransfer);
    SDL_free(pUploads->pStaging);
    SDL_free(pUploads->pPending);
    SDL_zerop(pUploads);
}

static bool MeshQueueUpdate(SDrawListSDL *pList, SDL_GPUBuffer *pBuffer, const void *pData, uint32 lSize, bool bCycle, uint32 destination = 0)
{
    if (!pBuffer || !pData || !lSize)
        return false;
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (pUploads->lNrPending == pUploads->lCapacity && !GrowUploads(pUploads)) {
        DrawTraceReason("mesh: upload queue full");
        return false;
    }
    // Bound a retry queue during sustained GPU memory pressure and leave
    // room for rounding the transfer buffer up to a power of two.
    if (static_cast<uint64>(pUploads->lStagingUsed) + 15 + lSize > (1u << 30))
        return false;
    const uint32 lOffset = (pUploads->lStagingUsed + 15u) & ~15u;
    if (lOffset + lSize > pUploads->lStagingCapacity && !GrowStaging(pUploads, lOffset + lSize)) {
        DrawTraceReason("mesh: staging full");
        return false;
    }
    SDL_memcpy(pUploads->pStaging + lOffset, pData, lSize);
    pUploads->lStagingUsed = lOffset + lSize;
    SBufferUploadSDL *pUpload = &pUploads->pPending[pUploads->lNrPending++];
    pUpload->pBuffer = pBuffer;
    pUpload->lOffset = lOffset;
    pUpload->lSize = lSize;
    pUpload->destination = destination;
    pUpload->bCycle = bCycle;
    return true;
}

bool MeshQueueUpload(SDrawListSDL *pList, SDL_GPUBufferUsageFlags Usage, const void *pData, uint32 lSize, SDL_GPUBuffer **ppBuffer)
{
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    SDL_GPUBufferCreateInfo BufferInfo;
    SDL_zero(BufferInfo);
    BufferInfo.usage = Usage;
    BufferInfo.size = lSize;
    SDL_GPUBuffer *pBuffer = SDL_CreateGPUBuffer(pDevice, &BufferInfo);
    if (!pBuffer)
        return false;
    if (!MeshQueueUpdate(pList, pBuffer, pData, lSize, false)) {
        SDL_ReleaseGPUBuffer(pDevice, pBuffer);
        return false;
    }
    *ppBuffer = pBuffer;
    return true;
}

// A buffer referenced by an earlier draw in the same list must stay alive
// until the list has been submitted, even if its prim has since changed.
struct SRetiredMeshBufferSDL {
    SRetiredMeshBufferSDL *pNext;
    SDL_GPUBuffer *pBuffer;
};

void MeshRetireInto(SBufferUploadsSDL *pUploads)
{
    s_pRetireUploads = pUploads;
}

void MeshRetireBuffer(SDL_GPUDevice *pDevice, SDL_GPUBuffer *pBuffer)
{
    if (!pBuffer)
        return;
    SRetiredMeshBufferSDL *pRetired = s_pRetireUploads ? static_cast<SRetiredMeshBufferSDL *>(SDL_malloc(sizeof(*pRetired))) : 0;
    if (!pRetired) {
        if (pDevice)
            SDL_ReleaseGPUBuffer(pDevice, pBuffer);
        return;
    }
    pRetired->pBuffer = pBuffer;
    pRetired->pNext = s_pRetireUploads->pRetired;
    s_pRetireUploads->pRetired = pRetired;
}

void MeshReleaseRetired(SDL_GPUDevice *pDevice, SBufferUploadsSDL *pUploads)
{
    while (pUploads && pUploads->pRetired) {
        SRetiredMeshBufferSDL *p = pUploads->pRetired;
        pUploads->pRetired = p->pNext;
        SDL_ReleaseGPUBuffer(pDevice, p->pBuffer);
        SDL_free(p);
    }
}

static bool MeshUploadData(SDrawListSDL *pList, SDL_GPUBufferUsageFlags Usage, const void *pData, uint32 lSize,
    SDL_GPUBuffer **ppBuffer, uint32 *plCapacity, bool bDrawnThisFrame)
{
    if (*ppBuffer && !bDrawnThisFrame && *plCapacity >= lSize)
        return MeshQueueUpdate(pList, *ppBuffer, pData, lSize, true);
    SRetiredMeshBufferSDL *pOld = 0;
    if (*ppBuffer) {
        pOld = static_cast<SRetiredMeshBufferSDL *>(SDL_malloc(sizeof(*pOld)));
        if (!pOld)
            return false;
        pOld->pBuffer = *ppBuffer;
    }
    SDL_GPUBuffer *pReplacement = 0;
    if (!MeshQueueUpload(pList, Usage, pData, lSize, &pReplacement)) {
        SDL_free(pOld);
        return false;
    }
    if (pOld) {
        pOld->pNext = pList->pBufferUploads->pRetired;
        pList->pBufferUploads->pRetired = pOld;
    }
    *ppBuffer = pReplacement;
    *plCapacity = lSize;
    return true;
}

void SMeshBufferSDL::retire(SDL_GPUDevice *device) const
{
    if (device && buffer && !shared)
        MeshRetireBuffer(device, buffer);
}

bool SMeshBufferPoolSDL::findSpace(SDL_GPUDevice *device, uint32 bytes, SMeshBufferSDL &out)
{
    const bool vertex = usage == SDL_GPU_BUFFERUSAGE_VERTEX;
    const uint32 pageBytes = vertex ? 1024 * 1024 : 256 * 1024;
    if (!bytes || bytes > pageBytes)
        return false;
    // Leave room for a different small mesh to reuse a draw entry.
    const uint32 alignment = vertex ? stride * 16 : 4;
    const uint32 size = (bytes + alignment - 1) / alignment * alignment;
    if (size > pageBytes)
        return false;
    if (!count || used + size > pageBytes) {
        if (count == SDL_arraysize(pages))
            return false;
        SDL_GPUBufferCreateInfo info = {};
        info.usage = usage;
        info.size = pageBytes;
        pages[count] = SDL_CreateGPUBuffer(device, &info);
        if (!pages[count])
            return false;
        ++count;
        used = 0;
    }
    out = { pages[count - 1], size, used / stride, true };
    return true;
}

void SMeshBufferPoolSDL::clear(SDL_GPUDevice *device)
{
    if (device) {
        for (uint32 i = 0; i < count; ++i)
            MeshRetireBuffer(device, pages[i]);
    }
    count = used = 0;
}

bool SMeshBufferPoolSDL::upload(SDrawListSDL *list, SMeshBufferSDL &slot,
    const void *data, uint32 bytes, bool drawn)
{
    SDL_GPUDevice *device = list->pGpu->pDevice;
    const bool pooled = slot.buffer ? slot.shared : !SDL_strcmp(SDL_GetGPUDeviceDriver(device), "direct3d12");
    if (!pooled)
        return MeshUploadData(list, usage, data, bytes, &slot.buffer, &slot.capacity, drawn);

    SMeshBufferSDL next = slot;
    const bool reserve = !slot.buffer || bytes > slot.capacity || drawn;
    if (reserve) {
        // Multiple versions in one draw list need separate storage. Move
        // these dynamic meshes off the pool so they cannot exhaust it.
        if ((drawn && slot.buffer) || !findSpace(device, bytes, next)) {
            SDL_GPUBuffer *replacement = nullptr;
            if (!MeshQueueUpload(list, usage, data, bytes, &replacement))
                return false;
            slot = { replacement, bytes, 0, false };
            return true;
        }
    }
    // Cycling a page would discard the other meshes. Prior frames' reads
    // are ordered before this upload on the GPU command queue.
    if (!MeshQueueUpdate(list, next.buffer, data, bytes, false, next.first * stride))
        return false;
    if (reserve)
        used += next.capacity;
    slot = next;
    return true;
}

bool SMeshSDL::upload(SDrawListSDL *list, const SDrawVertexSDL *vertexData, uint32 vertexCount, const uint16 *indexData, uint32 indexCount)
{
    const bool drawn = lLastDrawFrame == list->pGpu->lFrame;
    return s_vertices.upload(list, vertices, vertexData, vertexCount * sizeof(SDrawVertexSDL), drawn) &&
        s_indices.upload(list, indices, indexData, indexCount * sizeof(uint16), drawn);
}

static void ConvertVertex(SDrawVertexSDL *pOut, const SPrimDecodeVertex *pIn)
{
    pOut->Position[0] = pIn->vPosition[0];
    pOut->Position[1] = pIn->vPosition[1];
    pOut->Position[2] = pIn->vPosition[2];
    pOut->Position[3] = 1.0f;
    pOut->UV[0] = pIn->vUV[0];
    pOut->UV[1] = pIn->vUV[1];
    SDL_memcpy(pOut->Color, pIn->aColor, 4);
}

static bool BuildMesh(SDrawListSDL *pList, SMeshSDL *pMesh)
{
    if (pMesh->pPrim->lType == SHADOWDECODE_PRIM_TYPE)
        return ShadowMeshBuild(pList, pMesh);
    const SPrimStripsPS2 *pStrips = reinterpret_cast<const SPrimStripsPS2 *>(pMesh->pPrim);
    SPrimDecodeSizes Sizes;
    if (!PrimDecodeQueryStrips(pStrips, &Sizes) || !Sizes.lNrVertices || !Sizes.lNrIndices) {
        DrawTraceReason("mesh: query failed or empty");
        return false;
    }
    SPrimDecodeMesh Decoded;
    bool bDecoded = PrimDecodeStripsAlloc(pStrips, &Sizes, &Decoded);
    if (!bDecoded)
        DrawTraceReason("mesh: decode failed");
    if (bDecoded && Decoded.Used.lNrSubMeshes > 0) {
        SPrimDecodeMesh Custom;
        if (ModModelsTryOverride(pList->pGpu->pDevice, pMesh->pPrim, &Decoded.pSubMeshes[0], &Custom)) {
            PrimDecodeFreeMesh(&Decoded);
            Decoded = Custom;
        }
    }
    SDrawVertexSDL *pVertices = 0;
    bool bUploaded = false;
    if (bDecoded) {
        pVertices = static_cast<SDrawVertexSDL *>(SDL_malloc(Decoded.Used.lNrVertices * sizeof(SDrawVertexSDL)));
        for (uint32 i = 0; i != Decoded.Used.lNrVertices; i++)
            ConvertVertex(&pVertices[i], &Decoded.pVertices[i]);
        bUploaded = pMesh->upload(pList, pVertices, Decoded.Used.lNrVertices, Decoded.pIndices, Decoded.Used.lNrIndices);
    }
    if (bUploaded) {
        SDL_free(pMesh->pSubMeshes);
        pMesh->pSubMeshes = Decoded.pSubMeshes;
        pMesh->lNrSubMeshes = Decoded.Used.lNrSubMeshes;
        Decoded.pSubMeshes = 0;
    }
    SDL_free(pVertices);
    PrimDecodeFreeMesh(&Decoded);
    return bUploaded;
}

void MeshChanged(const SPrims *pPrim)
{
    if (pPrim && s_lMeshCapacity) {
        SMeshSDL *pMesh = MeshSlot(pPrim);
        if (pMesh->pPrim)
            pMesh->lState = MESH_STATE_EMPTY;
    }
    LitMeshChanged(pPrim);
    PcMaterialMeshChanged(pPrim);
}

const SMeshSDL *MeshForDraw(SDrawListSDL *pList, const SPrims *pPrim)
{
    if (!pPrim)
        return 0;
    if (!PtrTableReserveSDL(&s_pMeshes, &s_lMeshCapacity, s_lMeshCount, MESH_CACHE_INITIAL, &SMeshSDL::pPrim))
        return 0;
    SMeshSDL *pMesh = MeshSlot(pPrim);
    if (!pMesh->pPrim) {
        pMesh->pPrim = pPrim;
        s_lMeshCount++;
    }
    if (pMesh->lState == MESH_STATE_EMPTY) {
        const uint64 lStart = SDL_GetPerformanceCounter();
        pMesh->lState = BuildMesh(pList, pMesh) ? MESH_STATE_READY : MESH_STATE_FAILED;
        DebugStatsAddFirstUse(DEBUG_FIRST_USE_MESH, lStart, pMesh->vertices.capacity + pMesh->indices.capacity);
    }
    if (pMesh->lState == MESH_STATE_READY)
        pMesh->lLastDrawFrame = pList->pGpu->lFrame;
    else
        DrawTraceReason("mesh: decode or upload failed");
    return pMesh->lState == MESH_STATE_READY ? pMesh : 0;
}

bool MeshPreparePending(SDrawListSDL *pList)
{
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (!pUploads->lNrPending || !pUploads->lStagingUsed)
        return true;
    SDL_GPUDevice *pDevice = pList->pGpu->pDevice;
    if (!pUploads->pTransfer || pUploads->lTransferCapacity < pUploads->lStagingUsed) {
        if (pUploads->pTransfer) {
            SDL_ReleaseGPUTransferBuffer(pDevice, pUploads->pTransfer);
            pUploads->pTransfer = 0;
            pUploads->lTransferCapacity = 0;
        }
        uint32 lCapacity = MESH_STAGING_INITIAL;
        while (lCapacity < pUploads->lStagingUsed)
            lCapacity *= 2;
        SDL_GPUTransferBufferCreateInfo TransferInfo;
        SDL_zero(TransferInfo);
        TransferInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        TransferInfo.size = lCapacity;
        pUploads->pTransfer = SDL_CreateGPUTransferBuffer(pDevice, &TransferInfo);
        if (!pUploads->pTransfer) {
            SDL_Log("mesh: transfer buffer (%u bytes): %s", lCapacity, SDL_GetError());
            return false;
        }
        pUploads->lTransferCapacity = lCapacity;
    }
    void *pMapped = SDL_MapGPUTransferBuffer(pDevice, pUploads->pTransfer, true);
    if (!pMapped)
        return false;
    SDL_memcpy(pMapped, pUploads->pStaging, pUploads->lStagingUsed);
    SDL_UnmapGPUTransferBuffer(pDevice, pUploads->pTransfer);
    return true;
}

void MeshUploadPending(SDrawListSDL *pList, SDL_GPUCopyPass *pCopy)
{
    SBufferUploadsSDL *pUploads = pList->pBufferUploads;
    if (!pUploads->lNrPending || !pUploads->pTransfer) {
        pUploads->lNrPending = 0;
        pUploads->lStagingUsed = 0;
        return;
    }
    for (uint32 i = 0; i != pUploads->lNrPending; i++) {
        SBufferUploadSDL *pUpload = &pUploads->pPending[i];
        SDL_GPUTransferBufferLocation Source;
        Source.transfer_buffer = pUploads->pTransfer;
        Source.offset = pUpload->lOffset;
        SDL_GPUBufferRegion Destination;
        Destination.buffer = pUpload->pBuffer;
        Destination.offset = pUpload->destination;
        Destination.size = pUpload->lSize;
        SDL_UploadToGPUBuffer(pCopy, &Source, &Destination, pUpload->bCycle);
    }
    pUploads->lNrPending = 0;
    pUploads->lStagingUsed = 0;
}
